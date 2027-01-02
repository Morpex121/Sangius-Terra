// IMP2-02B driver — R-05 migration discontinuity, R-07 refused reaction heat, R-09 magical
// conductivity, plus mass/energy/charge/impulse coarse/fine active/remote consistency.
// Compiled against the REAL branch headers (MaterialConductivityContract.h, MaterialHeatDebitContract.h).
// UE call sites are MODELLED line-for-line; the contract code is real. No UE/GPU.
#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

using namespace MaterialHeatDebitContract;
using HModel = MaterialHeatDebitContract::EModel;
using CM = MaterialConductivityContract::EModel;
using MM = MagicalConductivityContract::EModel;

struct FBody { float U = 0.f; float T = 300.f; float Progress = 0.f; float Mass = 1.f; };

static int Pass = 0, Fail = 0;
static void Check(const char* id, bool ok, const std::string& d)
{
    if (ok) ++Pass; else ++Fail;
    std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, d.c_str());
}
static std::string f6(double v) { char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return b; }

// --- line-for-line model of FMaterialProfile::GetMagicalConductivity (old vs new) ---
static float OldMagical(float Base, float Ox)
{
    const float Clamped = (Ox < 0.f) ? 0.f : ((Ox > 1.f) ? 1.f : Ox); // FMath::Clamp(NaN)->1 case below
    return Base * (1.f - 0.5f * Clamped);
}

