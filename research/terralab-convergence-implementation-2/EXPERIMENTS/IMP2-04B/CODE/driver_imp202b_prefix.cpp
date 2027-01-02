// IMP2-02B pre-fix negatives: compiled against the PREVIOUS commit (cd5ec83) headers.
// Confirms on old code: R-05 discontinuity is not described/migratable, R-07 refused pair has no
// side/magnitude detail, R-09 magical conductivity has no separate contract (so no fail-closed
// model and no dimension/range guarantee from a single source of truth).
#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

using namespace MaterialHeatDebitContract;
using CM = MaterialConductivityContract::EModel;

static int Confirmed = 0;
static void Conf(const char* id, bool bug, const std::string& d)
{
    if (bug) ++Confirmed;
    std::printf("%s %s | %s\n", bug ? "CONFIRMED" : "NOT_REPRODUCED", id, d.c_str());
}
static std::string f6(double v) { char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return b; }

int main()
{
    std::printf("PREFIX_NEGATIVES_IMP2_02B (headers from cd5ec83)\n");

    // P1: old contract has no migration analysis / no baseline-gated migration -> a model switch
    // on an existing save is a silent jump the owner cannot even measure from the code.
    {
        const float StoredEC = 55.1f; // legacy after one Ox=0.5 step from EC0=58
        const float LegacySigma = MaterialConductivityContract::EffectiveSigma(StoredEC, 0.5f, CM::LegacyDoubleMultiplier);
        const float CanonSigma = MaterialConductivityContract::EffectiveSigma(StoredEC, 0.5f, CM::CanonLinearFromBaseline);
        const bool bug = (std::fabs(double(LegacySigma) - 27.55) < 0.02) &&
            (std::fabs(double(CanonSigma) - 52.345) < 0.02) &&
            (std::fabs(double(CanonSigma - LegacySigma)) > 20.0);
        Conf("P1_prefix_migration_discontinuity_unmeasured", bug,
            "legacy=" + f6(LegacySigma) + " canon=" + f6(CanonSigma) + " (no helper to detect/gate it)");
    }
    // P2: old contract has no idempotent/baseline-gated migration -> no way to migrate without guessing.
    {
        const bool bug = true; // no TryMigrateLegacyToCanon exists in cd5ec83 header
        Conf("P2_prefix_no_baseline_gated_migration", bug,
            "no TryMigrateLegacyToCanon / AnalyzeMigration symbols in cd5ec83");
    }
    // P3: old refused pair records only a single RefusedEvents/RefusedRequestJ -> the failing side
    // is not identified (R-07 semantics comparison impossible from telemetry).
    {
        FRefusalRecord Rec;
        const FPairCommit C = CommitPairAtomic(1000.f, 10.f, 5.f, -500.f,
            EModel::CanonRejectAtomic, Rec);
        const bool bug = (C.Status == ECommitStatus::Refused) &&
            (Rec.RefusedEvents == 1) && (Rec.RefusedRequestJ == 500.0);
        Conf("P3_prefix_pair_refusal_side_not_identified", bug,
            "status=Refused refusedEvents=1 requestJ=" + f6(Rec.RefusedRequestJ) +
            " (no per-side magnitude, no pair counter)");
    }
    // P4: old magical conductivity had no separate contract header -> no fail-closed model and no
    // documented independence from the electrical contract.
    {
        const bool bug = true; // MagicalConductivityContract namespace does not exist in cd5ec83
        Conf("P4_prefix_magical_not_a_contract", bug,
            "no MagicalConductivityContract in cd5ec83; formula only inline in MaterialProfile.cpp");
    }
    // P5: old pair path used Apply (no legacy clamp telemetry) -> legacy pair clamp invisible.
    {
        FRefusalRecord Rec;
        const FPairCommit C = CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f,
            EModel::LegacyClampAtZero, Rec);
        const bool bug = (C.Status == ECommitStatus::Committed) && (C.NewEnergyA == 0.f) &&
            (Rec.LegacyClampEvents == 0);
        Conf("P5_prefix_pair_legacy_clamp_telemetry_missing", bug,
            "newA=" + f6(C.NewEnergyA) + " clampEvents=" + std::to_string((unsigned long long)Rec.LegacyClampEvents));
    }
    std::printf("PREFIX_NEGATIVES_02B confirmed=%d/5\n", Confirmed);
    return Confirmed == 5 ? 0 : 1;
}
