#pragma once
// GRAND-CONVERGENCE-HAIKU-1 · 06_PERSISTENCE · SOURCE/persist_queue.hpp
//
// MODEL_ONLY asynchronous save pipeline: bounded queue, explicit backpressure,
// optional coalescing-latest policy (reports dropped count; never silent),
// worker(s) serialize off the caller thread, then commit through FileStore.
// Out-of-order completion is ordered by FileStore revision rules (latest wins;
// stale completion is rejected and reported).
#include "persist_store.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <thread>

namespace h6 {

struct SubmitResult {
    enum class Status { Accepted, Coalesced, Backpressure, Rejected };
    Status status = Status::Rejected;
    size_t dropped = 0;
    uint64_t revision = 0;
    bool accepted() const { return status == Status::Accepted || status == Status::Coalesced; }
};

struct QueueCounters {
    uint64_t submitted = 0;
    uint64_t accepted = 0;
    uint64_t backpressure = 0;
    uint64_t coalesced_drops = 0;
    uint64_t completed = 0;
    uint64_t published = 0;
    uint64_t stale = 0;
    uint64_t conflict = 0;
    uint64_t io_error = 0;
    uint64_t invalid = 0;
    uint64_t high_water = 0;
    uint64_t high_water_total = 0;
};

struct JobResult {
    uint64_t revision = 0;
    uint64_t epoch = 0;
    std::string commit_code;
    bool serialized = false;
    double queue_wait_ms = 0.0;
    double serialize_ms = 0.0;
    double io_ms = 0.0;
    double publish_ms = 0.0;
    double e2e_ms = 0.0;
    bool published = false;
};

struct SubmitOptions {
    bool pre_serialized = false;
    bool coalesce_latest = false;
    int delay_before_commit_ms = 0;
};

class AsyncSaver {
public:
    AsyncSaver(FileStore* store, size_t capacity = 4, int workers = 1)
        : store_(store), capacity_(capacity == 0 ? 1 : capacity), workers_(workers < 1 ? 1 : workers) {
        for (int i = 0; i < workers_; ++i) {
            threads_.emplace_back([this]() { worker_loop(); });
        }
    }
    ~AsyncSaver() { stop(); }
    AsyncSaver(const AsyncSaver&) = delete;
    AsyncSaver& operator=(const AsyncSaver&) = delete;

    SubmitResult submit(std::shared_ptr<const Snapshot> snap, std::string pre_payload,
                        const SubmitOptions& opts = SubmitOptions()) {
        using clk = std::chrono::steady_clock;
        SubmitResult sr;
        if (!snap || !snap->valid()) { sr.status = SubmitResult::Status::Rejected; return sr; }
        const uint64_t rev = snap->data().revision;
        sr.revision = rev;
        std::lock_guard<std::mutex> lk(mu_);
        counters_.submitted++;
        if (stopping_) { sr.status = SubmitResult::Status::Rejected; return sr; }
        if (queue_.size() >= capacity_) {
            if (!opts.coalesce_latest) {
                counters_.backpressure++;
                sr.status = SubmitResult::Status::Backpressure;
                return sr;
            }
            // Coalesce-latest: drop only pending jobs not newer than the incoming snapshot.
            size_t dropped = 0;
            std::deque<Job> kept;
            for (auto& j : queue_) {
                if (j.snapshot->data().revision <= rev) {
                    dropped++;
                    counters_.coalesced_drops++;
                } else {
                    kept.push_back(std::move(j));
                }
            }
            queue_.swap(kept);
            if (queue_.size() >= capacity_) {
                // A newer pending job exists and queue is still full: explicit backpressure.
                counters_.backpressure++;
                sr.status = SubmitResult::Status::Backpressure;
                return sr;
            }
            Job j;
            j.snapshot = std::move(snap);
            j.pre_payload = std::move(pre_payload);
            j.pre_serialized = opts.pre_serialized;
            j.delay_ms = opts.delay_before_commit_ms;
            j.enqueued = clk::now();
            queue_.push_back(std::move(j));
            counters_.accepted++;
            counters_.high_water = std::max<uint64_t>(counters_.high_water, queue_.size());
            counters_.high_water_total = std::max<uint64_t>(counters_.high_water_total, queue_.size() + inflight_);
            cv_.notify_one();
            sr.status = dropped > 0 ? SubmitResult::Status::Coalesced : SubmitResult::Status::Accepted;
            sr.dropped = dropped;
            return sr;
        }
        Job j;
        j.snapshot = std::move(snap);
        j.pre_payload = std::move(pre_payload);
        j.pre_serialized = opts.pre_serialized;
        j.delay_ms = opts.delay_before_commit_ms;
        j.enqueued = clk::now();
        queue_.push_back(std::move(j));
        counters_.accepted++;
        counters_.high_water = std::max<uint64_t>(counters_.high_water, queue_.size());
        counters_.high_water_total = std::max<uint64_t>(counters_.high_water_total, queue_.size() + inflight_);
        cv_.notify_one();
        sr.status = SubmitResult::Status::Accepted;
        return sr;
    }