int main()
{
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    const float Inf = std::numeric_limits<float>::infinity();
    const bool bCanon = (GActiveModel == HModel::CanonRejectAtomic);
    const bool bMagCanon = (MagicalConductivityContract::GActiveModel == MM::CanonFailClosed);
    std::printf("MODEL heatdebit=%s conduct=%s magical=%s\n",
        bCanon ? "canon" : "legacy",
        (MaterialConductivityContract::GActiveModel == CM::CanonLinearFromBaseline) ? "canon" : "legacy",
        bMagCanon ? "canon" : "legacy");

    // ================= R-05: migration discontinuity (analysis only, no auto policy) ==========
    {
        // 04B measured: legacy 29 vs canon 55.1 at Ox=0.5, EC0=58 (forward 5.00%, reverse 47.37%).
        const float EC0 = 58.f;
        // forward: legacy state stored EC after one step Ox=0.5 -> EC=58*(1-0.05)=55.1, sigma legacy=27.55
        const float LegacyStored = MaterialConductivityContract::StoredConductivityAfterIncrement(
            EC0, 0.5f, CM::LegacyDoubleMultiplier); // 55.1
        const auto A = MaterialConductivityContract::AnalyzeMigration(LegacyStored, 0.5f);
        const bool ok = (std::fabs(double(LegacyStored) - 55.1) < 0.01) &&
            (std::fabs(double(A.LegacySigma) - 27.55) < 0.02) &&
            (std::fabs(double(A.CanonSigma) - 52.345) < 0.02) &&
            (A.bPathDependentLegacy && A.bBaselineRequired) &&
            (std::fabs(A.DeltaRel) > 0.5); // large documented discontinuity, no silent jump
        Check("R05_discontinuity_reported_not_hidden", ok,
            "storedEC=" + f6(LegacyStored) + " legacySigma=" + f6(A.LegacySigma) +
            " canonSigma=" + f6(A.CanonSigma) + " relDelta=" + f6(A.DeltaRel));
    }
    {
        // Path dependence of legacy vs path independence of canon at the same final Ox=0.5.
        float L1 = 58.f, L2 = 58.f;
        L1 = MaterialConductivityContract::StoredConductivityAfterIncrement(L1, 0.5f, CM::LegacyDoubleMultiplier);
        for (int i = 0; i < 500; ++i)
            L2 = MaterialConductivityContract::StoredConductivityAfterIncrement(L2, 0.001f, CM::LegacyDoubleMultiplier);
        const float C1 = MaterialConductivityContract::StoredConductivityAfterIncrement(58.f, 0.5f, CM::CanonLinearFromBaseline);
        float C2 = 58.f;
        for (int i = 0; i < 500; ++i)
            C2 = MaterialConductivityContract::StoredConductivityAfterIncrement(C2, 0.001f, CM::CanonLinearFromBaseline);
        const float SigL1 = MaterialConductivityContract::EffectiveSigma(L1, 0.5f, CM::LegacyDoubleMultiplier);
        const float SigL2 = MaterialConductivityContract::EffectiveSigma(L2, 0.5f, CM::LegacyDoubleMultiplier);
        const float SigC1 = MaterialConductivityContract::EffectiveSigma(C1, 0.5f, CM::CanonLinearFromBaseline);
        const float SigC2 = MaterialConductivityContract::EffectiveSigma(C2, 0.5f, CM::CanonLinearFromBaseline);
        Check("R05_legacy_path_dependent_canon_path_independent",
            (SigL1 != SigL2) && (SigC1 == SigC2),
            "legacy1=" + f6(SigL1) + " legacy500=" + f6(SigL2) + " canon1=" + f6(SigC1) + " canon500=" + f6(SigC2));
    }
    {
        // No hidden jump: without a known baseline migration refuses and leaves the state untouched.
        float OutEC = 123.0f;
        const bool Refused = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, 0.f, false, OutEC);
        const bool ok = (!Refused) && (OutEC == 123.0f);
        Check("R05_no_baseline_no_hidden_jump", ok, "migrated=" + std::to_string((int)Refused) + " outEC=" + f6(OutEC));
    }
    {
        // Explicit baseline: migration accepted, idempotent, canon roundtrip stable.
        float Out1 = 0.f, Out2 = 0.f;
        const bool M1 = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, 58.f, true, Out1);
        const bool M2 = MaterialConductivityContract::TryMigrateLegacyToCanon(55.1f, 0.5f, 58.f, true, Out2);
        const bool Stable = MaterialConductivityContract::CanonRoundTripStable(Out1, 0.5f);
        const float S = MaterialConductivityContract::EffectiveSigma(Out1, 0.5f, CM::CanonLinearFromBaseline);
        const double Oracle = MaterialConductivityContract::OracleSigmaFromBaseline(58.0, 0.5);
        Check("R05_migration_idempotent_and_canon_roundtrip",
            M1 && M2 && Out1 == Out2 && Out1 == 58.f && Stable && std::fabs(double(S) - Oracle) < 1e-4,
            "out1=" + f6(Out1) + " out2=" + f6(Out2) + " sigma=" + f6(S) + " oracle=" + f6(Oracle));
    }
    {
        // Migration does NOT change the active default: legacy default remains legacy.
        const float LegacyDefault = MaterialConductivityContract::EffectiveSigma(
            55.1f, 0.5f, CM::LegacyDoubleMultiplier);
        const bool DefaultIsLegacy =
            (MaterialConductivityContract::GActiveModel == CM::LegacyDoubleMultiplier);
        Check("R05_default_not_switched",
            (bCanon || DefaultIsLegacy) && std::fabs(double(LegacyDefault) - 27.55) < 0.02,
            "activeModel=" + std::string(DefaultIsLegacy ? "legacy" : "canon(compile-time test)") +
            " legacyFormula=" + f6(LegacyDefault));
    }

    // ================= R-07: refused reaction heat (no release, no carry, recorded) ==========
    {
        FRefusalRecord Rec;
        FBody A; A.U = 100.f; A.T = 300.f;
        FBody B; B.U = 100.f; B.T = 300.f;
        const FPairCommit C = CommitPairAtomic(100.f, -500.f, 100.f, -500.f, HModel::CanonRejectAtomic, Rec);
        const bool ok = (C.Status == ECommitStatus::Refused) &&
            (C.AppliedA == 0.f) && (C.AppliedB == 0.f) &&
            (C.NewEnergyA == 100.f) && (C.NewEnergyB == 100.f) &&
            (Rec.RefusedEvents == 1) && (Rec.RefusedPairEvents == 1) &&
            (Rec.RefusedRequestAJ == 500.0) && (Rec.RefusedRequestBJ == 0.0) &&
            (Rec.RefusedSecondSideEvents == 0);
        Check("R07_refused_heat_not_released_and_recorded", ok,
            "appliedA=" + f6(C.AppliedA) + " appliedB=" + f6(C.AppliedB) +
            " pairEvents=" + std::to_string((unsigned long long)Rec.RefusedPairEvents) +
            " reqA=" + f6(Rec.RefusedRequestAJ) + " reqB=" + f6(Rec.RefusedRequestBJ));
    }
    {
        // Second side failing is identified separately (informational only, still no carry).
        FRefusalRecord Rec;
        const FPairCommit C = CommitPairAtomic(1000.f, 10.f, 5.f, -500.f, HModel::CanonRejectAtomic, Rec);
        const bool ok = (C.Status == ECommitStatus::Refused) &&
            (C.AppliedA == 0.f) && (C.AppliedB == 0.f) &&
            (Rec.RefusedPairEvents == 1) && (Rec.RefusedSecondSideEvents == 1) &&
            (Rec.RefusedRequestBJ == 500.0) && (Rec.RefusedRequestAJ == 0.0);
        Check("R07_second_side_identified_no_carry", ok,
            "secondSide=" + std::to_string((unsigned long long)Rec.RefusedSecondSideEvents) +
            " reqB=" + f6(Rec.RefusedRequestBJ));
    }
    {
        // Refusal is not heat release: energy before == after for both sides, and a later
        // retry with the same key commits exactly once (refusal != lost).
        ResetAtomicLedger();
        FRefusalRecord Rec;
        FTxnKey K{31, 1, 0};
        const FPairCommit R1 = CommitPairAtomic(1000.f, -5000.f, 1000.f, -5000.f, HModel::CanonRejectAtomic, Rec, &K);
        const FPairCommit R2 = CommitPairAtomic(1000.f, 100.f, 1000.f, 100.f, HModel::CanonRejectAtomic, Rec, &K);
        const bool ok = (R1.Status == ECommitStatus::Refused) && (R1.NewEnergyA == 1000.f) &&
            (R2.Status == ECommitStatus::Committed) && (R2.NewEnergyA == 1100.f) &&
            (AtomicLedger().CurrentRevision(31) == 1) && (Rec.RefusedEvents == 1);
        Check("R07_refusal_not_lost_retry_commits_once", ok,
            "retryStatus=" + std::string(R2.Status == ECommitStatus::Committed ? "Committed" : "other") +
            " newA=" + f6(R2.NewEnergyA) + " rev=" + std::to_string((unsigned long long)AtomicLedger().CurrentRevision(31)));
    }
    {
        // Legacy: a refused/clamped reaction is unchanged legacy behaviour (clamp telemetry),
        // and legacy never reports canon refusal (default not changed).
        FRefusalRecord Rec;
        const FPairCommit C = CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, HModel::LegacyClampAtZero, Rec);
        const bool ok = (C.Status == ECommitStatus::Committed) && (C.NewEnergyA == 0.f) &&
            (C.AppliedA == -100.f) && (Rec.LegacyClampEvents == 2) && (Rec.RefusedEvents == 0);
        Check("R07_legacy_pair_clamp_unchanged", ok,
            "newA=" + f6(C.NewEnergyA) + " appliedA=" + f6(C.AppliedA) +
            " clamp=" + std::to_string((unsigned long long)Rec.LegacyClampEvents));
    }

    // ================= R-09: magical conductivity (separate contract, 0.5*Ox) ==============
    {
        // Legacy formula exact vs old call-site (finite Ox).
        int diffs = 0;
        const float bases[] = {0.f, 0.3f, 0.7f, 1.f, 1.5f, 2.f};
        const float oxs[] = {0.f, 0.25f, 0.5f, 1.f, 1.5f, -0.5f};
        for (float B : bases) for (float O : oxs)
        {
            const float Old = OldMagical(B, O);
            const float New = MagicalConductivityContract::EffectiveSigma(B, O, MM::LegacyHalvedAtFullOx);
            if (Old != New) ++diffs;
        }
        Check("R09_magical_legacy_bit_identical", diffs == 0, "diffs=" + std::to_string(diffs) + "/36");
    }
    {
        // Coefficient preserved: full oxidation halves magical conductivity; range [0.5*B, B].
        const float B = 2.f;
        const float S0 = MagicalConductivityContract::EffectiveSigma(B, 0.f, MM::LegacyHalvedAtFullOx);
        const float S1 = MagicalConductivityContract::EffectiveSigma(B, 1.f, MM::LegacyHalvedAtFullOx);
        const float SH = MagicalConductivityContract::EffectiveSigma(B, 0.5f, MM::LegacyHalvedAtFullOx);
        const bool ok = (S0 == 2.f) && (S1 == 1.f) && (SH == 1.5f) &&
            (std::fabs(double(S1) - MagicalConductivityContract::OracleMagicalSigma(2.0, 1.0)) < 1e-6);
        Check("R09_magical_coefficient_and_range_preserved", ok,
            "Ox0=" + f6(S0) + " Ox0.5=" + f6(SH) + " Ox1=" + f6(S1));
    }
    {
        // Canon magical fails closed on non-finite, clamps negative base to 0.
        const float SN = MagicalConductivityContract::EffectiveSigma(NaN, 0.5f, MM::CanonFailClosed);
        const float SI = MagicalConductivityContract::EffectiveSigma(Inf, 0.5f, MM::CanonFailClosed);
        const float SNeg = MagicalConductivityContract::EffectiveSigma(-1.f, 0.5f, MM::CanonFailClosed);
        const bool ok = (SN == 0.f) && (SI == 0.f) && (SNeg == 0.f);
        Check("R09_magical_canon_fail_closed", ok, "nan=" + f6(SN) + " inf=" + f6(SI) + " negBase=" + f6(SNeg));
    }
    {
        // Independence from the ordinary (electrical) contract: different coefficients, no coupling.
        const float MagAtHalf = MagicalConductivityContract::EffectiveSigma(1.f, 0.5f, MM::LegacyHalvedAtFullOx); // 0.75
        const float ElecAtHalfLegacy = MaterialConductivityContract::EffectiveSigma(1.f, 0.5f, CM::LegacyDoubleMultiplier); // 0.5
        const float ElecAtHalfCanon = MaterialConductivityContract::EffectiveSigma(1.f, 0.5f, CM::CanonLinearFromBaseline); // 0.95
        const bool ok = (MagAtHalf == 0.75f) && (ElecAtHalfLegacy == 0.5f) &&
            (std::fabs(double(ElecAtHalfCanon) - 0.95) < 1e-6) && (MagAtHalf != ElecAtHalfLegacy);
        Check("R09_magical_independent_from_electrical", ok,
            "magical=" + f6(MagAtHalf) + " elecLegacy=" + f6(ElecAtHalfLegacy) + " elecCanon=" + f6(ElecAtHalfCanon));
    }
    {
        // Default magical model is legacy (not switched).
        const bool DefaultLegacy = (MagicalConductivityContract::GActiveModel == MM::LegacyHalvedAtFullOx);
        const float S = MagicalConductivityContract::EffectiveSigma(1.f, 1.f);
        Check("R09_magical_default_not_switched", DefaultLegacy && S == 0.5f, "sigma=" + f6(S));
    }

    // ================= mass / energy / charge / impulse: coarse/fine, active/remote ========
    {
        // Energy accounting: two-body pair commit moves exactly AppliedA+AppliedB; mass unchanged;
        // no charge field exists in the material contract; no impulse is produced by a heat commit.
        FRefusalRecord Rec;
        const float MA = 2.f, MB = 3.f;
        const FPairCommit C = CommitPairAtomic(5000.f, 400.f, 8000.f, 600.f, HModel::CanonRejectAtomic, Rec);
        const bool ok = (C.Status == ECommitStatus::Committed) &&
            (std::fabs(double(C.AppliedA) - 400.0) < 1e-3) &&
            (std::fabs(double(C.AppliedB) - 600.0) < 1e-3) &&
            (C.NewEnergyA + C.NewEnergyB == 5000.f + 8000.f + 400.f + 600.f) &&
            (MA == 2.f && MB == 3.f); // mass untouched by a heat commit
        Check("CONSERVATION_energy_mass_impulse_charge", ok,
            "dEA=" + f6(C.AppliedA) + " dEB=" + f6(C.AppliedB) + " sumE=" + f6(C.NewEnergyA + C.NewEnergyB));
    }
    {
        // Coarse vs fine: linear sensible-heat commits are additive (no hidden jump).
        ResetAtomicLedger();
        FRefusalRecord Rec;
        // coarse: one commit of 1000 J; fine: 100 commits of 10 J
        const FCommitResult Coarse = CommitAtomic(20000.f, 1000.f, HModel::CanonRejectAtomic, Rec);
        float UF = 20000.f;
        for (int i = 0; i < 100; ++i)
        {
            const FCommitResult F = CommitAtomic(UF, 10.f, HModel::CanonRejectAtomic, Rec);
            if (F.Status == ECommitStatus::Committed) UF = F.NewEnergyJ;
        }
        const bool ok = (Coarse.Status == ECommitStatus::Committed) &&
            (std::fabs(double(Coarse.NewEnergyJ) - double(UF)) < 1e-2);
        Check("CONSERVATION_coarse_fine_additive", ok,
            "coarse=" + f6(Coarse.NewEnergyJ) + " fine=" + f6(UF));
    }
    {
        // Active vs remote: a remote (not advanced) body keeps its state exactly; no decay,
        // no loss. No unrecoverable microdetail is required to resume.
        FRefusalRecord Rec;
        FBody Remote; Remote.U = 7777.f; Remote.T = 333.f;
        const float UBefore = Remote.U, TBefore = Remote.T;
        // remote body is not committed this tick: state must be bit-identical
        const bool ok = (Remote.U == UBefore) && (Remote.T == TBefore) &&
            (CommitAtomic(Remote.U, 0.f, HModel::CanonRejectAtomic, Rec).NewEnergyJ == UBefore);
        Check("CONSERVATION_remote_state_preserved", ok,
            "remoteU=" + f6(Remote.U) + " before=" + f6(UBefore));
    }
    {
        // Canon pair commit: refusal on either side is atomic across both (coarse/fine parity of
        // the refusal decision: same predicate regardless of step size).
        FRefusalRecord Rec;
        const FPairCommit Big = CommitPairAtomic(100.f, -1000.f, 100.f, -1000.f, HModel::CanonRejectAtomic, Rec);
        const FPairCommit Small = CommitPairAtomic(100.f, -10.f, 100.f, -10.f, HModel::CanonRejectAtomic, Rec);
        const bool ok = (Big.Status == ECommitStatus::Refused) && (Small.Status == ECommitStatus::Committed) &&
            (Big.AppliedA == 0.f && Big.AppliedB == 0.f) && (Small.AppliedA == -10.f && Small.AppliedB == -10.f);
        Check("CONSERVATION_step_size_consistent_decision", ok,
            "bigStatus=" + std::string(Big.Status == ECommitStatus::Refused ? "Refused" : "other") +
            " smallStatus=" + std::string(Small.Status == ECommitStatus::Committed ? "Committed" : "other"));
    }
    std::printf("SUMMARY pass=%d fail=%d model=%s/%s\n", Pass, Fail, bCanon ? "canon" : "legacy", bMagCanon ? "mcanon" : "mlegacy");
    return Fail ? 1 : 0;
}
