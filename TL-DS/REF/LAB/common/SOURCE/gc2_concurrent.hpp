// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/gc2_concurrent.hpp · 01_TRANSACTIONS item 4
//
// Two concurrent front-ends over the single-threaded reference gc2::World:
//
//   MutexWorld       — one std::mutex around every call.  Lock ordering is
//                      trivial (a single lock), so no deadlock is possible.
//                      Starvation: std::mutex is not FIFO — reported, not claimed.
//                      Atomicity: every operation runs whole under the lock.
//
//   OwnerQueueWorld  — owner-local queues: shards with their own mutex+deque, a
//                      single owner thread owns the World and drains the shards
//                      round-robin (fairness).  Workers never hold a lock while
//                      waiting; the owner never waits on a worker -> no deadlock.
//                      Exceptions thrown by an operation are caught by the owner
//                      and reported as Code::refused_atomic with exception=true.
//
// Both variants record an ordered log of every operation (kind, arguments,
// result).  conc::replay(log) re-executes the log on a fresh World and compares
// every result code and the final state hash: deterministic replay.
//
// Thread-safety claim: the concurrent tests are run under ThreadSanitizer
// (see TOOLS/reproduce_01.sh); race-free for the tested workloads is a test
// result, not a proof.
#pragma once

#include "gc2.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace gc2 {
namespace conc {

struct Op {
    enum Kind : int { transfer = 0, exchange = 1, destroy = 2, create = 3, baseline = 4 };
    int kind = transfer;
    Request req;
    Exchange ex;
    uct::State state;
    uint64_t id = 0;          // destroy: the id; create: the created id
    Code result = Code::ok;
    bool exception = false;
};

inline std::string state_hash_of(const std::string& snapshot) {
    return std::to_string(IdemLog::fnv(snapshot));
}
inline std::string state_hash(const World& w) {
    return state_hash_of(w.snapshot());
}

// Deterministic replay of an ordered log on a fresh World.
inline bool replay(const std::vector<Op>& log, uint64_t world_id, uint64_t window,
                   uint64_t max_sources, std::string& out_hash, std::string& err) {
    World w(world_id, window, max_sources);
    for (size_t i = 0; i < log.size(); ++i) {
        const Op& op = log[i];
        Code c = Code::ok;
        switch (op.kind) {
            case Op::transfer: c = w.apply(op.req); break;
            case Op::exchange: c = w.exchange(op.ex); break;
            case Op::destroy:  c = w.destroy(op.id); break;
            case Op::create: {
                const uint64_t id = w.create(op.state);
                if (id != op.id) { err = "create_id_mismatch at " + std::to_string(i); return false; }
                c = (id != 0) ? Code::ok : Code::invalid_state;
                break;
            }
            case Op::baseline: w.mark_ledger_baseline(); c = Code::ok; break;
            default: err = "bad_kind"; return false;
        }
        if (c != op.result) {
            err = "code_mismatch at " + std::to_string(i) + " expected " + code_name(op.result) +
                  " got " + code_name(c);
            return false;
        }
    }
    out_hash = state_hash(w);
    return true;
}

// ------------------------------------------------------------------ MutexWorld
class MutexWorld {
public:
    explicit MutexWorld(uint64_t world_id = 0, uint64_t window = 1024, uint64_t max_sources = 4096,
                        bool keep_log = true)
        : w_(world_id, window, max_sources), keep_log_(keep_log) {}

    uint64_t world_id() const { std::lock_guard<std::mutex> lk(m_); return w_.world_id(); }
    uint64_t epoch() const { std::lock_guard<std::mutex> lk(m_); return w_.epoch(); }

    uint64_t create(const uct::State& s) {
        std::lock_guard<std::mutex> lk(m_);
        const uint64_t id = w_.create(s);
        Op op; op.kind = Op::create; op.state = s; op.id = id;
        op.result = (id != 0) ? Code::ok : Code::invalid_state;
        if (keep_log_) log_.push_back(std::move(op));
        return id;
    }
    Code apply(const Request& r) {
        std::lock_guard<std::mutex> lk(m_);
        const Code c = w_.apply(r);
        Op op; op.kind = Op::transfer; op.req = r; op.result = c;
        if (keep_log_) log_.push_back(std::move(op));
        return c;
    }
    Code exchange(const Exchange& ex) {
        std::lock_guard<std::mutex> lk(m_);
        const Code c = w_.exchange(ex);
        Op op; op.kind = Op::exchange; op.ex = ex; op.result = c;
        if (keep_log_) log_.push_back(std::move(op));
        return c;
    }
    Code destroy(uint64_t id) {
        std::lock_guard<std::mutex> lk(m_);
        const Code c = w_.destroy(id);
        Op op; op.kind = Op::destroy; op.id = id; op.result = c;
        if (keep_log_) log_.push_back(std::move(op));
        return c;
    }

