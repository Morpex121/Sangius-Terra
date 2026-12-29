#include "sar/SpfContract.h"

#include <algorithm>
#include <cmath>

namespace sar {

SpfContractMock::SpfContractMock(double initial_budget_mb) : budget_mb_(initial_budget_mb) {}

void SpfContractMock::Event(const std::string& s) {
    if (events_.size() < 512) { events_.push_back(s); }
}

void SpfContractMock::SetMatterState(const std::string& matter_id, uint64_t generation,
                                     uint64_t revision, bool mandatory) {
    MatterState& m = matter_[matter_id];
    m.generation = generation;
    m.revision = revision;
    m.mandatory = mandatory;
}

void SpfContractMock::ClearMatterState(const std::string& matter_id) {
    matter_.erase(matter_id);
}

bool SpfContractMock::TransitionalFits(double peak_mb) const {
    return (committed_steady_mb_ + transitional_reserved_mb_ + peak_mb) <= budget_mb_ + 1e-9;
}

SpfOfferResult SpfContractMock::SetVramBudget(double new_budget_mb, double now_ms) {
    (void)now_ms;
    budget_mb_ = std::max(0.0, new_budget_mb);
    const double committed = committed_steady_mb_ + transitional_reserved_mb_;
    SpfOfferResult r;
    r.peak_committed_observed_mb = peak_committed_observed_mb_;
    if (committed > budget_mb_ + 1e-9) {
        overcommitted_ = true;
        overcommit_reason_ = "unexpected_budget_shrink_below_committed_usage; forced_deallocation_forbidden; new allocations refused; safe allowed releases only";
        r.accepted = false;
        r.status = SpfStatus::RefusedOrUnresolved;
        r.reason = "OVERCOMMITTED_EXPLICIT: " + overcommit_reason_;
        Event("BUDGET_SHRINK_OVERCOMMITTED budget=" + std::to_string(budget_mb_) +
              " committed=" + std::to_string(committed));
    } else {
        overcommitted_ = false;
        overcommit_reason_.clear();
        r.accepted = true;
        r.status = SpfStatus::Reserved;
        r.reason = "budget_updated";
        Event("BUDGET_UPDATED budget=" + std::to_string(budget_mb_));
    }
    return r;
}

SpfOfferResult SpfContractMock::SubmitOffer(const SpfOfferRequest& offer, double now_ms) {
    SpfOfferResult r;
    r.offer_id = offer.offer_id;
    r.peak_committed_observed_mb = peak_committed_observed_mb_;
    if (offer.offer_id.empty() || seen_offer_ids_.count(offer.offer_id)) {
        r.reason = "duplicate_offer_id";
        r.status = SpfStatus::Refused;
        return r;
    }
    seen_offer_ids_.insert(offer.offer_id);
    if (offer.provider_id != "spf" || offer.provider_version.empty()) {
        r.reason = "provider_mismatch";
        r.status = SpfStatus::Refused;
        return r;
    }
    if (offer.validity_epoch != 0 && offer.current_epoch != 0 &&
        offer.validity_epoch < offer.current_epoch) {
        r.reason = "expired_validity_epoch";
        r.status = SpfStatus::Expired;
        return r;
    }
    auto mit = matter_.find(offer.matter_id);
    if (mit == matter_.end()) {
        r.reason = "unknown_matter_identity";
        r.status = SpfStatus::RefusedOrUnresolved;
        return r;
    }
    if (offer.state_generation != mit->second.generation ||
        offer.state_revision != mit->second.revision) {
        r.reason = "stale_generation_or_revision";
        r.status = SpfStatus::Refused;
        Event("OFFER_STALE_REFUSED " + offer.offer_id);
        return r;
    }
    if (offer.protected_state.empty()) {
        r.reason = "missing_protected_state_declaration";
        r.status = SpfStatus::Refused;
        return r;
    }
    if (overcommitted_) {
        r.reason = "overcommitted_new_allocation_refused: " + overcommit_reason_;
        r.status = SpfStatus::RefusedOrUnresolved;
        return r;
    }
    OfferRecord rec;
    rec.req = offer;
    rec.status = SpfStatus::Requested;
    rec.wait_since_ms = now_ms;
    offers_[offer.offer_id] = rec;
    r.accepted = true;
    r.status = SpfStatus::Requested;
    r.reason = "offer_registered";
    Event("OFFER_REQUESTED " + offer.offer_id);
    return r;
}

SpfOfferResult SpfContractMock::ReserveOffer(const std::string& offer_id, double now_ms) {
    (void)now_ms;
    SpfOfferResult r;
    r.offer_id = offer_id;
    r.peak_committed_observed_mb = peak_committed_observed_mb_;
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) { r.reason = "unknown_offer"; r.status = SpfStatus::Refused; return r; }
    OfferRecord& rec = it->second;
    if (rec.status != SpfStatus::Requested) {
        r.reason = "not_in_requested_state"; r.status = SpfStatus::Refused; return r;
    }
    if (overcommitted_) {
        rec.status = SpfStatus::RefusedOrUnresolved;
        r.reason = "overcommitted_refused_by_contract"; r.status = rec.status;
        return r;
    }
    const double peak = std::max(0.0, rec.req.peak_transitional_vram_mb);
    if (!TransitionalFits(peak)) {
        if (rec.req.mandatory_support) {
            // Mandatory old support is retained; new mandatory admission conflict explicit.
            rec.status = SpfStatus::RefusedOrUnresolved;
            r.reason = "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT: old support protected";
            r.status = rec.status;
            Event("MANDATORY_CONFLICT " + offer_id);
        } else {
            rec.status = SpfStatus::Refused;
            r.reason = "insufficient_budget_for_peak_transitional_reservation";
            r.status = rec.status;
        }
        return r;
    }
    transitional_reserved_mb_ += peak;
    rec.reserved_peak_mb = peak;
    rec.status = SpfStatus::Reserved;
    peak_committed_observed_mb_ = std::max(peak_committed_observed_mb_,
        committed_steady_mb_ + transitional_reserved_mb_);
    r.accepted = true; r.status = rec.status; r.reason = "reserved_peak_transitional";
    r.peak_committed_observed_mb = peak_committed_observed_mb_;
    Event("OFFER_RESERVED " + offer_id);
    return r;
}

