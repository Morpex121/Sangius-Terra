#include "sar/WorkScheduler.h"

#include <algorithm>
#include <cmath>

namespace sar {

WorkScheduler::WorkScheduler(SchedulerConfig cfg) : cfg_(cfg) {
    for (int i = 0; i < 4; ++i) { deficit_[i] = 0; }
}

bool WorkScheduler::IsTerminal(uint64_t id) const {
    auto it = entries_.find(id);
    if (it == entries_.end()) { return true; }
    const WorkState s = it->second.state;
    return s == WorkState::Completed || s == WorkState::Cancelled ||
           s == WorkState::Refused || s == WorkState::StaleRejected;
}

bool WorkScheduler::TerminalSuccess(uint64_t id) const {
    auto it = entries_.find(id);
    return it != entries_.end() && it->second.state == WorkState::Completed &&
           it->second.reason != "stale_result_rejected" && it->second.reason != "refused_dep_failed";
}

bool WorkScheduler::DependenciesSatisfied(const Entry& e, bool& out_failed) const {
    out_failed = false;
    for (uint64_t dep : e.req.dependencies) {
        auto it = entries_.find(dep);
        if (it == entries_.end()) { out_failed = true; return false; }
        const Entry& d = it->second;
        if (d.state == WorkState::Cancelled || d.state == WorkState::Refused ||
            d.state == WorkState::StaleRejected) {
            out_failed = true;
            return false;
        }
        if (d.state != WorkState::Completed) { return false; }
        if (!d.published && d.reason != "published") {
            // Completed but not published (stale) blocks dependent publication.
            out_failed = true;
            return false;
        }
    }
    return true;
}

uint64_t WorkScheduler::RequiredReservation(const Entry& e) const {
    if (e.req.critical || e.req.required) { return e.req.remaining_units; }
    return std::min<uint64_t>(e.req.remaining_units, cfg_.max_noncritical_reservation);
}

bool WorkScheduler::TryReserve(Entry& e) {
    if (e.reserved) { return true; }
    const uint64_t need = RequiredReservation(e);
    if (need == 0) { return false; }
    const bool protected_class = e.req.work_class <= 1 || e.req.critical || e.req.required;
    const uint64_t limit = protected_class
        ? cfg_.hard_cap_units
        : (cfg_.hard_cap_units > cfg_.protected_reserve_units
               ? cfg_.hard_cap_units - cfg_.protected_reserve_units
               : 0);
    if (reserved_units_ + need > limit) { return false; }
    reserved_units_ += need;
    e.reserved = true;
    e.reserved_units = need;
    if (reserved_units_ > metrics_.max_reserved_units) { metrics_.max_reserved_units = reserved_units_; }
    return true;
}

void WorkScheduler::ReleaseReservation(Entry& e) {
    if (!e.reserved) { return; }
    reserved_units_ = reserved_units_ >= e.reserved_units ? reserved_units_ - e.reserved_units : 0;
    e.reserved = false;
    e.reserved_units = 0;
}

void WorkScheduler::ReleasePendingCounter(Entry& e) {
    if (e.counted_pending) {
        if (pending_count_ > 0) { --pending_count_; }
        pending_units_ = pending_units_ >= e.req.remaining_units ? pending_units_ - e.req.remaining_units : 0;
        e.counted_pending = false;
    }
}

void WorkScheduler::Finish(Entry& e, WorkState state, double now_ms, const std::string& reason) {
    ReleasePendingCounter(e);
    e.state = state;
    e.reason = reason;
    e.finish_ms = now_ms;
    if (state == WorkState::Completed) {
        if (e.req.due_ms > 0.0 && now_ms > e.req.due_ms && !e.miss_counted) {
            e.miss_counted = true;
            ++metrics_.deadline_misses;
            e.deadline_missed = true;
            e.deadline_overrun_ms = now_ms - e.req.due_ms;
        }
        ++metrics_.completed;
    } else if (state == WorkState::Cancelled) {
        ++metrics_.cancelled;
    } else if (state == WorkState::Refused) {
        ++metrics_.refused;
    } else if (state == WorkState::StaleRejected) {
        ++metrics_.stale_rejected;
    }
    ReleaseReservation(e);
}

void WorkScheduler::Publish(Entry& e, double now_ms) {
    uint64_t current = 0;
    auto it = revisions_.find(e.req.key);
    if (it != revisions_.end()) { current = it->second; }
    if (current != e.req.expected_revision) {
        Finish(e, WorkState::StaleRejected, now_ms, "stale_result_rejected");
        return;
    }
    bool dep_failed = false;
    if (!DependenciesSatisfied(e, dep_failed)) {
        if (dep_failed) {
            // dependent publication refused explicitly; never silently published
            Finish(e, WorkState::StaleRejected, now_ms, "stale_dependency_result");
            return;
        }
    }
    ReleasePendingCounter(e);
    e.reason = "published";
    e.state = WorkState::Completed;
    e.finish_ms = now_ms;
    e.published = true;
    if (e.req.due_ms > 0.0 && now_ms > e.req.due_ms) {
        e.miss_counted = true;
        ++metrics_.deadline_misses;
        e.deadline_missed = true;
        e.deadline_overrun_ms = now_ms - e.req.due_ms;
    }
    ++metrics_.published;
    ++metrics_.completed;
    ReleaseReservation(e);
}

bool WorkScheduler::IsEligibleNow(const Entry& e, bool& out_failed) const {
    out_failed = false;
    if (e.state != WorkState::Queued && e.state != WorkState::Running) { return false; }
    if (e.cancel_requested) { return false; }
    return DependenciesSatisfied(e, out_failed);
}

WorkScheduler::Entry* WorkScheduler::PickEligible(int work_class, double now_ms) {
    auto& q = queues_[work_class];
    size_t i = 0;
    while (i < q.size()) {
        const uint64_t id = q[i];
        auto it = entries_.find(id);
        if (it == entries_.end() || IsTerminal(id)) {
            if (i == 0) { q.pop_front(); } else { q.erase(q.begin() + static_cast<std::ptrdiff_t>(i)); }
            continue;
        }
        Entry& e = it->second;
        bool failed = false;
        if (!IsEligibleNow(e, failed)) {
            if (failed) {
                Finish(e, WorkState::Refused, now_ms, "refused_dep_failed");
                ++metrics_.refused_dep_failed;
                if (i == 0) { q.pop_front(); } else { q.erase(q.begin() + static_cast<std::ptrdiff_t>(i)); }
                continue;
            }
            ++i;
            continue;
        }
        return &e;
    }
    return nullptr;
}

void WorkScheduler::PromoteAged(double now_ms) {
    if (cfg_.aging_ms <= 0.0) { return; }
    for (int cls = 0; cls < 4; ++cls) {
        auto& q = queues_[cls];
        if (q.empty()) { continue; }
        bool any_aged = false;
        for (uint64_t id : q) {
            auto it = entries_.find(id);
            if (it != entries_.end() && (it->second.state == WorkState::Queued || it->second.state == WorkState::Running) &&
                (now_ms - it->second.submit_ms) >= cfg_.aging_ms) { any_aged = true; break; }
        }
        if (!any_aged) { continue; }
        std::deque<uint64_t> aged, rest;
        for (uint64_t id : q) {
            auto it = entries_.find(id);
            if (it != entries_.end() && (now_ms - it->second.submit_ms) >= cfg_.aging_ms) { aged.push_back(id); }
            else { rest.push_back(id); }
        }
        q.clear();
        for (uint64_t id : aged) { q.push_back(id); }
        for (uint64_t id : rest) { q.push_back(id); }
    }
}

void WorkScheduler::UpdateWaits(double now_ms) {
    for (auto& kv : entries_) {
        Entry& e = kv.second;
        if (e.state == WorkState::Queued || e.state == WorkState::Running) {
            const double wait = now_ms - e.submit_ms;
            if (wait > metrics_.max_wait_any_ms) { metrics_.max_wait_any_ms = wait; }
            if (e.req.work_class == 3 && wait > metrics_.max_wait_background_ms) {
                metrics_.max_wait_background_ms = wait;
            }
            if (e.req.work_class == 1 && wait > metrics_.max_wait_urgent_ms) {
                metrics_.max_wait_urgent_ms = wait;
            }
            if (e.req.due_ms > 0.0 && now_ms > e.req.due_ms && !e.miss_counted) {
                // Deadline already missed while still waiting: explicit, not hidden.
                e.miss_counted = true;
                ++metrics_.deadline_misses;
                e.deadline_missed = true;
                e.deadline_overrun_ms = now_ms - e.req.due_ms;
            }
        }
    }
}

SubmitResult WorkScheduler::Submit(const WorkRequest& req, double now_ms) {
    if (req.id == 0 || req.total_units == 0 || req.work_class < 0 || req.work_class > 3) {
        return SubmitResult::RefusedInvalid;
    }
    if (entries_.find(req.id) != entries_.end()) {
        return SubmitResult::RefusedDuplicateId;
    }
    if (PendingCount() >= cfg_.max_pending) {
        ++metrics_.refused_queue_full;
        return SubmitResult::RefusedQueueFull;
    }
    Entry e;
    e.req = req;
    if (e.req.remaining_units == 0) { e.req.remaining_units = e.req.total_units; }
    e.state = WorkState::Queued;
    e.submit_ms = now_ms;
    // Required/critical request larger than the hard cap cannot ever fit: refuse
    // explicitly at admission instead of overrunning the cap or silently dropping.
    if ((e.req.critical || e.req.required) && e.req.remaining_units > cfg_.hard_cap_units) {
        e.state = WorkState::Refused;
        e.finish_ms = now_ms;
        e.reason = "refused_required_exceeds_hard_cap";
        ++metrics_.refused;
        ++metrics_.refused_protected_conflict;
        entries_[req.id] = e;
        ++metrics_.submitted;
        return SubmitResult::Accepted; // accepted as an explicit structured REFUSED record
    }
    e.counted_pending = true;
    entries_[req.id] = e;
    // Queue ordered by (effective due, submit_ms, id). Append is O(1) for bursts.
    auto &q = queues_[req.work_class];
    auto key_less = [&](uint64_t a, uint64_t b) {
        const auto &ea = entries_[a];
        const auto &eb = entries_[b];
        const double da = ea.req.due_ms > 0.0 ? ea.req.due_ms : 1e18;
        const double db = eb.req.due_ms > 0.0 ? eb.req.due_ms : 1e18;
        if (da != db) { return da < db; }
        if (ea.submit_ms != eb.submit_ms) { return ea.submit_ms < eb.submit_ms; }
        return a < b;
    };
    if (q.empty() || !key_less(req.id, q.back())) {
        q.push_back(req.id);
    } else {
        size_t lo = 0, hi = q.size();
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            if (key_less(req.id, q[mid])) { hi = mid; } else { lo = mid + 1; }
        }
        if (lo == q.size()) { q.push_back(req.id); }
        else { q.insert(q.begin() + static_cast<std::ptrdiff_t>(lo), req.id); }
    }
    ++metrics_.submitted;
    ++pending_count_;
    pending_units_ += req.remaining_units;
    if (pending_count_ > metrics_.peak_queue) { metrics_.peak_queue = pending_count_; }
    return SubmitResult::Accepted;
}