    void mark_ledger_baseline() {
        std::lock_guard<std::mutex> lk(m_);
        w_.mark_ledger_baseline();
        Op op; op.kind = Op::baseline; op.result = Code::ok;
        if (keep_log_) log_.push_back(std::move(op));
    }
    std::vector<Op> log() const { std::lock_guard<std::mutex> lk(m_); return log_; }
    std::string snapshot() const { std::lock_guard<std::mutex> lk(m_); return w_.snapshot(); }
    double closed_energy() const { std::lock_guard<std::mutex> lk(m_); return w_.closed_energy(); }
    double ledger_residual() const { std::lock_guard<std::mutex> lk(m_); return w_.ledger_residual(); }
    Channels channels() const { std::lock_guard<std::mutex> lk(m_); return w_.channels(); }
    size_t entity_count() const { std::lock_guard<std::mutex> lk(m_); return w_.entity_count(); }
    size_t idem_entries() const { std::lock_guard<std::mutex> lk(m_); return w_.idem().entries(); }
    bool entity_info(uint64_t id, double* mass, uint64_t* rev, uint64_t* gen, bool* alive) const {
        std::lock_guard<std::mutex> lk(m_);
        const Entity* e = w_.entity(id);
        if (!e) return false;
        if (mass) *mass = e->state.mass_kg;
        if (rev) *rev = e->revision;
        if (gen) *gen = e->generation;
        if (alive) *alive = e->alive;
        return true;
    }

private:
    mutable std::mutex m_;
    World w_;
    bool keep_log_ = true;
    std::vector<Op> log_;
};

// ------------------------------------------------------------------ OwnerQueueWorld
class OwnerQueueWorld {
public:
    explicit OwnerQueueWorld(uint64_t world_id = 0, uint64_t window = 1024,
                             uint64_t max_sources = 4096, size_t shards = 4,
                             bool keep_log = true)
        : w_(world_id, window, max_sources), shards_(shards ? shards : 1),
          queues_(shards_), served_(shards_, 0), keep_log_(keep_log) {
        owner_ = std::thread([this] { run(); });
    }
    ~OwnerQueueWorld() { shutdown(); }
    OwnerQueueWorld(const OwnerQueueWorld&) = delete;
    OwnerQueueWorld& operator=(const OwnerQueueWorld&) = delete;

    uint64_t create(const uct::State& s) {
        Op op; op.kind = Op::create; op.state = s;
        submit(op, 0);
        return op.id;
    }
    Code apply(const Request& r) {
        Op op; op.kind = Op::transfer; op.req = r;
        return submit(op, shard_for_transfer(r));
    }
    Code exchange(const Exchange& ex) {
        Op op; op.kind = Op::exchange; op.ex = ex;
        return submit(op, static_cast<size_t>(ex.entity % shards_));
    }
    Code destroy(uint64_t id) {
        Op op; op.kind = Op::destroy; op.id = id;
        return submit(op, static_cast<size_t>(id % shards_));
    }

    std::vector<Op> log() const { std::lock_guard<std::mutex> lk(log_m_); return log_; }
    std::vector<size_t> served() const { std::lock_guard<std::mutex> lk(qm_); return served_; }
    size_t shards() const { return shards_; }

    // Queries run on the owner thread (no data race with the owner).
    struct Info {
        std::string s;
        double d = 0.0;
        size_t n = 0;
        uint64_t u = 0;
        Channels ch;
        bool alive = false;
        uint64_t rev = 0, gen = 0;
        double mass = 0.0;
    };
    std::string snapshot() { return query(1).s; }
    double closed_energy() { return query(2).d; }
    double ledger_residual() { return query(3).d; }
    size_t entity_count() { return query(4).n; }
    Channels channels() { return query(5).ch; }
    size_t idem_entries() { return query(6).n; }
    uint64_t epoch() { return query(7).u; }
    Info entity_info(uint64_t id) { return query(8, id); }
    uint64_t world_id() { return query(9).u; }

private:
    struct Job {
        Op op;
        int query = 0;          // 0 = operation, >0 = query code
        uint64_t qid = 0;
        Info info;
        size_t shard = 0;
        Code result = Code::ok;
        std::atomic<bool> done{false};
        std::mutex m;
        std::condition_variable cv;
    };

    size_t shard_for_transfer(const Request& r) const {
        return static_cast<size_t>(std::min(r.src, r.dst) % shards_);
    }

    Code submit(Op& op, size_t shard) {
        Job job;
        job.op = op;
        job.shard = shard;
        {
            std::lock_guard<std::mutex> lk(qm_);
            if (stopping_) return Code::refused_atomic;
            queues_[shard].push_back(&job);
            pending_.fetch_add(1, std::memory_order_release);
        }
        work_cv_.notify_one();
        // short spin: an idle owner picks the job up in ~100 ns instead of a futex wake
        for (int i = 0; i < kSpin && !job.done.load(std::memory_order_acquire); ++i)
            std::this_thread::yield();
        if (!job.done.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lk(job.m);
            job.cv.wait(lk, [&] { return job.done.load(std::memory_order_acquire); });
        } else {
            // done was observed without the lock: take/release job.m once so the
            // owner has finished its critical section before Job is destroyed
            std::lock_guard<std::mutex> lk(job.m);
        }
        op = job.op;
        return job.result;
    }

