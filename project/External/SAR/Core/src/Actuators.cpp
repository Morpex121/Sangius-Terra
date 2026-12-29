#include "sar/Actuators.h"

#include <algorithm>
#include <cmath>

namespace sar {

MockActuator::MockActuator(ActuatorConfig cfg) : cfg_(std::move(cfg)) {
    current_level_ = cfg_.start_level;
    fail_remaining_ = cfg_.fail_next ? 1 : 0;
}

Acknowledgement MockActuator::Apply(const ActionRequest& req, double now_ms) {
    auto it = all_acks_.find(req.decision_id);
    if (it != all_acks_.end()) {
        Acknowledgement dup = it->second;
        dup.duplicate = true;
        return dup;
    }
    Acknowledgement ack;
    ack.decision_id = req.decision_id;
    ack.actuator = cfg_.id;
    ack.unit = cfg_.unit;
    ack.completion_ms = now_ms;
    ack.revision = revision_;
    if (!cfg_.available) {
        ack.status = AckStatus::Refused;
        ack.message = "actuator unavailable";
        ++refused_count_;
        all_acks_[req.decision_id] = ack;
        return ack;
    }
    if (req.subsystem != cfg_.owner_subsystem) {
        ack.status = AckStatus::Refused;
        ack.message = "owner conflict: actuator owned by " + cfg_.owner_subsystem;
        ++refused_count_;
        all_acks_[req.decision_id] = ack;
        return ack;
    }
    if (req.to_level < cfg_.min_level || req.to_level > cfg_.max_level) {
        ack.status = AckStatus::Refused;
        ack.message = "target level outside actuator/user bounds";
        ++refused_count_;
        all_acks_[req.decision_id] = ack;
        return ack;
    }
    if (req.to_level == current_level_) {
        // Idempotent: nothing to do, no double resource accounting.
        ack.status = AckStatus::Applied;
        ack.freed_or_applied = 0.0;
        ack.message = "already at target level";
        all_acks_[req.decision_id] = ack;
        return ack;
    }
    const double delta = std::fabs(static_cast<double>(req.to_level - current_level_));
    if (cfg_.latency_ms > 0.0) {
        Pending p;
        p.req = req;
        p.complete_at_ms = now_ms + cfg_.latency_ms;
        p.ack = ack;
        p.ack.status = AckStatus::Pending;
        p.ack.freed_or_applied = 0.0; // PENDING releases are NOT credited
        p.ack.message = "pending release/transition; resource not yet freed";
        pending_[req.decision_id] = p;
        all_acks_[req.decision_id] = p.ack;
        return p.ack;
    }
    if (fail_remaining_ > 0 || cfg_.fail_always) {
        if (fail_remaining_ > 0) { --fail_remaining_; }
        ack.status = AckStatus::Failed;
        ack.freed_or_applied = 0.0;
        ack.message = "actuator failed; state unchanged";
        ++failed_count_;
        all_acks_[req.decision_id] = ack;
        return ack;
    }
    current_level_ = req.to_level;
    ++revision_;
    ack.status = AckStatus::Applied;
    ack.freed_or_applied = delta * cfg_.freed_per_step;
    ack.completion_ms = now_ms;
    ack.revision = revision_;
    ack.message = "applied";
    ++applied_count_;
    finished_[req.decision_id] = ack;
    all_acks_[req.decision_id] = ack;
    return ack;
}

void MockActuator::Tick(double now_ms, std::vector<Acknowledgement>& out) {
    std::vector<std::string> ready;
    for (const auto& kv : pending_) {
        if (now_ms >= kv.second.complete_at_ms) { ready.push_back(kv.first); }
    }
    for (const auto& id : ready) {
        auto it = pending_.find(id);
        if (it == pending_.end()) { continue; }
        Pending p = it->second;
        pending_.erase(it);
        Acknowledgement ack = p.ack;
        ack.status = AckStatus::Applied;
        ack.duplicate = false;
        if (fail_remaining_ > 0 || cfg_.fail_always) {
            if (fail_remaining_ > 0) { --fail_remaining_; }
            ack.status = AckStatus::Failed;
            ack.freed_or_applied = 0.0;
            ack.message = "actuator failed after pending; state unchanged";
            ++failed_count_;
        } else {
            const double delta = std::fabs(static_cast<double>(p.req.to_level - current_level_));
            current_level_ = p.req.to_level;
            ++revision_;
            ack.freed_or_applied = delta * cfg_.freed_per_step;
            ack.completion_ms = now_ms;
            ack.revision = revision_;
            ack.message = "applied after pending";
            ++applied_count_;
        }
        finished_[id] = ack;
        all_acks_[id] = ack;
        out.push_back(ack);
    }
}

ActuatorInfo MockActuator::Info() const {
    ActuatorInfo i;
    i.id = cfg_.id;
    i.owner_subsystem = cfg_.owner_subsystem;
    i.resource = cfg_.resource;
    i.mock = cfg_.mock;
    i.implementation = cfg_.implementation;
    i.available = cfg_.available;
    i.unit = cfg_.unit;
    i.current_level = current_level_;
    i.min_level = cfg_.min_level;
    i.max_level = cfg_.max_level;
    i.pending_count = static_cast<int>(pending_.size());
    i.applied_count = applied_count_;
    i.failed_count = failed_count_;
    i.refused_count = refused_count_;
    i.status = !cfg_.available ? "UNAVAILABLE" : (pending_.empty() ? "READY" : "PENDING");
    i.notes = cfg_.notes;
    return i;
}

void ActuatorRegistry::Register(std::shared_ptr<IActuator> actuator) {
    if (!actuator) { return; }
    const std::string id = actuator->Config().id;
    actuators_[id] = actuator;
    const std::string owner = actuator->Config().owner_subsystem;
    auto it = owner_claims_.find(id);
    if (it == owner_claims_.end()) { owner_claims_[id] = owner; }
    else if (it->second != owner) { ++conflict_count_; }
}

bool ActuatorRegistry::Has(const std::string& action_id) const {
    auto it = actuators_.find(action_id);
    return it != actuators_.end() && it->second && it->second->Config().available;
}

std::shared_ptr<IActuator> ActuatorRegistry::Get(const std::string& action_id) const {
    auto it = actuators_.find(action_id);
    return it == actuators_.end() ? nullptr : it->second;
}

bool ActuatorRegistry::Dispatch(const ActionRequest& req, double now_ms, Acknowledgement& out) {
    auto ait = actuators_.find(req.action_id);
    if (ait == actuators_.end() || !ait->second->Config().available) {
        out = Acknowledgement();
        out.decision_id = req.decision_id;
        out.actuator = req.action_id;
        out.status = AckStatus::Refused;
        out.completion_ms = now_ms;
        out.message = "actuator missing or unavailable";
        return false;
    }
    auto dit = ack_by_decision_.find(req.decision_id);
    if (dit != ack_by_decision_.end()) {
        out = dit->second;
        out.duplicate = true;
        ++duplicate_count_;
        return true;
    }
    auto oit = owner_claims_.find(req.action_id);
    if (oit != owner_claims_.end() && oit->second != req.subsystem) {
        out = Acknowledgement();
        out.decision_id = req.decision_id;
        out.actuator = req.action_id;
        out.status = AckStatus::Refused;
        out.completion_ms = now_ms;
        out.message = "owner conflict: claimed by " + oit->second;
        ++conflict_count_;
        ack_by_decision_[req.decision_id] = out;
        return true;
    }
    out = ait->second->Apply(req, now_ms);
    ack_by_decision_[req.decision_id] = out;
    return true;
}

std::vector<Acknowledgement> ActuatorRegistry::Tick(double now_ms) {
    std::vector<Acknowledgement> completed;
    for (auto& kv : actuators_) {
        std::vector<Acknowledgement> local;
        kv.second->Tick(now_ms, local);
        for (auto& ack : local) {
            auto it = ack_by_decision_.find(ack.decision_id);
            if (it != ack_by_decision_.end() && it->second.status != AckStatus::Pending) {
                // Duplicate completion acknowledgement: never double-credit.
                continue;
            }
            ack_by_decision_[ack.decision_id] = ack;
            completed.push_back(ack);
        }
    }
    return completed;
}

std::vector<ActuatorInfo> ActuatorRegistry::List() const {
    std::vector<ActuatorInfo> out;
    for (const auto& kv : actuators_) { out.push_back(kv.second->Info()); }
    return out;
}

std::vector<Acknowledgement> ActuatorRegistry::AllAcks() const {
    std::vector<Acknowledgement> out;
    for (const auto& kv : ack_by_decision_) { out.push_back(kv.second); }
    return out;
}

} // namespace sar
