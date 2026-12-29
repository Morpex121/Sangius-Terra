// SAR <-> SPF neutral offer/request/ACK contract MOCK.
// Status: MOCK_VERIFIED standalone; SPF owns physical invalidity and can reject;
// SAR proposes budget envelopes, never performs a physical mutation.
// No SPF headers or solvers are linked here; this is a versioned mock/reference
// adapter for contract fixtures only (not runtime integration).
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sar {

constexpr const char* kSpfContractVersion = "SAR-SPF-CONTRACT-MOCK-1.0";

enum class SpfStatus {
    Requested = 0,
    Reserved = 1,
    PendingAck = 2,
    AckAppliedPendingReconcile = 3,
    Reconciled = 4,
    Refused = 5,
    Failed = 6,
    RefusedOrUnresolved = 7,
    Cancelled = 8,
    Expired = 9
};

inline const char* SpfStatusName(SpfStatus s) {
    switch (s) {
        case SpfStatus::Requested: return "REQUESTED";
        case SpfStatus::Reserved: return "RESERVED";
        case SpfStatus::PendingAck: return "PENDING";
        case SpfStatus::AckAppliedPendingReconcile: return "APPLIED_ACK_AWAITING_RECONCILE";
        case SpfStatus::Reconciled: return "APPLIED_RECONCILED";
        case SpfStatus::Refused: return "REFUSED";
        case SpfStatus::Failed: return "FAILED";
        case SpfStatus::RefusedOrUnresolved: return "UNRESOLVED";
        case SpfStatus::Cancelled: return "CANCELLED";
        case SpfStatus::Expired: return "EXPIRED";
        default: return "UNKNOWN";
    }
}

struct SpfCostVector {
    double cpu_ms_estimate = 0.0;
    double gpu_ms_estimate = 0.0;
    double vram_mb_estimate = 0.0;
    double confidence = 0.0;        // 0..1
    std::string units = "ms,ms,mb";
    bool measured = false;
};

struct SpfOfferRequest {
    std::string offer_id;
    std::string provider_id = "spf";
    std::string provider_version = "0.1.0-mock";
    std::string matter_id;
    std::string region_id;
    uint64_t state_generation = 0;
    uint64_t state_revision = 0;
    std::string physical_preconditions;
    std::vector<std::string> protected_state;
    std::string allowed_option_id;
    SpfCostVector resource_cost;
    double old_vram_mb = 0.0;       // old resource to be released on reconciliation
    double new_vram_mb = 0.0;       // new resource resident during pending/reconcile
    double peak_transitional_vram_mb = 0.0; // extra reservation for old+new overlap
    double deadline_ms = 0.0;
    std::vector<std::string> dependencies;
    uint64_t validity_epoch = 0;
    uint64_t current_epoch = 0;
    std::string reason;
    std::string owner_id = "spf";
    bool mandatory_support = false;
    double requested_at_ms = 0.0;
};

struct SpfAck {
    std::string ack_id;
    std::string offer_id;
    SpfStatus status = SpfStatus::PendingAck;
    uint64_t state_generation = 0;
    uint64_t state_revision = 0;
    double ack_time_ms = 0.0;
    double measured_freed_vram_mb = 0.0;
    double measured_new_vram_mb = 0.0;
    std::string message;
    bool duplicate = false;
    bool late = false;
    bool stale = false;
};

struct SpfOfferResult {
    bool accepted = false;
    SpfStatus status = SpfStatus::Requested;
    std::string offer_id;
    std::string reason;
    double peak_committed_observed_mb = 0.0;
};

struct SpfLedgerSnapshot {
    double vram_budget_mb = 6144.0;
    double committed_steady_vram_mb = 0.0;
    double transitional_reserved_vram_mb = 0.0;
    double credited_freed_vram_mb = 0.0;
    double reconciled_new_vram_mb = 0.0;
    double peak_committed_observed_mb = 0.0;
    bool overcommitted = false;
    std::string overcommit_reason;
};

class SpfContractMock {
public:
    explicit SpfContractMock(double initial_budget_mb = 6144.0);

    void SetMatterState(const std::string& matter_id, uint64_t generation, uint64_t revision,
                        bool mandatory);
    // Unexpected budget shrink: never force-deallocate; sets explicit overcommitted.
    SpfOfferResult SetVramBudget(double new_budget_mb, double now_ms);

    SpfOfferResult SubmitOffer(const SpfOfferRequest& offer, double now_ms);
    SpfOfferResult ReserveOffer(const std::string& offer_id, double now_ms);
    SpfOfferResult MarkPendingAck(const std::string& offer_id, double now_ms);
    SpfOfferResult CancelOffer(const std::string& offer_id, const std::string& by_owner, double now_ms);
    // ACK confirms state change request but does not credit actual resource usage.
    SpfAck DeliverAck(const SpfAck& ack, double now_ms);
    // Reconciliation confirms actual resource change separately from ACK; credits once.
    SpfOfferResult Reconcile(const std::string& offer_id, double measured_freed_mb,
                             double measured_new_mb, double now_ms);

    SpfOfferResult Expire(const std::string& offer_id, double now_ms);
    // Mandatory support is protected; aging only among feasible optional jobs.
    std::vector<std::string> AdmissionOrder(double now_ms);

    SpfLedgerSnapshot Ledger() const;
    SpfStatus OfferStatus(const std::string& offer_id) const;
    const std::vector<std::string>& Events() const { return events_; }
    void ClearMatterState(const std::string& matter_id);
    // Mock fixture seed for existing committed physical resources (not a mutation API).
    void SeedCommittedUsage(double steady_mb) { committed_steady_mb_ = std::max(0.0, steady_mb); }

private:
    struct MatterState {
        uint64_t generation = 0;
        uint64_t revision = 0;
        bool mandatory = false;
    };
    struct OfferRecord {
        SpfOfferRequest req;
        SpfStatus status = SpfStatus::Requested;
        double reserved_peak_mb = 0.0;
        bool reconciled = false;
        bool ack_delivered = false;
        double wait_since_ms = 0.0;
    };
    void Event(const std::string& s);
    bool TransitionalFits(double peak_mb) const;

    double budget_mb_ = 6144.0;
    double committed_steady_mb_ = 0.0;
    double transitional_reserved_mb_ = 0.0;
    double credited_freed_mb_ = 0.0;
    double reconciled_new_mb_ = 0.0;
    double peak_committed_observed_mb_ = 0.0;
    bool overcommitted_ = false;
    std::string overcommit_reason_;
    std::map<std::string, MatterState> matter_;
    std::map<std::string, OfferRecord> offers_;
    std::set<std::string> seen_ack_ids_;
    std::set<std::string> seen_offer_ids_;
    std::vector<std::string> events_;
};

} // namespace sar