bool WorkScheduler::Cancel(uint64_t id, double now_ms, std::string* reason) {
    auto it = entries_.find(id);
    if (it == entries_.end()) {
        if (reason) { *reason = "unknown_id"; }
        return false;
    }
    Entry& e = it->second;
    if (IsTerminal(id)) {
        if (reason) { *reason = "already_terminal"; }
        return false;
    }
    if (!e.req.cancellable) {
        if (reason) { *reason = "non_cancellable_protected"; }
        return false;
    }
    if (e.state == WorkState::Queued && !e.reserved) {
        Finish(e, WorkState::Cancelled, now_ms, "cancelled_before_start");
        return true;
    }
    // Running: stop at the next bounded unit boundary.
    e.cancel_requested = true;
    if (reason) { *reason = "cancel_requested"; }
    return true;
}

void WorkScheduler::InvalidateKey(const std::string& key, uint64_t new_revision) {
    revisions_[key] = new_revision;
}

uint64_t WorkScheduler::Step(double now_ms, uint64_t budget_units) {
    uint64_t executed = 0;
    PromoteAged(now_ms);
    UpdateWaits(now_ms);
    // Cancel requested running requests at the boundary.
    for (auto& kv : entries_) {
        Entry& e = kv.second;
        if (e.cancel_requested && (e.state == WorkState::Running || e.state == WorkState::Queued)) {
            Finish(e, WorkState::Cancelled, now_ms, "cancelled_at_boundary");
        }
    }
    if (budget_units == 0) { return 0; }
    bool any_progress = true;
    while (executed < budget_units && any_progress) {
        any_progress = false;
        ++metrics_.drr_rounds;
        for (int cls = 0; cls < 4 && executed < budget_units; ++cls) {
            if (queues_[cls].empty()) { deficit_[cls] = 0; continue; }
            deficit_[cls] += static_cast<int64_t>(cfg_.class_quantum[cls]);
            bool class_progress = true;
            while (deficit_[cls] > 0 && executed < budget_units && class_progress) {
                class_progress = false;
                Entry* e = PickEligible(cls, now_ms);
                if (!e) { deficit_[cls] = 0; break; }
                if (e->cancel_requested) {
                    Finish(*e, WorkState::Cancelled, now_ms, "cancelled_at_boundary");
                    class_progress = true;
                    any_progress = true;
                    continue;
                }
                bool failed = false;
                if (!DependenciesSatisfied(*e, failed)) { continue; }
                const bool protected_class = e->req.critical || e->req.required ||
                                             e->req.work_class <= 1;
                if (!TryReserve(*e)) {
                    if (protected_class && (e->req.critical || e->req.required)) {
                        // Existing protected support (or cap) occupies capacity:
                        // protect old support, reject the new required request.
                        Finish(*e, WorkState::Refused, now_ms,
                               "refused_protected_conflict_existing_support_protected");
                        ++metrics_.refused_protected_conflict;
                        class_progress = true;
                        any_progress = true;
                        continue;
                    }
                    ++metrics_.deferred_events;
                    class_progress = false;
                    break;
                }
                if (!e->started) {
                    e->started = true;
                    e->state = WorkState::Running;
                    e->first_service_ms = now_ms;
                }
                const uint64_t slice = std::min<uint64_t>(
                    {static_cast<uint64_t>(deficit_[cls]), budget_units - executed,
                     e->req.remaining_units});
                if (slice == 0) { continue; }
                e->req.remaining_units -= slice;
                e->units_done += slice;
                deficit_[cls] -= static_cast<int64_t>(slice);
                executed += slice;
                metrics_.work_units_executed += slice;
                class_progress = true;
                any_progress = true;
                if (e->req.remaining_units == 0) {
                    Publish(*e, now_ms);
                    // Publish may have set state terminal; queue cleanup happens on pick.
                }
            }
        }
    }
    // Clean terminal entries out of queues.
    for (int cls = 0; cls < 4; ++cls) {
        std::deque<uint64_t> kept;
        for (uint64_t id : queues_[cls]) {
            if (!IsTerminal(id)) { kept.push_back(id); }
        }
        queues_[cls].swap(kept);
    }
    metrics_.current_reserved_units = reserved_units_;
    metrics_.current_pending = pending_count_;
    uint64_t backlog = 0;
    for (const auto& kv : entries_) {
        if (!IsTerminal(kv.first)) { backlog += kv.second.req.remaining_units; }
    }
    metrics_.backlog_units = backlog;
    return executed;
}

std::vector<WorkResult> WorkScheduler::Results() const {
    std::vector<WorkResult> out;
    out.reserve(entries_.size());
    for (const auto& kv : entries_) {
        const Entry& e = kv.second;
        WorkResult r;
        r.id = e.req.id;
        r.state = e.state;
        r.submit_ms = e.submit_ms;
        r.first_service_ms = e.first_service_ms;
        r.finish_ms = e.finish_ms;
        r.units_done = e.units_done;
        r.published = e.published;
        r.deadline_missed = e.deadline_missed;
        r.deadline_overrun_ms = e.deadline_overrun_ms;
        r.reason = e.reason;
        out.push_back(r);
    }
    return out;
}

size_t WorkScheduler::PendingCount() const { return pending_count_; }

uint64_t WorkScheduler::PendingUnits() const { return pending_units_; }

void WorkScheduler::MarkImpossibleLoad(const std::string& reason) {
    metrics_.impossible_load_explicit = true;
    metrics_.impossible_load_reason = reason;
}

} // namespace sar
