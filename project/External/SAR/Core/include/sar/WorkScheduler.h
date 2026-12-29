// Bounded cooperative work scheduler: DRR across work classes, priority/deadline,
// dependencies, aging/fairness, cancellation, stale generation rejection,
// backpressure, reserve-before-allocate hard cap accounting, transactional publish.
// Standalone core: no threads, no UE TaskGraph. Caller drives Step().
#pragma once

#include "sar/Types.h"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace sar {

struct SchedulerConfig {
    uint64_t hard_cap_units = 100;          // never exceeded, including staging/reserved
    uint64_t protected_reserve_units = 20;  // kept free from normal/background admission
    uint64_t max_noncritical_reservation = 24;
    size_t max_pending = 4096;              // bounded queue
    uint64_t class_quantum[4] = {16, 12, 8, 6};
    double aging_ms = 500.0;                // aged requests move ahead within queue
};

enum class SubmitResult {
    Accepted = 0,
    RefusedQueueFull = 1,
    RefusedDuplicateId = 2,
    RefusedInvalid = 3
};

enum class WorkState {
    Queued = 0,
    Running = 1,
    Completed = 2,
    Cancelled = 3,
    Refused = 4,
    StaleRejected = 5
};

inline const char* WorkStateName(WorkState s) {
    switch (s) {
        case WorkState::Queued: return "QUEUED";
        case WorkState::Running: return "RUNNING";
        case WorkState::Completed: return "COMPLETED";
        case WorkState::Cancelled: return "CANCELLED";
        case WorkState::Refused: return "REFUSED";
        case WorkState::StaleRejected: return "STALE_REJECTED";
        default: return "UNKNOWN";
    }
}

struct WorkResult {
    uint64_t id = 0;
    WorkState state = WorkState::Queued;
    double submit_ms = 0.0;
    double first_service_ms = -1.0;
    double finish_ms = -1.0;
    uint64_t units_done = 0;
    bool published = false;
    bool deadline_missed = false;
    double deadline_overrun_ms = 0.0;
    std::string reason;
};

struct SchedulerMetrics {
    uint64_t submitted = 0;
    uint64_t completed = 0;
    uint64_t cancelled = 0;
    uint64_t refused = 0;
    uint64_t refused_protected_conflict = 0;
    uint64_t refused_queue_full = 0;
    uint64_t refused_dep_failed = 0;
    uint64_t stale_rejected = 0;
    uint64_t deferred_events = 0;
    uint64_t deadline_misses = 0;
    uint64_t published = 0;
    uint64_t work_units_executed = 0;
    uint64_t drr_rounds = 0;
    uint64_t max_reserved_units = 0;
    uint64_t current_reserved_units = 0;
    size_t peak_queue = 0;
    size_t current_pending = 0;
    uint64_t backlog_units = 0;
    double max_wait_background_ms = 0.0;
    double max_wait_urgent_ms = 0.0;
    double max_wait_any_ms = 0.0;
    bool impossible_load_explicit = false;
    std::string impossible_load_reason;
};

class WorkScheduler {
public:
    explicit WorkScheduler(SchedulerConfig cfg);

    SubmitResult Submit(const WorkRequest& req, double now_ms);
    bool Cancel(uint64_t id, double now_ms, std::string* reason = nullptr);
    void InvalidateKey(const std::string& key, uint64_t new_revision);

    // Executes at most budget_units of work in this call; resumable cursors.
    uint64_t Step(double now_ms, uint64_t budget_units);

    const SchedulerMetrics& Metrics() const { return metrics_; }
    std::vector<WorkResult> Results() const;
    uint64_t ReservedUnits() const { return reserved_units_; }
    size_t PendingCount() const;
    uint64_t PendingUnits() const;
    void MarkImpossibleLoad(const std::string& reason);

private:
    struct Entry {
        WorkRequest req;
        WorkState state = WorkState::Queued;
        bool started = false;
        bool cancel_requested = false;
        bool miss_counted = false;
        bool reserved = false;
        uint64_t reserved_units = 0;
        uint64_t units_done = 0;
        double submit_ms = 0.0;
        double first_service_ms = -1.0;
        double finish_ms = -1.0;
        bool deadline_missed = false;
        double deadline_overrun_ms = 0.0;
        bool published = false;
        bool counted_pending = false;
        std::string reason;
    };

    bool IsTerminal(uint64_t id) const;
    bool TerminalSuccess(uint64_t id) const;
    bool DependenciesSatisfied(const Entry& e, bool& out_failed) const;
    uint64_t RequiredReservation(const Entry& e) const;
    bool TryReserve(Entry& e);
    void ReleaseReservation(Entry& e);
    void Finish(Entry& e, WorkState state, double now_ms, const std::string& reason);
    void Publish(Entry& e, double now_ms);
    Entry* PickEligible(int work_class, double now_ms);
    void UpdateWaits(double now_ms);
    bool IsEligibleNow(const Entry& e, bool& out_failed) const;
    void PromoteAged(double now_ms);
    void ReleasePendingCounter(Entry& e);

    SchedulerConfig cfg_;
    std::map<uint64_t, Entry> entries_;
    std::deque<uint64_t> queues_[4];
    int64_t deficit_[4] = {0, 0, 0, 0};
    std::map<std::string, uint64_t> revisions_;
    SchedulerMetrics metrics_;
    uint64_t reserved_units_ = 0;
    size_t pending_count_ = 0;
    uint64_t pending_units_ = 0;
};
} // namespace sar
