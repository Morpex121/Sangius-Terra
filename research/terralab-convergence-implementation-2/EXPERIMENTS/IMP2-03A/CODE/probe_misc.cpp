#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using CM = MaterialConductivityContract::EModel;
using MM = MagicalConductivityContract::EModel;
static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{ if (ok) ++Pass; else ++Fail; std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str()); }
int main()
{
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    const float Inf = std::numeric_limits<float>::infinity();
    // header claims "NaN propagates" for magical legacy; FMath::Clamp(NaN)->1 so it does not
    const float MagLegacyNaN = MagicalConductivityContract::EffectiveSigma(2.f, NaN, MM::LegacyHalvedAtFullOx);
    const float ElecLegacyNaN = MaterialConductivityContract::EffectiveSigma(2.f, NaN, CM::LegacyDoubleMultiplier);
    Check("magical_legacy_nan_does_not_propagate_clamps_to_1",
        std::isfinite(MagLegacyNaN) && MagLegacyNaN == 1.f && std::isnan(ElecLegacyNaN),
        "magicalLegacy(NaN ox)=" + std::to_string(MagLegacyNaN) + " finite; electricalLegacy(NaN ox)=" +
        std::to_string(ElecLegacyNaN) + " (comment says NaN propagates - inaccurate)");
    // AnalyzeMigration on NaN has no fail-closed
    const auto A = MaterialConductivityContract::AnalyzeMigration(NaN, 0.5f);
    Check("analyze_migration_nan_not_fail_closed",
        std::isnan(A.LegacySigma) || std::isnan(A.DeltaRel),
        "legacySigma=" + std::to_string(A.LegacySigma) + " canonSigma=" + std::to_string(A.CanonSigma) +
        " deltaRel=" + std::to_string(A.DeltaRel));
    // canon magical vs legacy magical discontinuity at NaN ox (D-6 open)
    const float MagCanonNaN = MagicalConductivityContract::EffectiveSigma(2.f, NaN, MM::CanonFailClosed);
    Check("magical_nan_ox_discontinuity_legacy_vs_canon",
        MagLegacyNaN == 1.f && MagCanonNaN == 0.f,
        "legacy=" + std::to_string(MagLegacyNaN) + " canon=" + std::to_string(MagCanonNaN));
    // legacy electrical overflow: finite operands -> +inf, documented as NonFiniteEvents
    using namespace MaterialHeatDebitContract;
    FRefusalRecord Rec;
    const FDebit D = MaterialHeatDebitContract::ApplyRecorded(3.0e38f, 3.0e38f, MaterialHeatDebitContract::EModel::LegacyClampAtZero, Rec);
    Check("legacy_overflow_is_inf_not_clamp",
        !std::isfinite(D.NewEnergyJ) && Rec.LegacyClampEvents == 0 && Rec.LegacyNonFiniteEvents == 1,
        "new=" + std::to_string(D.NewEnergyJ) + " clamp=" + std::to_string((unsigned long long)Rec.LegacyClampEvents) +
        " nonfinite=" + std::to_string((unsigned long long)Rec.LegacyNonFiniteEvents));
    // pair path: legacy both sides counted
    FRefusalRecord R2;
    CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero, R2);
    Check("pair_legacy_counts_both_sides_lost",
        R2.LegacyClampEvents == 2 && std::fabs(R2.LegacyLostJ - 1800.0) < 1e-3,
        "clamp=" + std::to_string((unsigned long long)R2.LegacyClampEvents) + " lostJ=" + std::to_string(R2.LegacyLostJ));
    // refusal counters double count
    FRefusalRecord R3;
    CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, MaterialHeatDebitContract::EModel::CanonRejectAtomic, R3);
    Check("refusal_counters_double_count",
        R3.RefusedEvents == 1 && R3.RefusedPairEvents == 1 && R3.RefusedRequestJ == 1000.0 && R3.RefusedRequestAJ == 1000.0,
        "RefusedEvents=" + std::to_string((unsigned long long)R3.RefusedEvents) +
        " RefusedPairEvents=" + std::to_string((unsigned long long)R3.RefusedPairEvents) +
        " RefusedRequestJ=" + std::to_string(R3.RefusedRequestJ) +
        " RefusedRequestAJ=" + std::to_string(R3.RefusedRequestAJ) + " (same joules in two fields)");
    std::printf("SUMMARY pass=%d fail=%d\n", Pass, Fail);
    return Fail ? 1 : 0;
}
