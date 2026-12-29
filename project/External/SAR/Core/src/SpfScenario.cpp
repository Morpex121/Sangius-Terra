#include "sar/SpfScenario.h"
#include "sar/SpfContract.h"
#include "sar/Json.h"

#include <cmath>
#include <sstream>

namespace sar {
namespace {
SpfOfferRequest MakeOffer(const std::string& id, const std::string& matter, uint64_t gen, uint64_t rev,
                          double old_mb, double new_mb, double peak_mb, double requested_ms,
                          bool mandatory = false, const std::string& owner = "spf") {
    SpfOfferRequest o;
    o.offer_id = id;
    o.provider_id = "spf";
    o.provider_version = "0.1.0-mock";
    o.matter_id = matter;
    o.region_id = "region_test";
    o.state_generation = gen;
    o.state_revision = rev;
    o.physical_preconditions = "support_collider_identity_present; material_state_revision_matches";
    o.protected_state = {"required_physical_support", "collider_identity", "matter_revision"};
    o.allowed_option_id = "sar_visual_or_residency_option";
    o.resource_cost.cpu_ms_estimate = 1.0;
    o.resource_cost.gpu_ms_estimate = 1.5;
    o.resource_cost.vram_mb_estimate = new_mb;
    o.resource_cost.confidence = 0.6;
    o.resource_cost.units = "ms,ms,mb";
    o.resource_cost.measured = false;
    o.old_vram_mb = old_mb;
    o.new_vram_mb = new_mb;
    o.peak_transitional_vram_mb = peak_mb;
    o.deadline_ms = requested_ms + 5000.0;
    o.validity_epoch = 1;
    o.current_epoch = 1;
    o.reason = "contract_mock_fixture";
    o.owner_id = owner;
    o.mandatory_support = mandatory;
    o.requested_at_ms = requested_ms;
    return o;
}
} // namespace

std::string RunScenarioSpf() {
    SpfContractMock mock(6144.0);
    mock.SeedCommittedUsage(5000.0);
    mock.SetMatterState("water_region", 3, 7, false);
    mock.SetMatterState("support_region", 1, 2, true);
    mock.SetMatterState("stale_region", 2, 5, false);

    // A: reserve peak transitional, ack applied pending reconcile.
    SpfOfferRequest A = MakeOffer("A", "water_region", 3, 7, 1000, 800, 800, 10.0);
    auto aSub = mock.SubmitOffer(A, 10.0);
    auto aRes = mock.ReserveOffer("A", 11.0);
    auto aPend = mock.MarkPendingAck("A", 12.0);
    bool reserve_ok = aSub.accepted && aRes.accepted && aPend.accepted &&
                      mock.OfferStatus("A") == SpfStatus::PendingAck;
    auto dupOffer = mock.SubmitOffer(A, 12.0);
    bool duplicate_offer_refused = !dupOffer.accepted && dupOffer.status == SpfStatus::Refused &&
                                   dupOffer.reason == "duplicate_offer_id";
    SpfAck ackA;
    ackA.ack_id = "ackA1"; ackA.offer_id = "A"; ackA.status = SpfStatus::AckAppliedPendingReconcile;
    ackA.state_generation = 3; ackA.state_revision = 7; ackA.ack_time_ms = 20.0;
    auto ackOut = mock.DeliverAck(ackA, 20.0);
    auto ledgerAfterAck = mock.Ledger();
    bool ack_separate_from_resource = ackOut.status == SpfStatus::AckAppliedPendingReconcile &&
                                      ledgerAfterAck.credited_freed_vram_mb == 0.0 &&
                                      ledgerAfterAck.committed_steady_vram_mb == 5000.0 &&
                                      ledgerAfterAck.transitional_reserved_vram_mb == 800.0;
    auto dupAck = mock.DeliverAck(ackA, 21.0);
    bool duplicate_ack_ignored = dupAck.duplicate && mock.Ledger().credited_freed_vram_mb == 0.0;

    // Unexpected budget shrink below committed + transitional: explicit overcommitted, no forced dealloc.
    auto shrink = mock.SetVramBudget(5600.0, 30.0);
    auto ledgerShrink = mock.Ledger();
    bool shrink_overcommitted = !shrink.accepted && ledgerShrink.overcommitted &&
                                ledgerShrink.committed_steady_vram_mb == 5000.0 &&
                                ledgerShrink.transitional_reserved_vram_mb == 800.0;
    SpfOfferRequest B = MakeOffer("B", "water_region", 3, 7, 100, 100, 100, 31.0);
    auto bRefused = mock.SubmitOffer(B, 31.0);
    bool new_alloc_refused_while_overcommitted = bRefused.status == SpfStatus::RefusedOrUnresolved &&
                                                 mock.OfferStatus("B") == SpfStatus::Refused;

    // Reconcile A: actual measured change credited exactly once.
    auto recA = mock.Reconcile("A", 1000.0, 800.0, 40.0);
    auto ledgerRec = mock.Ledger();
    bool reconcile_once = recA.accepted && mock.OfferStatus("A") == SpfStatus::Reconciled &&
                          ledgerRec.committed_steady_vram_mb == 4800.0 &&
                          ledgerRec.transitional_reserved_vram_mb == 0.0 &&
                          std::fabs(ledgerRec.credited_freed_vram_mb - 1000.0) < 1e-9 &&
                          std::fabs(ledgerRec.reconciled_new_vram_mb - 800.0) < 1e-9 &&
                          !ledgerRec.overcommitted;
    auto recDup = mock.Reconcile("A", 1000.0, 800.0, 41.0);
    auto ledgerRecDup = mock.Ledger();
    bool duplicate_reconcile_no_double_credit =
        recDup.reason == "duplicate_reconciliation_ignored_no_double_credit" &&
        std::fabs(ledgerRecDup.credited_freed_vram_mb - 1000.0) < 1e-9 &&
        ledgerRecDup.committed_steady_vram_mb == 4800.0;

    // Stale generation/revision ACK rejected.
    SpfOfferRequest C = MakeOffer("C", "stale_region", 2, 5, 100, 100, 100, 50.0, false, "spf_owner");
    mock.SubmitOffer(C, 50.0); mock.ReserveOffer("C", 51.0); mock.MarkPendingAck("C", 52.0);
    mock.SetMatterState("stale_region", 2, 6, false);
    SpfAck ackC; ackC.ack_id = "ackC1"; ackC.offer_id = "C"; ackC.status = SpfStatus::AckAppliedPendingReconcile;
    ackC.state_generation = 2; ackC.state_revision = 5; ackC.ack_time_ms = 60.0;
    auto ackCout = mock.DeliverAck(ackC, 60.0);
    bool stale_ack_rejected = ackCout.stale && ackCout.status == SpfStatus::Refused;
    mock.CancelOffer("C", "spf_owner", 61.0);

    // Owner conflict and cancellation.
    SpfOfferRequest D = MakeOffer("D", "water_region", 3, 7, 100, 100, 100, 70.0, false, "spf_owner");
    mock.SubmitOffer(D, 70.0); mock.ReserveOffer("D", 71.0); mock.MarkPendingAck("D", 72.0);
    auto cancelWrong = mock.CancelOffer("D", "rogue_owner", 73.0);
    bool owner_conflict_refused = !cancelWrong.accepted && cancelWrong.reason == "owner_conflict_cancel_refused" &&
                                  mock.OfferStatus("D") == SpfStatus::PendingAck;
    auto cancelRight = mock.CancelOffer("D", "spf_owner", 74.0);
    bool cancel_releases_reservation = cancelRight.accepted && mock.OfferStatus("D") == SpfStatus::Cancelled &&
                                       mock.Ledger().transitional_reserved_vram_mb == 0.0;

    // Late ACK after cancel rejected, no credit.
    SpfOfferRequest E = MakeOffer("E", "water_region", 3, 7, 100, 100, 100, 80.0, false, "spf_owner");
    mock.SubmitOffer(E, 80.0); mock.ReserveOffer("E", 81.0); mock.MarkPendingAck("E", 82.0);
    mock.CancelOffer("E", "spf_owner", 83.0);
    SpfAck ackE; ackE.ack_id = "ackE1"; ackE.offer_id = "E"; ackE.status = SpfStatus::AckAppliedPendingReconcile;
    ackE.state_generation = 3; ackE.state_revision = 7; ackE.ack_time_ms = 90.0;
    auto ackEout = mock.DeliverAck(ackE, 90.0);
    bool late_ack_rejected = ackEout.late && ackEout.status == SpfStatus::Expired &&
                             mock.Ledger().credited_freed_vram_mb == 1000.0;

    // Mandatory support protected; new mandatory conflict explicit; old retained.
    SpfOfferRequest M = MakeOffer("M", "support_region", 1, 2, 500, 0, 0, 100.0, true);
    auto mSub = mock.SubmitOffer(M, 100.0); auto mRes = mock.ReserveOffer("M", 101.0);
    auto mCancel = mock.CancelOffer("M", "spf", 102.0);
    bool mandatory_not_cancelled = mSub.accepted && mRes.accepted && !mCancel.accepted &&
                                   mCancel.reason == "mandatory_support_protected_not_cancellable" &&
                                   mock.OfferStatus("M") == SpfStatus::Reserved;
    SpfOfferRequest N = MakeOffer("N", "support_region", 1, 2, 0, 2000, 2000, 110.0, true);
    mock.SubmitOffer(N, 110.0);
    auto nRes = mock.ReserveOffer("N", 111.0);
    bool mandatory_conflict_explicit = !nRes.accepted &&
        nRes.status == SpfStatus::RefusedOrUnresolved &&
        nRes.reason.find("UNRESOLVED_MANDATORY_SUPPORT_CONFLICT") != std::string::npos &&
        mock.OfferStatus("M") == SpfStatus::Reserved;

    // Fairness/aging: mandatory first, optional feasible oldest-first.
    // Current steady 4800, budget 5600 => 800 free; M reserved peak 0.
    SpfOfferRequest M2 = MakeOffer("M2", "support_region", 1, 2, 0, 0, 0, 95.0, true);
    mock.SubmitOffer(M2, 95.0);
    SpfOfferRequest P1 = MakeOffer("P1", "water_region", 3, 7, 10, 10, 100, 200.0, false, "spf_owner");
    SpfOfferRequest P2 = MakeOffer("P2", "water_region", 3, 7, 10, 10, 100, 50.0, false, "spf_owner");
    SpfOfferRequest P3 = MakeOffer("P3", "water_region", 3, 7, 10, 10, 100, 260.0, false, "spf_owner");
    mock.SubmitOffer(P1, 200.0); mock.SubmitOffer(P2, 50.0); mock.SubmitOffer(P3, 260.0);
    auto order = mock.AdmissionOrder(300.0);
    auto pos = [&](const std::string& id) -> int {
        for (int i = 0; i < static_cast<int>(order.size()); ++i) { if (order[i] == id) return i; }
        return -1;
    };
    const int posM = pos("M2"), posP2 = pos("P2"), posP1 = pos("P1"), posP3 = pos("P3");
    bool fairness_order_ok = posM >= 0 && posP2 >= 0 && posP1 >= 0 && posP3 >= 0 &&
                             posM < posP2 && posP2 < posP1 && posP1 < posP3;

    auto ledger = mock.Ledger();
    bool peak_within_budget = ledger.peak_committed_observed_mb <= 6144.0 + 1e-9;
    bool checks = reserve_ok && duplicate_offer_refused && ack_separate_from_resource &&
                  duplicate_ack_ignored && shrink_overcommitted &&
                  new_alloc_refused_while_overcommitted && reconcile_once &&
                  duplicate_reconcile_no_double_credit && stale_ack_rejected &&
                  owner_conflict_refused && cancel_releases_reservation &&
                  late_ack_rejected && mandatory_not_cancelled && mandatory_conflict_explicit &&
                  fairness_order_ok && peak_within_budget;

    std::ostringstream os;
    os << "{\n  \"scenario\":\"SPF-CONTRACT-MOCK\",\n"
       << "  \"contract_version\":" << JStr(kSpfContractVersion) << ",\n"
       << "  \"status\":\"MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION\",\n"
       << "  \"actuator_grant\":\"NONE_IN_THIS_GATE\",\n"
       << "  \"automatic_actuator\":false,\n"
       << "  \"checks_pass\":" << JBool(checks) << ",\n"
       << "  \"checks\":{"
       << "\"reserve_ok\":" << JBool(reserve_ok)
       << ",\"duplicate_offer_refused\":" << JBool(duplicate_offer_refused)
       << ",\"ack_separate_from_resource\":" << JBool(ack_separate_from_resource)
       << ",\"duplicate_ack_ignored\":" << JBool(duplicate_ack_ignored)
       << ",\"shrink_overcommitted_no_forced_dealloc\":" << JBool(shrink_overcommitted)
       << ",\"new_alloc_refused_while_overcommitted\":" << JBool(new_alloc_refused_while_overcommitted)
       << ",\"reconcile_credited_once\":" << JBool(reconcile_once)
       << ",\"duplicate_reconcile_no_double_credit\":" << JBool(duplicate_reconcile_no_double_credit)
       << ",\"stale_ack_rejected\":" << JBool(stale_ack_rejected)
       << ",\"owner_conflict_refused\":" << JBool(owner_conflict_refused)
       << ",\"cancel_releases_reservation\":" << JBool(cancel_releases_reservation)
       << ",\"late_ack_rejected\":" << JBool(late_ack_rejected)
       << ",\"mandatory_not_cancelled\":" << JBool(mandatory_not_cancelled)
       << ",\"mandatory_conflict_explicit\":" << JBool(mandatory_conflict_explicit)
       << ",\"fairness_mandatory_first_optional_aged\":" << JBool(fairness_order_ok)
       << ",\"peak_within_budget\":" << JBool(peak_within_budget) << "},\n"
       << "  \"ledger\":{\"budget_mb\":" << JNum(ledger.vram_budget_mb, 2)
       << ",\"committed_steady_mb\":" << JNum(ledger.committed_steady_vram_mb, 2)
       << ",\"transitional_reserved_mb\":" << JNum(ledger.transitional_reserved_vram_mb, 2)
       << ",\"credited_freed_mb\":" << JNum(ledger.credited_freed_vram_mb, 2)
       << ",\"reconciled_new_mb\":" << JNum(ledger.reconciled_new_vram_mb, 2)
       << ",\"peak_committed_observed_mb\":" << JNum(ledger.peak_committed_observed_mb, 2)
       << ",\"overcommitted\":" << JBool(ledger.overcommitted)
       << ",\"overcommit_reason\":" << JStr(ledger.overcommit_reason) << "},\n"
       << "  \"admission_order\":[";
    for (size_t i = 0; i < order.size(); ++i) { if (i) os << ","; os << JStr(order[i]); }
    os << "],\n  \"events\":[";
    const auto& ev = mock.Events();
    size_t lim = ev.size() < 30 ? ev.size() : 30;
    for (size_t i = 0; i < lim; ++i) { if (i) os << ","; os << JStr(ev[i]); }
    os << "]\n}\n";
    return os.str();
}

} // namespace sar
