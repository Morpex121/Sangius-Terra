#include "sar/SpfContractV2.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>

namespace sar {
namespace {

const double kEps = 1e-8;

std::string JStrVal(const JsonValue& v, const std::string& def = "") {
    return v.IsString() ? v.AsString() : def;
}
double JNumVal(const JsonValue& v, double def = 0.0) {
    return v.IsNumber() ? v.AsNumber() : def;
}
bool JBoolVal(const JsonValue& v, bool def = false) {
    return v.IsBool() ? v.AsBool() : def;
}
bool IsNonEmptyArray(const JsonValue& obj, const std::string& key) {
    const JsonValue& v = obj.Get(key);
    return v.IsArray() && !v.AsArray().empty();
}
JsonValue StringArray(const std::vector<std::string>& values) {
    JsonValue arr = JsonValue::Array();
    for (const auto& s : values) { arr.Push(JsonValue(s)); }
    return arr;
}
JsonValue EmptyArray() { return JsonValue::Array(); }
JsonValue Refusal(const std::string& status, const std::string& reason) {
    JsonValue r = JsonValue::Object();
    r.Set("status", status);
    r.Set("reason", reason);
    return r;
}
std::vector<std::string> ReadStringArray(const JsonValue& v) {
    std::vector<std::string> out;
    if (!v.IsArray()) { return out; }
    for (const auto& x : v.AsArray()) {
        if (x.IsString()) { out.push_back(x.AsString()); }
    }
    return out;
}
void SortStrings(std::vector<std::string>& v) { std::sort(v.begin(), v.end()); }

} // namespace

SpfContractV2::SpfContractV2(double initial_committed_mb, double initial_cap_mb,
                             int mandatory_required, int mandatory_cap)
    : committed_steady_mb_(initial_committed_mb),
      cap_mb_(initial_cap_mb),
      mandatory_required_(mandatory_required),
      mandatory_cap_(mandatory_cap),
      peak_committed_observed_mb_(initial_committed_mb) {
    mandatory_admitted_ = mandatory_required_ <= mandatory_cap_;
    if (!mandatory_admitted_) {
        for (int i = 0; i < mandatory_required_; ++i) {
            unsatisfied_required_.push_back("required_" + std::to_string(i));
        }
    }
}

void SpfContractV2::Event(const std::string& text) {
    if (events_.size() < 512) { events_.push_back(text); }
}

void SpfContractV2::SetReference(const JsonValue& reference_offer) {
    expected_epoch_ = reference_offer.Get("validity_epoch");
    expected_locality_ = reference_offer.Get("locality");
    has_reference_ = expected_epoch_.IsObject() && expected_locality_.IsObject();
}

std::string SpfContractV2::NextDecisionId(const std::string& offer_id) {
    ++decision_seq_;
    return "dec_" + offer_id + "_" + std::to_string(decision_seq_);
}

JsonValue SpfContractV2::NegotiateVersion(const JsonValue& msg) const {
    const std::string schema_version = JStrVal(msg.Get("schema_version"));
    const std::string contract_version = JStrVal(msg.Get("contract_version"));
    JsonValue out = JsonValue::Object();
    if (schema_version != kSpfSchemaV2Version || contract_version != kSpfContractV2Version) {
        std::string reason = "UNSUPPORTED_CONTRACT_VERSION";
        if (contract_version == "SPF-SAR-INTERFACE-1.0" || schema_version == "1.0") {
            reason = "UNSUPPORTED_CONTRACT_VERSION_V1_MIGRATE_TO_SPF_SAR_2_0";
        }
        out.Set("accepted", false);
        out.Set("status", "REJECTED_EXPLICIT");
        out.Set("reason", reason);
        out.Set("requested_schema_version", schema_version);
        out.Set("requested_contract_version", contract_version);
        JsonValue supported = JsonValue::Array();
        supported.Push(JsonValue("2.0"));
        out.Set("supported_versions", supported);
        out.Set("silent_downgrade_allowed", false);
        return out;
    }
    if (msg.Has("version_negotiation") && !msg.Get("version_negotiation").IsNull()) {
        const JsonValue& neg = msg.Get("version_negotiation");
        bool ok = true;
        const auto& sup = neg.Get("supported_versions");
        if (!sup.IsArray()) { ok = false; }
        else {
            bool contains = false;
            for (const auto& v : sup.AsArray()) {
                if (v.IsString() && v.AsString() == "2.0") { contains = true; }
            }
            if (!contains) { ok = false; }
        }
        if (JStrVal(neg.Get("minimum_required_version")) != "2.0") { ok = false; }
        if (JStrVal(neg.Get("unsupported_version_behavior")) != "REJECT_EXPLICIT") { ok = false; }
        if (!(neg.Has("silent_downgrade_allowed") && neg.Get("silent_downgrade_allowed").IsBool() &&
              neg.Get("silent_downgrade_allowed").AsBool() == false)) { ok = false; }
        if (!ok) {
            out.Set("accepted", false);
            out.Set("status", "REJECTED_EXPLICIT");
            out.Set("reason", "NEGOTIATION_DECLARATION_MISMATCH");
            out.Set("requested_schema_version", schema_version);
            out.Set("requested_contract_version", contract_version);
            JsonValue supported = JsonValue::Array();
            supported.Push(JsonValue("2.0"));
            out.Set("supported_versions", supported);
            out.Set("silent_downgrade_allowed", false);
            return out;
        }
    }
    out.Set("accepted", true);
    out.Set("status", "NEGOTIATED");
    out.Set("version", schema_version);
    out.Set("contract_version", contract_version);
    out.Set("silent_downgrade_allowed", false);
    return out;
}

bool SpfContractV2::ProtectedPolicyOk(const JsonValue& msg) const {
    const JsonValue& auth = msg.Get("authority");
    if (!auth.IsObject()) { return false; }
    if (JStrVal(auth.Get("authority_grant")) != "NONE_IN_THIS_GATE") { return false; }
    if (!(auth.Get("automatic_actuator").IsBool() && !auth.Get("automatic_actuator").AsBool())) { return false; }
    if (!IsNonEmptyArray(msg, "protected_support")) { return false; }
    if (!IsNonEmptyArray(msg, "protected_state")) { return false; }
    if (!(msg.Get("atomic_transition_required").IsBool() && msg.Get("atomic_transition_required").AsBool())) { return false; }
    if (!(msg.Get("requires_reserve_before_allocate").IsBool() &&
          msg.Get("requires_reserve_before_allocate").AsBool())) { return false; }
    return true;
}

std::string SpfContractV2::CheckLocality(const JsonValue& msg) const {
    if (!has_reference_) { return "REFERENCE_EPOCH_LOCALITY_NOT_SET"; }
    const JsonValue& loc = msg.Get("locality");
    if (!loc.IsObject()) { return "MISSING_LOCALITY"; }
    const JsonValue& exp = expected_locality_;
    if (JStrVal(loc.Get("world_id")) != JStrVal(exp.Get("world_id"))) { return "LOCALITY_MISMATCH_WORLD"; }
    if (JStrVal(loc.Get("region_id")) != JStrVal(exp.Get("region_id"))) { return "LOCALITY_MISMATCH_REGION"; }
    if (JStrVal(loc.Get("coordinate_system")) != JStrVal(exp.Get("coordinate_system"))) {
        return "LOCALITY_MISMATCH_COORDINATE_SYSTEM";
    }
    if (JStrVal(loc.Get("coordinate_system_version")) != JStrVal(exp.Get("coordinate_system_version"))) {
        return "LOCALITY_MISMATCH_COORDINATE_SYSTEM_VERSION";
    }
    std::vector<std::string> a = ReadStringArray(loc.Get("representation_ids"));
    std::vector<std::string> b = ReadStringArray(exp.Get("representation_ids"));
    SortStrings(a);
    SortStrings(b);
    if (a != b) { return "LOCALITY_MISMATCH_REPRESENTATION_IDS"; }
    return "";
}

std::string SpfContractV2::CheckEpoch(const JsonValue& msg, bool check_ack_fields) const {
    if (!has_reference_) { return "REFERENCE_EPOCH_LOCALITY_NOT_SET"; }
    const JsonValue& ep = msg.Get("validity_epoch");
    if (!ep.IsObject()) { return "MISSING_VALIDITY_EPOCH_REVISION"; }
    static const char* kRequired[] = {
        "epoch", "generation", "state_revision", "material_revision", "model_revision",
        "solver_revision", "representation_revision", "capability_revision"
    };
    for (const char* k : kRequired) {
        const JsonValue& v = ep.Get(k);
        if (v.IsNull() || (v.IsString() && v.AsString().empty())) {
            return "MISSING_VALIDITY_EPOCH_REVISION";
        }
    }
    for (const char* k : kRequired) {
        const JsonValue& got = ep.Get(k);
        const JsonValue& want = expected_epoch_.Get(k);
        bool same = false;
        if (got.IsString() && want.IsString()) { same = got.AsString() == want.AsString(); }
        else if (got.IsNumber() && want.IsNumber()) { same = std::fabs(got.AsNumber() - want.AsNumber()) < kEps; }
        if (!same) {
            std::string key = k;
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return "STALE_VALIDITY_EPOCH_OR_REVISION_" + key;
        }
    }
    if (check_ack_fields) {
        const JsonValue& ag = msg.Get("acknowledged_generation");
        const JsonValue& ar = msg.Get("acknowledged_state_revision");
        if (ag.IsNumber() && std::fabs(ag.AsNumber() - ep.Get("generation").AsNumber()) > kEps) {
            return "STALE_ACK_GENERATION";
        }
        if (ar.IsNumber() && std::fabs(ar.AsNumber() - ep.Get("state_revision").AsNumber()) > kEps) {
            return "STALE_ACK_STATE_REVISION";
        }
    }
    return "";
}

SpfContractV2::CostSummary SpfContractV2::MemorySum(const JsonValue& components, bool allow_unknown) const {
    CostSummary out;
    if (!components.IsArray()) {
        out.ok = true;
        out.known = true;
        out.value_mb = 0.0;
        return out;
    }
    double total = 0.0;
    bool any_known = true;
    for (const auto& c : components.AsArray()) {
        if (!c.IsObject()) { continue; }
        if (JStrVal(c.Get("kind")) != "MEMORY") {
            out.ok = false;
            out.error = "non-MEMORY component in memory ledger vector";
            return out;
        }
        const std::string unit = JStrVal(c.Get("unit"));
        if (unit != "MB") {
            out.ok = false;
            out.error = "unsupported memory unit '" + unit + "': no implicit conversion";
            return out;
        }
        const std::string status = JStrVal(c.Get("status"));
        const JsonValue& value = c.Get("value");
        if (status == "UNKNOWN" || status == "NOT_MEASURED" || status == "NOT_APPLICABLE") {
            if (!value.IsNull()) {
                out.ok = false;
                out.error = "unknown cost must have value null, not number";
                return out;
            }
            if (!allow_unknown) {
                out.known = false;
                any_known = false;
            }
            continue;
        }
        if (!value.IsNumber()) {
            out.known = false;
            any_known = false;
            continue;
        }
        total += value.AsNumber();
    }
    out.known = any_known;
    out.value_mb = total;
    return out;
}

bool SpfContractV2::IsMeasuredVector(const JsonValue& components) const {
    if (!components.IsArray() || components.AsArray().empty()) { return false; }
    for (const auto& c : components.AsArray()) {
        if (!c.IsObject()) { return false; }
        const std::string st = JStrVal(c.Get("status"));
        if (st != "MEASURED_STANDALONE" && st != "MEASURED_UE") { return false; }
        if (!c.Get("value").IsNumber()) { return false; }
    }
    return true;
}

JsonValue SpfContractV2::MakeDefaultCostComponent(double value_mb, const std::string& status) const {
    JsonValue c = JsonValue::Object();
    c.Set("kind", "MEMORY");
    c.Set("unit", "MB");
    c.Set("status", status);
    if (status == "SYNTHETIC_ESTIMATE") {
        c.Set("value", value_mb);
        c.Set("confidence", 0.5);
        c.Set("sample_age_s", nullptr);
        c.Set("environment", "STANDALONE");
        c.Set("measurement_source", "synthetic_model");
    } else {
        c.Set("value", nullptr);
        c.Set("confidence", nullptr);
        c.Set("sample_age_s", nullptr);
        c.Set("environment", "NOT_APPLICABLE");
        c.Set("measurement_source", nullptr);
    }
    return c;
}

JsonValue SpfContractV2::MakeDecision(const JsonValue& source_offer, const std::string& decision_id,
                                      const std::string& outcome, const std::string& lifecycle,
                                      const std::string& reason,
                                      const std::vector<std::string>& unsatisfied_required) const {
    JsonValue d = JsonValue::Object();
    d.Set("schema_version", kSpfSchemaV2Version);
    d.Set("contract_version", kSpfContractV2Version);
    d.Set("message_type", "DECISION");
    d.Set("message_id", "msg_decision_" + std::to_string(decision_seq_));
    d.Set("created_at_ms", source_offer.Get("created_at_ms").IsNumber() ? source_offer.Get("created_at_ms").AsNumber() : 0.0);
    JsonValue owner = JsonValue::Object();
    owner.Set("owner_id", "sar_budget_authority");
    owner.Set("owner_role", "SAR");
    d.Set("owner", owner);
    JsonValue authority = JsonValue::Object();
    authority.Set("physical_authority", "SPF");
    authority.Set("budget_authority", "SAR");
    authority.Set("authority_grant", "NONE_IN_THIS_GATE");
    authority.Set("automatic_actuator", false);
    d.Set("authority", authority);
    d.Set("validity_epoch", source_offer.Get("validity_epoch"));
    d.Set("locality", source_offer.Get("locality"));
    d.Set("version_negotiation", source_offer.Get("version_negotiation"));
    d.Set("decision_id", decision_id);
    d.Set("offer_id", source_offer.Get("offer_id"));
    d.Set("transaction_id", source_offer.Get("transaction_id"));
    d.Set("decision_outcome", outcome);
    d.Set("lifecycle_state", lifecycle);
    d.Set("reason", reason.empty() ? std::string("no_reason") : reason);
    d.Set("physical_caps_modified", false);
    d.Set("protected_support_released", false);
    d.Set("automatic_actuator", false);
    d.Set("unsatisfied_required", StringArray(unsatisfied_required));
    JsonValue peak = source_offer.Get("resource_vector").Get("temporary_peak");
    if (!peak.IsArray() || peak.AsArray().empty()) {
        JsonValue arr = JsonValue::Array();
        arr.Push(MakeDefaultCostComponent(0.0, "SYNTHETIC_ESTIMATE"));
        peak = arr;
    }
    d.Set("reserved_peak", peak);
    return d;
}

JsonValue SpfContractV2::SubmitOffer(const JsonValue& offer) {
    JsonValue neg = NegotiateVersion(offer);
    if (!JBoolVal(neg.Get("accepted"))) {
        JsonValue r = Refusal("REJECTED_EXPLICIT", JStrVal(neg.Get("reason")));
        r.Set("side_effects", false);
        r.Set("downgraded", false);
        r.Set("requested_schema_version", JStrVal(neg.Get("requested_schema_version")));
        r.Set("requested_contract_version", JStrVal(neg.Get("requested_contract_version")));
        r.Set("supported_versions", neg.Get("supported_versions"));
        r.Set("silent_downgrade_allowed", false);
        if (JStrVal(offer.Get("message_type")) == "OFFER") {
            const std::string did = NextDecisionId(JStrVal(offer.Get("offer_id"), "unknown"));
            r.Set("sar_decision", MakeDecision(offer, did, "REFUSED", "REFUSED", JStrVal(neg.Get("reason")), {}));
        }
        return r;
    }
    if (JStrVal(offer.Get("message_type")) != "OFFER") {
        return Refusal("REFUSED", "NOT_OFFER_MESSAGE");
    }
    const std::string oid = JStrVal(offer.Get("offer_id"));
    if (oid.empty() || seen_offer_ids_.count(oid)) {
        JsonValue r = Refusal("REFUSED", "DUPLICATE_OFFER_ID");
        r.Set("side_effects", false);
        return r;
    }
    if (overcommitted_) {
        JsonValue r = Refusal("REFUSED_OR_UNRESOLVED", "OVERCOMMITTED_NO_NEW_ALLOCATIONS");
        r.Set("side_effects", false);
        return r;
    }
    if (!ProtectedPolicyOk(offer)) {
        JsonValue r = Refusal("REFUSED", "PROTECTED_SUPPORT_OR_AUTHORITY_DECLARATION_INVALID");
        r.Set("side_effects", false);
        return r;
    }
    const std::string loc_err = CheckLocality(offer);
    if (!loc_err.empty()) {
        JsonValue r = Refusal("REFUSED", loc_err);
        r.Set("side_effects", false);
        return r;
    }
    const std::string epoch_err = CheckEpoch(offer, false);
    if (!epoch_err.empty()) {
        JsonValue r = Refusal("REFUSED", epoch_err);
        r.Set("side_effects", false);
        return r;
    }
    const std::string scope = JStrVal(offer.Get("scope"));
    if (scope == "OPTIONAL_PRELOAD" || scope == "OPTIONAL_VISUAL" || scope == "OPTIONAL_QUALITY") {
        if (!mandatory_admitted_) {
            JsonValue r = Refusal("REFUSED", "OPTIONAL_REQUIRES_MANDATORY_SUPPORT_ADMITTED");
            r.Set("side_effects", false);
            return r;
        }
    }
    const JsonValue& temp = offer.Get("resource_vector").Get("temporary_peak");
    CostSummary peak = MemorySum(temp, false);
    if (!peak.ok) {
        JsonValue r = Refusal("REFUSED", "INVALID_COST_VALUE: " + peak.error);
        r.Set("side_effects", false);
        return r;
    }
    if (!peak.known) {
        JsonValue r = Refusal("REFUSED", "UNKNOWN_TRANSITIONAL_PEAK_CANNOT_RESERVE");
        r.Set("side_effects", false);
        return r;
    }
    seen_offer_ids_.insert(oid);
    OfferRecord rec;
    rec.msg = offer;
    rec.offer_id = oid;
    rec.transaction_id = JStrVal(offer.Get("transaction_id"));
    rec.owner_id = JStrVal(offer.Get("owner").Get("owner_id"));
    rec.state = "REQUESTED";
    rec.reserved_peak_mb = 0.0;
    rec.mandatory = JBoolVal(offer.Get("mandatory_support")) || scope == "MANDATORY_SUPPORT";
    offers_[oid] = rec;
    Event("OFFER_REQUESTED " + oid);
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "OFFER_REGISTERED");
    r.Set("offer_id", oid);
    r.Set("lifecycle_state", "REQUESTED");
    r.Set("side_effects", true);
    r.Set("sar_decision", MakeDecision(offer, NextDecisionId(oid), "ACCEPTED", "REQUESTED",
                                       "OFFER_REGISTERED", {}));
    return r;
}

