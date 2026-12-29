// Canonical SPF-SAR-2.0 wire contract adapter / transactional resource ledger.
// SAR owns budgets, priorities, capacity and queues only. SPF owns physical
// admissibility/caps/protected support. No runtime bridge, no automatic actuator.
#pragma once

#include "sar/JsonValue.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sar {

constexpr const char* kSpfContractV2Version = "SPF-SAR-2.0";
constexpr const char* kSpfSchemaV2Version = "2.0";

class SpfContractV2 {
public:
    SpfContractV2(double initial_committed_mb = 5000.0, double initial_cap_mb = 6144.0,
                  int mandatory_required = 20, int mandatory_cap = 40);

    // Reference epoch/locality come from the canonical SPF reference offer fixture.
    void SetReference(const JsonValue& reference_offer);

    // Wire-level operations. Messages are canonical SPF-SAR-2.0 JSON objects.
    JsonValue SubmitOffer(const JsonValue& offer);
    JsonValue ReserveOffer(const std::string& offer_id);
    JsonValue MarkPending(const std::string& offer_id);
    JsonValue SubmitAck(const JsonValue& ack);
    JsonValue Reconcile(const JsonValue& msg);
    JsonValue CancelOffer(const JsonValue& msg);
    JsonValue ExpireOffer(const JsonValue& msg);
    JsonValue ApplyCapacityShrink(const JsonValue& msg);
    JsonValue AttemptProtectedSupportRelease(const std::string& offer_id);

    // Deterministic admission helpers (no wire semantics invented).
    JsonValue AdmissionPlan(const std::vector<std::string>& mandatory_ids,
                            const std::vector<std::pair<std::string, double>>& optional_jobs_oldest_first,
                            int capacity) const;
    JsonValue SimulateAdmissionTicks(int mandatory_count, int optional_count, int budget,
                                     int ticks, const std::string& policy) const;

    JsonValue Ledger() const;
    JsonValue Snapshot() const;
    JsonValue HandleCommand(const JsonValue& cmd);

    const std::vector<std::string>& Events() const { return events_; }

private:
    struct OfferRecord {
        JsonValue msg;
        std::string offer_id;
        std::string transaction_id;
        std::string owner_id;
        std::string state = "REQUESTED";
        double reserved_peak_mb = 0.0;
        bool mandatory = false;
        bool reconciled = false;
        std::vector<std::string> acks;
        std::vector<std::string> reconcile_ids;
    };
    struct CostSummary {
        bool ok = true;
        bool known = false;
        double value_mb = 0.0;
        std::string error;
        bool all_measured = false;
    };

    void Event(const std::string& text);
    JsonValue NegotiateVersion(const JsonValue& msg) const;
    bool ProtectedPolicyOk(const JsonValue& msg) const;
    std::string CheckLocality(const JsonValue& msg) const;
    std::string CheckEpoch(const JsonValue& msg, bool check_ack_fields = false) const;
    CostSummary MemorySum(const JsonValue& components, bool allow_unknown) const;
    bool IsMeasuredVector(const JsonValue& components) const;
    JsonValue MakeDecision(const JsonValue& source_offer, const std::string& decision_id,
                           const std::string& outcome, const std::string& lifecycle,
                           const std::string& reason,
                           const std::vector<std::string>& unsatisfied_required) const;
    JsonValue MakeDefaultCostComponent(double value_mb, const std::string& status) const;
    JsonValue MaybeDecision(const OfferRecord& rec, const std::string& outcome,
                            const std::string& lifecycle, const std::string& reason,
                            const std::vector<std::string>& unsatisfied) const;
    std::string NextDecisionId(const std::string& offer_id);

    double committed_steady_mb_ = 5000.0;
    double transitional_reserved_mb_ = 0.0;
    double cap_mb_ = 6144.0;
    bool overcommitted_ = false;
    std::string overcommit_reason_;
    int mandatory_required_ = 20;
    int mandatory_cap_ = 40;
    bool mandatory_admitted_ = true;
    std::vector<std::string> unsatisfied_required_;
    double measured_credits_mb_ = 0.0;
    double peak_committed_observed_mb_ = 5000.0;
    bool has_reference_ = false;
    JsonValue expected_epoch_;
    JsonValue expected_locality_;
    std::map<std::string, OfferRecord> offers_;
    std::set<std::string> seen_offer_ids_;
    std::set<std::string> seen_ack_ids_;
    std::set<std::string> seen_reconcile_ids_;
    std::set<std::string> seen_cancel_ids_;
    std::set<std::string> seen_expiry_ids_;
    std::vector<std::string> events_;
    std::vector<JsonValue> credit_events_;
    uint64_t decision_seq_ = 0;
};

} // namespace sar