    Info query(int code, uint64_t id = 0) {
        Job job;
        job.query = code;
        job.qid = id;
        {
            std::lock_guard<std::mutex> lk(qm_);
            queues_[0].push_back(&job);
            pending_.fetch_add(1, std::memory_order_release);
        }
        work_cv_.notify_one();
        for (int i = 0; i < kSpin && !job.done.load(std::memory_order_acquire); ++i)
            std::this_thread::yield();
        if (!job.done.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lk(job.m);
            job.cv.wait(lk, [&] { return job.done.load(std::memory_order_acquire); });
        } else {
            std::lock_guard<std::mutex> lk(job.m);
        }
        return job.info;
    }

    void run() {
        size_t next = 0;
        for (;;) {
            Job* job = nullptr;
            // short spin before sleeping: keeps the owner hot under load
            for (int s = 0; s < kSpin; ++s) {
                if (pending_.load(std::memory_order_acquire) > 0 || stop_flag_.load()) break;
                std::this_thread::yield();
            }
            {
                std::unique_lock<std::mutex> lk(qm_);
                if (pending_.load(std::memory_order_acquire) == 0 && !stop_)
                    work_cv_.wait_for(lk, std::chrono::microseconds(200),
                                      [&] { return stop_ || pending_.load() > 0; });
                if (stop_ && pending_.load() == 0) break;
                for (size_t k = 0; k < shards_; ++k) {
                    const size_t i = (next + k) % shards_;
                    if (!queues_[i].empty()) {
                        job = queues_[i].front();
                        queues_[i].pop_front();
                        pending_.fetch_sub(1, std::memory_order_acq_rel);
                        next = (i + 1) % shards_;     // round-robin between shards
                        break;
                    }
                }
            }
            if (!job) continue;
            if (job->query != 0) {
                do_query(*job);
            } else {
                Code c = Code::ok;
                try {
                    switch (job->op.kind) {
                        case Op::transfer: c = w_.apply(job->op.req); break;
                        case Op::exchange: c = w_.exchange(job->op.ex); break;
                        case Op::destroy:  c = w_.destroy(job->op.id); break;
                        case Op::create: {
                            const uint64_t id = w_.create(job->op.state);
                            job->op.id = id;
                            c = (id != 0) ? Code::ok : Code::invalid_state;
                            break;
                        }
                        default: c = Code::refused_atomic; break;
                    }
                } catch (const std::exception&) {
                    c = Code::refused_atomic; job->op.exception = true;
                } catch (...) {
                    c = Code::refused_atomic; job->op.exception = true;
                }
                job->op.result = c;
                job->result = c;
                if (keep_log_) {
                    std::lock_guard<std::mutex> lk(log_m_);
                    log_.push_back(job->op);
                }
            }
            const bool is_query = (job->query != 0);
            const size_t shard = job->shard;
            {
                std::lock_guard<std::mutex> lk(job->m);
                job->done.store(true, std::memory_order_release);
                job->cv.notify_one();     // notify under the lock: the waiter cannot
                                          // destroy the stack Job before we release it
            }
            if (!is_query) {
                std::lock_guard<std::mutex> lk(qm_);
                ++served_[shard];
            }
        }
    }

    void do_query(Job& job) {
        Info& in = job.info;
        switch (job.query) {
            case 1: in.s = w_.snapshot(); break;
            case 2: in.d = w_.closed_energy(); break;
            case 3: in.d = w_.ledger_residual(); break;
            case 4: in.n = w_.entity_count(); break;
            case 5: in.ch = w_.channels(); break;
            case 6: in.n = w_.idem().entries(); break;
            case 7: in.u = w_.epoch(); break;
            case 8: {
                const Entity* e = w_.entity(job.qid);
                if (e) {
                    in.alive = true; in.mass = e->state.mass_kg;
                    in.rev = e->revision; in.gen = e->generation;
                }
                break;
            }
            case 9: in.u = w_.world_id(); break;
            default: break;
        }
        job.result = Code::ok;
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> lk(qm_);
            if (stopping_) return;
            stopping_ = true;
            stop_ = true;
            stop_flag_.store(true);
        }
        work_cv_.notify_all();
        if (owner_.joinable()) owner_.join();
    }

    World w_;
    size_t shards_;
    std::vector<std::deque<Job*>> queues_;
    std::vector<size_t> served_;
    mutable std::mutex qm_;
    std::condition_variable work_cv_;
    static constexpr int kSpin = 64;
    std::atomic<size_t> pending_{0};
    std::atomic<bool> stop_flag_{false};
    bool stop_ = false;
    bool stopping_ = false;
    std::thread owner_;
    bool keep_log_ = true;
    mutable std::mutex log_m_;
    std::vector<Op> log_;
};

}  // namespace conc
}  // namespace gc2