JsonValue SpfContractV2::ReserveOffer(const std::string& offer_id) {
    auto it = offers_.find(offer_id);
    if (it == offers_.end()) {
        return Refusal("REFUSED", "UNKNOWN_OFFER");
    }
    OfferRecord& rec = it->second;
    if (rec.state != "REQUESTED") {
        JsonValue r = Refusal("REFUSED", "NOT_REQUESTED_STATE");
        r.Set("offer_id", offer_id);
        return r;
    }
    if (overcommitted_) {
        rec.state = "UNRESOLVED";
        JsonValue r = Refusal("UNRESOLVED", "OVERCOMMITTED_NO_NEW_ALLOCATIONS");
        r.Set("offer_id", offer_id);
        r.Set("lifecycle_state", "UNRESOLVED");
        return r;
    }
    CostSummary peak = MemorySum(rec.msg.Get("resource_vector").Get("temporary_peak"), false);
    if (!peak.ok) {
        JsonValue r = Refusal("REFUSED", "INVALID_COST_VALUE: " + peak.error);
        r.Set("offer_id", offer_id);
        return r;
    }
    if (!peak.known) {
        JsonValue r = Refusal("REFUSED", "UNKNOWN_TRANSITIONAL_PEAK_CANNOT_RESERVE");
        r.Set("offer_id", offer_id);
        return r;
    }
    const double available = cap_mb_ - committed_steady_mb_ - transitional_reserved_mb_;
    if (peak.value_mb > available + kEps) {
        if (rec.mandatory) {
            rec.state = "UNRESOLVED";
            Event("MANDATORY_CONFLICT " + offer_id);
            JsonValue r = Refusal("UNRESOLVED", "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED");
            r.Set("offer_id", offer_id);
            r.Set("old_support_retained", true);
            r.Set("peak_within_budget",
                  (committed_steady_mb_ + transitional_reserved_mb_ + peak.value_mb) <= cap_mb_ + kEps);
            r.Set("lifecycle_state", "UNRESOLVED");
            r.Set("sar_decision", MakeDecision(rec.msg, NextDecisionId(offer_id), "UNRESOLVED",
                                                "UNRESOLVED",
                                                "UNRESOLVED_MANDATORY_SUPPORT_CONFLICT_OLD_SUPPORT_RETAINED",
                                                ReadStringArray(rec.msg.Get("protected_support"))));
            return r;
        }
        rec.state = "REFUSED";
        JsonValue r = Refusal("REFUSED", "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK");
        r.Set("offer_id", offer_id);
        r.Set("peak_within_budget", false);
        r.Set("lifecycle_state", "REFUSED");
        r.Set("sar_decision", MakeDecision(rec.msg, NextDecisionId(offer_id), "REFUSED", "REFUSED",
                                            "INSUFFICIENT_BUDGET_FOR_TRANSITIONAL_PEAK", {}));
        return r;
    }
    transitional_reserved_mb_ += peak.value_mb;
    rec.reserved_peak_mb = peak.value_mb;
    rec.state = "RESERVED";
    peak_committed_observed_mb_ = std::max(peak_committed_observed_mb_,
                                            committed_steady_mb_ + transitional_reserved_mb_);
    Event("OFFER_RESERVED " + offer_id);
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "RESERVED_PEAK_TRANSITIONAL");
    r.Set("offer_id", offer_id);
    r.Set("lifecycle_state", "RESERVED");
    r.Set("reserved_peak_mb", peak.value_mb);
    r.Set("peak_within_budget", peak_committed_observed_mb_ <= cap_mb_ + kEps);
    r.Set("peak_committed_observed_mb", peak_committed_observed_mb_);
    r.Set("sar_decision", MakeDecision(rec.msg, NextDecisionId(offer_id), "ACCEPTED", "RESERVED",
                                        "RESERVED_PEAK_TRANSITIONAL", {}));
    return r;
}