    bool wait_idle(int timeout_ms = 30000) {
        std::unique_lock<std::mutex> lk(mu_);
        auto pred = [&]() { return queue_.empty() && inflight_ == 0; };
        if (timeout_ms < 0) { done_cv_.wait(lk, pred); return true; }
        return done_cv_.wait_for(lk, std::chrono::milliseconds(timeout_ms), pred);
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (stopping_ && threads_.empty()) return;
            stopping_ = true;
        }
        cv_.notify_all();
        for (auto& t : threads_) if (t.joinable()) t.join();
        threads_.clear();
    }

    QueueCounters counters() const {
        std::lock_guard<std::mutex> lk(mu_);
        return counters_;
    }
    std::vector<JobResult> results() const {
        std::lock_guard<std::mutex> lk(mu_);
        return results_;
    }
    size_t capacity() const { return capacity_; }
    int workers() const { return workers_; }
    size_t pending() const {
        std::lock_guard<std::mutex> lk(mu_);
        return queue_.size();
    }

private:
    struct Job {
        std::shared_ptr<const Snapshot> snapshot;
        std::string pre_payload;
        bool pre_serialized = false;
        int delay_ms = 0;
        std::chrono::steady_clock::time_point enqueued;
    };

    void worker_loop() {
        using clk = std::chrono::steady_clock;
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&]() { return stopping_ || !queue_.empty(); });
                if (queue_.empty()) {
                    if (stopping_) return;
                    continue;
                }
                job = std::move(queue_.front());
                queue_.pop_front();
                inflight_++;
                counters_.high_water_total = std::max<uint64_t>(counters_.high_water_total, queue_.size() + inflight_);
            }
            const auto t_start = clk::now();
            const double queue_wait_ms = std::chrono::duration<double, std::milli>(t_start - job.enqueued).count();
            if (job.delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(job.delay_ms));
            JobResult jr;
            jr.revision = job.snapshot->data().revision;
            jr.epoch = static_cast<uint64_t>(job.snapshot->data().epoch);
            jr.queue_wait_ms = queue_wait_ms;
            std::string payload;
            if (job.pre_serialized && !job.pre_payload.empty()) {
                payload = std::move(job.pre_payload);
                jr.serialized = true;
            } else {
                const auto ts0 = clk::now();
                SerializeResult sr = serialize_snapshot(*job.snapshot);
                const auto ts1 = clk::now();
                jr.serialize_ms = std::chrono::duration<double, std::milli>(ts1 - ts0).count();
                if (!sr.ok) {
                    {
                        std::lock_guard<std::mutex> lk(mu_);
                        counters_.completed++;
                        counters_.invalid++;
                        jr.commit_code = "SERIALIZE_FAILED:" + sr.error;
                        jr.e2e_ms = std::chrono::duration<double, std::milli>(clk::now() - t_start).count() + queue_wait_ms;
                        results_.push_back(jr);
                    }
                    {
                        std::lock_guard<std::mutex> lk(mu_);
                        inflight_--;
                    }
                    done_cv_.notify_all();
                    continue;
                }
                payload = std::move(sr.payload);
                jr.serialized = true;
            }
            CommitOptions co;
            CommitResult cr = store_ ? store_->commit(*job.snapshot, payload, co) : CommitResult();
            if (!store_) { cr.status = CommitStatus::IoError; cr.code = "NO_STORE"; }
            jr.io_ms = cr.io_ms;
            jr.publish_ms = cr.publish_ms;
            jr.commit_code = cr.code;
            jr.published = cr.ok();
            {
                std::lock_guard<std::mutex> lk(mu_);
                counters_.completed++;
                switch (cr.status) {
                    case CommitStatus::Committed: counters_.published++; break;
                    case CommitStatus::StaleRevision:
                    case CommitStatus::StaleEpoch: counters_.stale++; break;
                    case CommitStatus::BaseConflict:
                    case CommitStatus::BaseChecksumMismatch:
                    case CommitStatus::MissingBase: counters_.conflict++; break;
                    case CommitStatus::InvalidSnapshot: counters_.invalid++; break;
                    default: counters_.io_error++; break;
                }
                jr.e2e_ms = std::chrono::duration<double, std::milli>(clk::now() - job.enqueued).count();
                results_.push_back(std::move(jr));
                inflight_--;
            }
            done_cv_.notify_all();
        }
    }

    FileStore* store_ = nullptr;
    size_t capacity_ = 4;
    int workers_ = 1;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::condition_variable done_cv_;
    std::deque<Job> queue_;
    std::vector<std::thread> threads_;
    bool stopping_ = false;
    int inflight_ = 0;
    QueueCounters counters_;
    std::vector<JobResult> results_;
};

}  // namespace h6