SpfOfferResult SpfContractMock::MarkPendingAck(const std::string& offer_id, double now_ms) {
    (void)now_ms;
    SpfOfferResult r;
    r.offer_id = offer_id;
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) { r.reason = "unknown_offer"; r.status = SpfStatus::Refused; return r; }
    OfferRecord& rec = it->second;
    if (rec.status != SpfStatus::Reserved) {
        r.reason = "not_reserved"; r.status = SpfStatus::Refused; return r;
    }
    rec.status = SpfStatus::PendingAck;
    r.accepted = true; r.status = rec.status; r.reason = "awaiting_ack";
    return r;
}

SpfOfferResult SpfContractMock::CancelOffer(const std::string& offer_id, const std::string& by_owner,
                                            double now_ms) {
    (void)now_ms;
    SpfOfferResult r;
    r.offer_id = offer_id;
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) { r.reason = "unknown_offer"; r.status = SpfStatus::Refused; return r; }
    OfferRecord& rec = it->second;
    if (rec.req.owner_id != by_owner) {
        r.reason = "owner_conflict_cancel_refused"; r.status = SpfStatus::Refused;
        Event("CANCEL_OWNER_CONFLICT " + offer_id);
        return r;
    }
    if (rec.req.mandatory_support) {
        r.reason = "mandatory_support_protected_not_cancellable"; r.status = SpfStatus::Refused;
        return r;
    }
    if (rec.status == SpfStatus::Reserved || rec.status == SpfStatus::PendingAck) {
        transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
        rec.reserved_peak_mb = 0.0;
    }
    rec.status = SpfStatus::Cancelled;
    r.accepted = true; r.status = rec.status; r.reason = "cancelled_released_reservation";
    Event("OFFER_CANCELLED " + offer_id);
    return r;
}

SpfOfferResult SpfContractMock::Expire(const std::string& offer_id, double now_ms) {
    (void)now_ms;
    SpfOfferResult r;
    r.offer_id = offer_id;
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) { r.reason = "unknown_offer"; r.status = SpfStatus::Refused; return r; }
    OfferRecord& rec = it->second;
    if (rec.status == SpfStatus::Reserved || rec.status == SpfStatus::PendingAck) {
        transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
        rec.reserved_peak_mb = 0.0;
    }
    rec.status = SpfStatus::Expired;
    r.accepted = true; r.status = rec.status; r.reason = "expired";
    return r;
}

SpfAck SpfContractMock::DeliverAck(const SpfAck& ack, double now_ms) {
    SpfAck out = ack;
    if (!ack.ack_id.empty() && seen_ack_ids_.count(ack.ack_id)) {
        out.duplicate = true;
        out.status = SpfStatus::Refused;
        out.message = "duplicate_ack_id_ignored";
        return out;
    }
    if (!ack.ack_id.empty()) { seen_ack_ids_.insert(ack.ack_id); }
    auto it = offers_.find(ack.offer_id);
    if (it == offers_.end()) {
        out.status = SpfStatus::Refused; out.message = "unknown_offer"; return out;
    }
    OfferRecord& rec = it->second;
    if (rec.status == SpfStatus::Cancelled || rec.status == SpfStatus::Expired ||
        rec.status == SpfStatus::Refused || rec.status == SpfStatus::Failed) {
        out.late = true;
        out.status = SpfStatus::Expired;
        out.message = "late_ack_rejected_after_terminal_state";
        Event("LATE_ACK_REJECTED " + ack.offer_id);
        return out;
    }
    auto mit = matter_.find(rec.req.matter_id);
    if ((mit != matter_.end() && (ack.state_generation != mit->second.generation ||
                                  ack.state_revision != mit->second.revision)) ||
        ack.state_generation != rec.req.state_generation ||
        ack.state_revision != rec.req.state_revision) {
        out.stale = true;
        out.status = SpfStatus::Refused;
        out.message = "stale_generation_revision_ack_rejected";
        Event("STALE_ACK_REJECTED " + ack.offer_id);
        return out;
    }
    if (rec.status != SpfStatus::PendingAck && rec.status != SpfStatus::Reserved) {
        out.status = SpfStatus::Refused;
        out.message = "ack_not_expected_in_state";
        return out;
    }
    if (ack.status == SpfStatus::Failed || ack.status == SpfStatus::Refused) {
        transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
        rec.reserved_peak_mb = 0.0;
        rec.status = ack.status == SpfStatus::Failed ? SpfStatus::Failed : SpfStatus::Refused;
        out.status = rec.status;
        out.message = "failure_ack_released_reservation_no_credit";
        return out;
    }
    if (ack.status == SpfStatus::AckAppliedPendingReconcile || ack.status == SpfStatus::Reconciled) {
        // ACK alone accepts the state change request, NOT the resource ledger change.
        rec.status = SpfStatus::AckAppliedPendingReconcile;
        rec.ack_delivered = true;
        out.status = rec.status;
        out.message = "ack_accepted_pending_reconciliation; no resource credit yet";
        (void)now_ms;
        Event("ACK_APPLIED_PENDING_RECONCILE " + ack.offer_id);
        return out;
    }
    out.status = SpfStatus::Refused;
    out.message = "unsupported_ack_status";
    return out;
}