JsonValue SpfContractV2::MarkPending(const std::string& offer_id) {
    auto it = offers_.find(offer_id);
    if (it == offers_.end() || it->second.state != "RESERVED") {
        return Refusal("REFUSED", "NOT_RESERVED");
    }
    it->second.state = "PENDING";
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "PENDING_ACK");
    r.Set("offer_id", offer_id);
    r.Set("lifecycle_state", "PENDING");
    r.Set("sar_decision", MakeDecision(it->second.msg, NextDecisionId(offer_id), "PENDING", "PENDING",
                                       "PENDING_ACK", {}));
    return r;
}

JsonValue SpfContractV2::SubmitAck(const JsonValue& ack) {
    JsonValue neg = NegotiateVersion(ack);
    if (!JBoolVal(neg.Get("accepted"))) {
        JsonValue r = Refusal("REJECTED_EXPLICIT", JStrVal(neg.Get("reason")));
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    const std::string ack_id = JStrVal(ack.Get("ack_id"));
    if (ack_id.empty()) { return Refusal("REFUSED", "MISSING_ACK_ID"); }
    if (seen_ack_ids_.count(ack_id)) {
        JsonValue r = Refusal("IGNORED_DUPLICATE", "DUPLICATE_ACK_ID");
        r.Set("duplicate", true);
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    const std::string oid = JStrVal(ack.Get("offer_id"));
    auto it = offers_.find(oid);
    if (it == offers_.end()) { return Refusal("REFUSED", "UNKNOWN_OFFER"); }
    OfferRecord& rec = it->second;
    if (rec.state == "CANCELLED" || rec.state == "EXPIRED" || rec.state == "FAILED" ||
        rec.state == "REFUSED" || rec.state == "UNRESOLVED") {
        JsonValue r = Refusal("REJECTED_LATE_ACK", "LATE_ACK_AFTER_TERMINAL_STATE");
        r.Set("late_ack", true);
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    const std::string loc_err = CheckLocality(ack);
    if (!loc_err.empty()) { return Refusal("REFUSED", loc_err); }
    const std::string epoch_err = CheckEpoch(ack, true);
    if (!epoch_err.empty()) {
        JsonValue r = Refusal("REJECTED_STALE", epoch_err);
        r.Set("stale_ack", true);
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    if (rec.state != "PENDING" && rec.state != "RESERVED") {
        return Refusal("REFUSED", "ACK_NOT_EXPECTED_IN_STATE");
    }
    if (!(ack.Get("credits_resource").IsBool() && !ack.Get("credits_resource").AsBool())) {
        JsonValue r = Refusal("REFUSED", "ACK_MUST_NOT_CREDIT_RESOURCE");
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    seen_ack_ids_.insert(ack_id);
    const std::string status = JStrVal(ack.Get("ack_status"));
    if (status == "APPLIED_ACK_AWAITING_RECONCILE") {
        rec.state = "APPLIED_ACK_AWAITING_RECONCILE";
        rec.acks.push_back(ack_id);
        Event("ACK_APPLIED_PENDING_RECONCILE " + oid);
        JsonValue r = JsonValue::Object();
        r.Set("status", "ACCEPTED");
        r.Set("reason", "ACK_ACCEPTED_PENDING_RECONCILIATION");
        r.Set("lifecycle_state", rec.state);
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    if (status == "FAILED" || status == "REFUSED") {
        transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
        rec.reserved_peak_mb = 0.0;
        rec.state = (status == "FAILED") ? "FAILED" : "REFUSED";
        JsonValue r = JsonValue::Object();
        r.Set("status", "ACCEPTED");
        r.Set("reason", "FAILURE_ACK_RESERVATION_RELEASED_NO_CREDIT");
        r.Set("lifecycle_state", rec.state);
        r.Set("reservation_released", true);
        r.Set("credits_resource", false);
        r.Set("credit_applied", false);
        return r;
    }
    return Refusal("REFUSED", "UNSUPPORTED_ACK_STATUS");
}

JsonValue SpfContractV2::Reconcile(const JsonValue& msg) {
    JsonValue neg = NegotiateVersion(msg);
    if (!JBoolVal(neg.Get("accepted"))) {
        JsonValue r = Refusal("REJECTED_EXPLICIT", JStrVal(neg.Get("reason")));
        r.Set("credit_applied", false);
        return r;
    }
    const std::string rid = JStrVal(msg.Get("reconcile_id"));
    if (rid.empty()) { return Refusal("REFUSED", "MISSING_RECONCILE_ID"); }
    if (seen_reconcile_ids_.count(rid)) {
        JsonValue r = Refusal("IGNORED_DUPLICATE", "DUPLICATE_RECONCILE_ID_NO_DOUBLE_CREDIT");
        r.Set("duplicate", true);
        r.Set("credit_applied", false);
        r.Set("measured_credits_mb", measured_credits_mb_);
        return r;
    }
    const std::string oid = JStrVal(msg.Get("offer_id"));
    auto it = offers_.find(oid);
    if (it == offers_.end()) { return Refusal("REFUSED", "UNKNOWN_OFFER"); }
    OfferRecord& rec = it->second;
    if (rec.reconciled || rec.state == "APPLIED_RECONCILED") {
        JsonValue r = Refusal("IGNORED_DUPLICATE", "OFFER_ALREADY_RECONCILED_NO_DOUBLE_CREDIT");
        r.Set("credit_applied", false);
        r.Set("measured_credits_mb", measured_credits_mb_);
        return r;
    }
    if (rec.state != "APPLIED_ACK_AWAITING_RECONCILE") {
        JsonValue r = Refusal("REFUSED", "RECONCILE_REQUIRES_ACK_APPLIED");
        r.Set("credit_applied", false);
        return r;
    }
    const std::string loc_err = CheckLocality(msg);
    if (!loc_err.empty()) { return Refusal("REFUSED", loc_err); }
    const std::string epoch_err = CheckEpoch(msg, false);
    if (!epoch_err.empty()) { return Refusal("REFUSED", epoch_err); }
    const std::string provider = JStrVal(msg.Get("authoritative_provider"));
    if (provider != "SPF" && provider != "UE_CHAOS") {
        return Refusal("REFUSED", "RECONCILE_REQUIRES_AUTHORITATIVE_PROVIDER");
    }
    if (!(msg.Get("double_credit_allowed").IsBool() && !msg.Get("double_credit_allowed").AsBool())) {
        return Refusal("REFUSED", "DOUBLE_CREDIT_FORBIDDEN");
    }
    const JsonValue& release_v = msg.Get("measured_release");
    const JsonValue& new_v = msg.Get("measured_new");
    const JsonValue& savings_v = msg.Get("measured_savings");
    if (!(IsMeasuredVector(release_v) && IsMeasuredVector(new_v))) {
        JsonValue r = Refusal("REFUSED", "UNMEASURED_RELEASE_OR_NEW_CANNOT_CREDIT");
        r.Set("credit_applied", false);
        return r;
    }
    if (savings_v.IsArray() && !savings_v.AsArray().empty() && !IsMeasuredVector(savings_v)) {
        JsonValue r = Refusal("REFUSED", "UNMEASURED_SAVINGS_CANNOT_CREDIT");
        r.Set("credit_applied", false);
        return r;
    }
    CostSummary theoretical = MemorySum(msg.Get("theoretical_cost"), false);
    CostSummary release = MemorySum(release_v, false);
    CostSummary newv = MemorySum(new_v, false);
    CostSummary savings = MemorySum(savings_v, false);
    if (!theoretical.ok || !release.ok || !newv.ok || !savings.ok) {
        const std::string err = !theoretical.ok ? theoretical.error :
                                (!release.ok ? release.error : (!newv.ok ? newv.error : savings.error));
        JsonValue r = Refusal("REFUSED", "INVALID_COST_VALUE: " + err);
        r.Set("credit_applied", false);
        return r;
    }
    const double theoretical_mb = theoretical.known ? theoretical.value_mb : 0.0;
    const double release_mb = release.known ? release.value_mb : 0.0;
    const double new_mb = newv.known ? newv.value_mb : 0.0;
    const double savings_mb = savings.known ? savings.value_mb : 0.0;
    transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - rec.reserved_peak_mb);
    rec.reserved_peak_mb = 0.0;
    committed_steady_mb_ = std::max(0.0, committed_steady_mb_ - release_mb + new_mb);
    seen_reconcile_ids_.insert(rid);
    rec.reconciled = true;
    rec.reconcile_ids.push_back(rid);
    rec.state = "APPLIED_RECONCILED";
    measured_credits_mb_ += savings_mb;
    JsonValue credit_event = JsonValue::Object();
    credit_event.Set("reconcile_id", rid);
    credit_event.Set("offer_id", oid);
    credit_event.Set("measured_savings_mb", savings_mb);
    credit_event.Set("theoretical_cost_not_credited_mb", theoretical_mb);
    credit_events_.push_back(credit_event);
    if (committed_steady_mb_ + transitional_reserved_mb_ <= cap_mb_ + kEps) {
        overcommitted_ = false;
        overcommit_reason_.clear();
    }
    Event("RECONCILED " + oid);
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "RECONCILED_MEASURED_CREDIT_ONCE");
    r.Set("lifecycle_state", "APPLIED_RECONCILED");
    r.Set("credit_applied", true);
    r.Set("measured_savings_credited_mb", savings_mb);
    r.Set("theoretical_cost_credited_mb", 0.0);
    r.Set("theoretical_cost_not_credited_mb", theoretical_mb);
    r.Set("measured_credits_mb", measured_credits_mb_);
    r.Set("committed_steady_mb", committed_steady_mb_);
    return r;
}

JsonValue SpfContractV2::CancelOffer(const JsonValue& msg) {
    const std::string cid = JStrVal(msg.Get("cancel_id"));
    if (!cid.empty() && seen_cancel_ids_.count(cid)) {
        return Refusal("IGNORED_DUPLICATE", "DUPLICATE_CANCEL_ID");
    }
    const std::string oid = JStrVal(msg.Get("offer_id"));
    auto it = offers_.find(oid);
    if (it == offers_.end()) { return Refusal("REFUSED", "UNKNOWN_OFFER"); }
    OfferRecord& rec = it->second;
    if (rec.mandatory) {
        JsonValue r = Refusal("REFUSED", "MANDATORY_SUPPORT_NOT_CANCELLABLE");
        r.Set("cancelled", false);
        r.Set("protected_support_released", false);
        return r;
    }
    if (JStrVal(msg.Get("requested_by_owner_id")) != rec.owner_id) {
        JsonValue r = Refusal("REFUSED", "OWNER_CONFLICT_CANCEL_REFUSED");
        r.Set("cancelled", false);
        return r;
    }
    if (rec.state == "CANCELLED" || rec.state == "EXPIRED" || rec.state == "REFUSED" ||
        rec.state == "FAILED" || rec.state == "UNRESOLVED") {
        return Refusal("REFUSED", "ALREADY_TERMINAL");
    }
    if (!cid.empty()) { seen_cancel_ids_.insert(cid); }
    const double released = rec.reserved_peak_mb;
    transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - released);
    rec.reserved_peak_mb = 0.0;
    rec.state = "CANCELLED";
    Event("OFFER_CANCELLED " + oid);
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "CANCELLED_RELEASED_RESERVATION");
    r.Set("cancelled", true);
    r.Set("reservation_released_mb", released);
    r.Set("lifecycle_state", "CANCELLED");
    return r;
}

JsonValue SpfContractV2::ExpireOffer(const JsonValue& msg) {
    const std::string eid = JStrVal(msg.Get("expiry_id"));
    if (!eid.empty() && seen_expiry_ids_.count(eid)) {
        return Refusal("IGNORED_DUPLICATE", "DUPLICATE_EXPIRY_ID");
    }
    const std::string oid = JStrVal(msg.Get("offer_id"));
    auto it = offers_.find(oid);
    if (it == offers_.end()) { return Refusal("REFUSED", "UNKNOWN_OFFER"); }
    OfferRecord& rec = it->second;
    if (rec.mandatory) { return Refusal("REFUSED", "MANDATORY_SUPPORT_NOT_EXPIRABLE"); }
    if (!eid.empty()) { seen_expiry_ids_.insert(eid); }
    const double released = rec.reserved_peak_mb;
    transitional_reserved_mb_ = std::max(0.0, transitional_reserved_mb_ - released);
    rec.reserved_peak_mb = 0.0;
    rec.state = "EXPIRED";
    Event("OFFER_EXPIRED " + oid);
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "EXPIRED_RELEASED_RESERVATION");
    r.Set("lifecycle_state", "EXPIRED");
    r.Set("reservation_released_mb", released);
    return r;
}

JsonValue SpfContractV2::ApplyCapacityShrink(const JsonValue& msg) {
    JsonValue neg = NegotiateVersion(msg);
    if (!JBoolVal(neg.Get("accepted"))) {
        return Refusal("REJECTED_EXPLICIT", JStrVal(neg.Get("reason")));
    }
    CostSummary new_cap = MemorySum(msg.Get("new_cap"), false);
    CostSummary current_committed = MemorySum(msg.Get("current_committed"), false);
    if (!new_cap.ok || !current_committed.ok) {
        return Refusal("REFUSED_OR_UNRESOLVED",
                       "INVALID_COST_VALUE: " + (!new_cap.ok ? new_cap.error : current_committed.error));
    }
    if (!new_cap.known || !current_committed.known) {
        return Refusal("REFUSED_OR_UNRESOLVED", "UNKNOWN_CAPACITY_OR_COMMITTED");
    }
    if (!(msg.Get("forced_deallocation_allowed").IsBool() &&
          !msg.Get("forced_deallocation_allowed").AsBool())) {
        return Refusal("REFUSED", "FORCED_DEALLOCATION_FORBIDDEN");
    }
    if (!(msg.Get("new_allocations_allowed_when_overcommitted").IsBool() &&
          !msg.Get("new_allocations_allowed_when_overcommitted").AsBool())) {
        return Refusal("REFUSED", "NEW_ALLOCATIONS_MUST_BE_DISALLOWED_WHEN_OVERCOMMITTED");
    }
    cap_mb_ = new_cap.value_mb;
    if (transitional_reserved_mb_ <= 0.0) {
        committed_steady_mb_ = std::max(committed_steady_mb_, current_committed.value_mb);
    }
    const double total_committed = std::max(committed_steady_mb_ + transitional_reserved_mb_,
                                             current_committed.value_mb);
    if (total_committed > cap_mb_ + kEps) {
        overcommitted_ = true;
        overcommit_reason_ = "UNRESOLVED_EXPLICIT_NO_FORCED_DEALLOCATION_SAFE_RELEASES_ONLY";
        Event("BUDGET_SHRINK_OVERCOMMITTED");
        JsonValue r = JsonValue::Object();
        r.Set("status", "UNRESOLVED");
        r.Set("reason", overcommit_reason_);
        r.Set("overcommitted", true);
        r.Set("forced_deallocation_performed", false);
        r.Set("new_allocations_allowed", false);
        r.Set("committed_preserved_mb", total_committed);
        r.Set("cap_mb", cap_mb_);
        return r;
    }
    overcommitted_ = false;
    overcommit_reason_.clear();
    JsonValue r = JsonValue::Object();
    r.Set("status", "ACCEPTED");
    r.Set("reason", "CAPACITY_SHRINK_ACCEPTED");
    r.Set("overcommitted", false);
    r.Set("new_allocations_allowed", true);
    return r;
}

JsonValue SpfContractV2::AttemptProtectedSupportRelease(const std::string& offer_id) {
    (void)offer_id;
    JsonValue r = JsonValue::Object();
    r.Set("status", "DENIED");
    r.Set("reason", "PROTECTED_SUPPORT_RELEASE_DENIED");
    r.Set("protected_support_released", false);
    r.Set("mandatory_rotated", false);
    return r;
}

JsonValue SpfContractV2::AdmissionPlan(const std::vector<std::string>& mandatory_ids,
                                       const std::vector<std::pair<std::string, double>>& optional_jobs,
                                       int capacity) const {
    JsonValue r = JsonValue::Object();
    if (static_cast<int>(mandatory_ids.size()) > capacity) {
        r.Set("admission_status", "REFUSED");
        r.Set("reason", "MANDATORY_REQUIRED_OVER_HARD_CAP");
        r.Set("granted_required", EmptyArray());
        r.Set("unsatisfied_required", StringArray(mandatory_ids));
        r.Set("unsatisfied_required_count", static_cast<int>(mandatory_ids.size()));
        r.Set("granted_optional", EmptyArray());
        r.Set("mandatory_rotated", false);
        r.Set("no_silent_release", true);
        r.Set("no_transient_budget_overshoot", true);
        return r;
    }
    std::vector<std::pair<std::string, double>> ordered = optional_jobs;
    std::sort(ordered.begin(), ordered.end(),
              [](const std::pair<std::string, double>& a, const std::pair<std::string, double>& b) {
                  if (a.second != b.second) { return a.second > b.second; }
                  return a.first < b.first;
              });
    const int remaining = capacity - static_cast<int>(mandatory_ids.size());
    JsonValue granted_optional = JsonValue::Array();
    for (int i = 0; i < remaining && i < static_cast<int>(ordered.size()); ++i) {
        granted_optional.Push(JsonValue(ordered[static_cast<size_t>(i)].first));
    }
    r.Set("admission_status", "ADMITTED");
    r.Set("reason", "MANDATORY_ADMITTED_FIRST");
    r.Set("granted_required", StringArray(mandatory_ids));
    r.Set("unsatisfied_required", EmptyArray());
    r.Set("unsatisfied_required_count", 0);
    r.Set("granted_optional", granted_optional);
    r.Set("mandatory_rotated", false);
    r.Set("no_silent_release", true);
    r.Set("no_transient_budget_overshoot", true);
    return r;
}

JsonValue SpfContractV2::SimulateAdmissionTicks(int mandatory_count, int optional_count, int budget,
                                                int ticks, const std::string& policy) const {
    JsonValue r = JsonValue::Object();
    if (mandatory_count > budget) {
        r.Set("admission_status", "REFUSED");
        r.Set("reason", "MANDATORY_REQUIRED_OVER_HARD_CAP");
        JsonValue nums = JsonValue::Array();
        for (int i = 0; i < mandatory_count; ++i) { nums.Push(JsonValue(i)); }
        r.Set("unsatisfied_required", nums);
        r.Set("unsatisfied_required_count", mandatory_count);
        r.Set("ever_granted_optional_cells", 0);
        r.Set("mandatory_stable_all_ticks", true);
        r.Set("no_transient_budget_overshoot", true);
        r.Set("unsatisfied_explicit", true);
        return r;
    }
    std::vector<int> optional_ids;
    std::map<int, int> waiting;
    std::map<int, int> max_streak;
    std::map<int, int> cur_streak;
    std::set<int> ever_required;
    std::set<int> ever_optional;
    std::vector<int> optional_order;
    for (int i = 0; i < optional_count; ++i) {
        const int id = mandatory_count + i;
        optional_ids.push_back(id);
        waiting[id] = 0;
        max_streak[id] = 0;
        cur_streak[id] = 0;
    }
    for (int t = 0; t < ticks; ++t) {
        for (int i = 0; i < mandatory_count; ++i) { ever_required.insert(i); }
        const int remaining = budget - mandatory_count;
        std::vector<int> cand = optional_ids;
        if (policy == "aging") {
            std::sort(cand.begin(), cand.end(), [&](int a, int b) {
                if (waiting[a] != waiting[b]) { return waiting[a] > waiting[b]; }
                return a < b;
            });
        }
        std::set<int> pick;
        for (int i = 0; i < remaining && i < static_cast<int>(cand.size()); ++i) {
            pick.insert(cand[static_cast<size_t>(i)]);
        }
        for (int id : optional_ids) {
            if (pick.count(id)) {
                if (!ever_optional.count(id)) {
                    ever_optional.insert(id);
                    optional_order.push_back(id);
                }
                cur_streak[id] = 0;
            } else {
                cur_streak[id] += 1;
                max_streak[id] = std::max(max_streak[id], cur_streak[id]);
            }
        }
        for (int id : optional_ids) {
            waiting[id] = pick.count(id) ? 0 : waiting[id] + 1;
        }
    }
    int max_consecutive = 0;
    for (const auto& kv : max_streak) { max_consecutive = std::max(max_consecutive, kv.second); }
    JsonValue req = JsonValue::Array();
    for (int id : ever_required) { req.Push(JsonValue(id)); }
    JsonValue order = JsonValue::Array();
    for (int id : optional_order) { order.Push(JsonValue(id)); }
    r.Set("admission_status", "ADMITTED");
    r.Set("reason", "MANDATORY_ADMITTED_FIRST");
    r.Set("mandatory_stable_all_ticks", true);
    r.Set("mandatory_first", true);
    r.Set("ever_granted_required", req);
    r.Set("ever_granted_optional_cells", static_cast<int>(ever_optional.size()));
    r.Set("optional_grant_order", order);
    r.Set("optional_max_consecutive_ungranted_ticks", max_consecutive);
    r.Set("no_transient_budget_overshoot", true);
    return r;
}

JsonValue SpfContractV2::Ledger() const {
    JsonValue l = JsonValue::Object();
    l.Set("budget_mb", cap_mb_);
    l.Set("cap_mb", cap_mb_);
    l.Set("committed_steady_mb", committed_steady_mb_);
    l.Set("transitional_reserved_mb", transitional_reserved_mb_);
    l.Set("peak_committed_observed_mb", peak_committed_observed_mb_);
    l.Set("overcommitted", overcommitted_);
    l.Set("overcommit_reason", overcommit_reason_);
    l.Set("measured_credits_mb", measured_credits_mb_);
    l.Set("mandatory_required", mandatory_required_);
    l.Set("mandatory_cap", mandatory_cap_);
    l.Set("mandatory_admitted", mandatory_admitted_);
    l.Set("unsatisfied_required", StringArray(unsatisfied_required_));
    l.Set("credit_event_count", static_cast<int>(credit_events_.size()));
    return l;
}

JsonValue SpfContractV2::Snapshot() const {
    JsonValue s = JsonValue::Object();
    s.Set("contract_version", kSpfContractV2Version);
    s.Set("schema_version", kSpfSchemaV2Version);
    s.Set("ledger", Ledger());
    JsonValue offers = JsonValue::Object();
    JsonValue owners = JsonValue::Object();
    JsonValue reserved_peaks = JsonValue::Object();
    for (const auto& kv : offers_) {
        offers.Set(kv.first, kv.second.state);
        owners.Set(kv.first, kv.second.owner_id);
        reserved_peaks.Set(kv.first, kv.second.reserved_peak_mb);
    }
    s.Set("offers", offers);
    s.Set("offer_owners", owners);
    s.Set("offer_reserved_peak_mb", reserved_peaks);
    s.Set("events", StringArray(events_));
    return s;
}

JsonValue SpfContractV2::HandleCommand(const JsonValue& cmd) {
    JsonValue out = JsonValue::Object();
    const std::string op = JStrVal(cmd.Get("op"));
    if (op == "init") {
        if (cmd.Has("initial_committed_mb")) {
            committed_steady_mb_ = JNumVal(cmd.Get("initial_committed_mb"), committed_steady_mb_);
            peak_committed_observed_mb_ = committed_steady_mb_;
        }
        if (cmd.Has("initial_cap_mb")) { cap_mb_ = JNumVal(cmd.Get("initial_cap_mb"), cap_mb_); }
        if (cmd.Has("mandatory_required")) {
            mandatory_required_ = cmd.Get("mandatory_required").AsInt(mandatory_required_);
        }
        if (cmd.Has("mandatory_cap")) { mandatory_cap_ = cmd.Get("mandatory_cap").AsInt(mandatory_cap_); }
        mandatory_admitted_ = mandatory_required_ <= mandatory_cap_;
        unsatisfied_required_.clear();
        if (!mandatory_admitted_) {
            for (int i = 0; i < mandatory_required_; ++i) {
                unsatisfied_required_.push_back("required_" + std::to_string(i));
            }
        }
        if (cmd.Has("reference_offer")) { SetReference(cmd.Get("reference_offer")); }
        out.Set("ok", true);
        out.Set("result", Snapshot());
        return out;
    }
    if (op == "submit_offer") { out.Set("ok", true); out.Set("result", SubmitOffer(cmd.Get("message"))); return out; }
    if (op == "reserve_offer") { out.Set("ok", true); out.Set("result", ReserveOffer(JStrVal(cmd.Get("offer_id")))); return out; }
    if (op == "mark_pending") { out.Set("ok", true); out.Set("result", MarkPending(JStrVal(cmd.Get("offer_id")))); return out; }
    if (op == "submit_ack") { out.Set("ok", true); out.Set("result", SubmitAck(cmd.Get("message"))); return out; }
    if (op == "reconcile") { out.Set("ok", true); out.Set("result", Reconcile(cmd.Get("message"))); return out; }
    if (op == "cancel_offer") { out.Set("ok", true); out.Set("result", CancelOffer(cmd.Get("message"))); return out; }
    if (op == "expire_offer") { out.Set("ok", true); out.Set("result", ExpireOffer(cmd.Get("message"))); return out; }
    if (op == "apply_capacity_shrink") { out.Set("ok", true); out.Set("result", ApplyCapacityShrink(cmd.Get("message"))); return out; }
    if (op == "attempt_protected_support_release") {
        out.Set("ok", true);
        out.Set("result", AttemptProtectedSupportRelease(JStrVal(cmd.Get("offer_id"))));
        return out;
    }
    if (op == "admission_plan") {
        std::vector<std::string> mandatory = ReadStringArray(cmd.Get("mandatory_ids"));
        std::vector<std::pair<std::string, double>> optional;
        const JsonValue& jobs = cmd.Get("optional_jobs");
        if (jobs.IsArray()) {
            for (const auto& j : jobs.AsArray()) {
                const std::string id = JStrVal(j.Get("id"));
                const double wait = JNumVal(j.Get("wait_ticks"), JNumVal(j.Get("age_ticks"), 0.0));
                optional.push_back({id, wait});
            }
        }
        const int capacity = cmd.Get("capacity").AsInt(mandatory_cap_);
        out.Set("ok", true);
        out.Set("result", AdmissionPlan(mandatory, optional, capacity));
        return out;
    }
    if (op == "simulate_admission_ticks") {
        const int mc = cmd.Get("mandatory_count").AsInt(mandatory_required_);
        const int oc = cmd.Get("optional_count").AsInt(80);
        const int budget = cmd.Get("budget").AsInt(mandatory_cap_);
        const int ticks = cmd.Get("ticks").AsInt(50);
        const std::string policy = JStrVal(cmd.Get("policy"), "aging");
        out.Set("ok", true);
        out.Set("result", SimulateAdmissionTicks(mc, oc, budget, ticks, policy));
        return out;
    }
    if (op == "state" || op == "snapshot") {
        out.Set("ok", true);
        out.Set("result", Snapshot());
        return out;
    }
    out.Set("ok", false);
    out.Set("error", "unknown_op: " + op);
    return out;
}

} // namespace sar