SpfOfferResult SpfContractMock::Reconcile(const std::string& offer_id, double measured_freed_mb,
                                          double measured_new_mb, double now_ms) {
    (void)now_ms;
    SpfOfferResult r;
    r.offer_id = offer_id;
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) { r.reason = "unknown_offer"; r.status = SpfStatus::Refused; return r; }
    OfferRecord& rec = it->second;
    if (rec.reconciled) {
        r.reason = "duplicate_reconciliation_ignored_no_double_credit";
        r.status = rec.status;
        r.peak_committed_observed_mb = peak_committed_observed_mb_;
        return r;
    }
    if (rec.status != SpfStatus::AckAppliedPendingReconcile) {
        r.reason = "reconcile_requires_ack_applied_state";
        r.status = SpfStatus::Refused;
        return r;
    }
    const double freed = std::max(0.0, measured_freed_mb);
    const double newv = std::max(0.0, measured_new_mb);
    transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
    rec.reserved_peak_mb = 0.0;
    committed_steady_mb_ = std::max(0.0, committed_steady_mb_ - freed + newv);
    credited_freed_mb_ += freed;
    reconciled_new_mb_ += newv;
    rec.reconciled = true;
    rec.status = SpfStatus::Reconciled;
    const double committed = committed_steady_mb_ + transitional_reserved_mb_;
    if (committed <= budget_mb_ + 1e-9) {
        overcommitted_ = false;
        overcommit_reason_.clear();
    }
    r.accepted = true; r.status = rec.status;
    r.reason = "reconciled_measured_resource_change_credited_once";
    r.peak_committed_observed_mb = peak_committed_observed_mb_;
    Event("RECONCILED " + offer_id);
    return r;
}

std::vector<std::string> SpfContractMock::AdmissionOrder(double now_ms) {
    std::vector<std::string> mandatory;
    std::vector<std::pair<double, std::string>> optional_feasible;
    for (const auto& kv : offers_) {
        const OfferRecord& rec = kv.second;
        if (rec.status != SpfStatus::Requested) { continue; }
        if (rec.req.mandatory_support) {
            mandatory.push_back(kv.first); // never aged/rotated by fairness
        } else if (!overcommitted_ &&
                   TransitionalFits(std::max(0.0, rec.req.peak_transitional_vram_mb))) {
            optional_feasible.push_back({rec.wait_since_ms, kv.first});
        }
    }
    // Oldest waiting optional feasible jobs first; aging only among feasible optional.
    std::sort(optional_feasible.begin(), optional_feasible.end(),
              [&](const std::pair<double, std::string>& a, const std::pair<double, std::string>& b) {
                  const double age_a = now_ms - a.first;
                  const double age_b = now_ms - b.first;
                  if (age_a != age_b) { return age_a > age_b; }
                  return a.second < b.second;
              });
    std::sort(mandatory.begin(), mandatory.end());
    std::vector<std::string> out = mandatory;
    for (const auto& p : optional_feasible) { out.push_back(p.second); }
    return out;
}

SpfLedgerSnapshot SpfContractMock::Ledger() const {
    SpfLedgerSnapshot s;
    s.vram_budget_mb = budget_mb_;
    s.committed_steady_vram_mb = committed_steady_mb_;
    s.transitional_reserved_vram_mb = transitional_reserved_mb_;
    s.credited_freed_vram_mb = credited_freed_mb_;
    s.reconciled_new_vram_mb = reconciled_new_mb_;
    s.peak_committed_observed_mb = peak_committed_observed_mb_;
    s.overcommitted = overcommitted_;
    s.overcommit_reason = overcommit_reason_;
    return s;
}

SpfStatus SpfContractMock::OfferStatus(const std::string& offer_id) const {
    auto it = offers_.find(offer_id);
    return it == offers_.end() ? SpfStatus::Refused : it->second.status;
}

} // namespace sar
