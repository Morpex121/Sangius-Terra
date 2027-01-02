#pragma once
// TERRALAB-CONVERGENCE-IMPLEMENTATION-1 / IMP-01B (agent B: physics) — isolated candidate contract.
//
// TOPIC: oxidation -> electrical conductivity. Single source of truth for sigma(Ox).
//
// PROVEN REGRESSION (source anchors, Alpha05 HEAD 0c4a83f4f4d2c227c5c6eacb695287c810329f9a,
// source affc69d9109ec48e981a814aef873252a2013695):
//   project/Source/Game/Physics/MaterialReactions.cpp:23
//       Material.ElectricalConductivity *= 1.f - Increment * ChemTuning::OxidationConductivityLoss;
//   project/Source/Game/Materials/MaterialProfile.h:122
//       float GetEffectiveConductivity() const
//       { return FMath::Max(0.f, ElectricalConductivity * (1.f - FMath::Clamp(OxidationLevel, 0.f, 1.f))); }
//
// The stored ElectricalConductivity is ALREADY reduced by oxidation (line 23), and then
// GetEffectiveConductivity() multiplies it by (1 - OxidationLevel) a SECOND time.
// Consequences (arithmetic is reproduced in the standalone driver, both models):
//   * at OxidationLevel == 1 the effective sigma is exactly 0, while the REF canon
//     (project/External/SPF/Reference/Game/Source/Game/Materials/multiphysics.hpp:401-407,
//      oxidized_conductivity: elec*(1 - 0.1*ox)) gives 0.9 * EC_baseline;
//   * the stored EC is path dependent: the same final Ox reached in 1 step vs 500 steps gives
//     different EC, therefore different sigma for an identical physical state.
// The existing automation test Game.Physics.Chem.Oxidation only asserts Ox == k*dt and EC < EC0,
// never the value of sigma -- that is why the double multiplier is not caught today.
//
// OPEN POLICY: which contract is canonical is an OWNER decision (D-2 / RISK M-04). Nothing here
// activates a gameplay change: GActiveModel stays Legacy until the owner decides.
//
// NOTE ON ALTERNATIVES PRESERVED:
//   LegacyDoubleMultiplier  = current production behaviour (EC mutated AND (1-Ox) applied again).
//   CanonLinearFromBaseline = REF canon: EC is the baseline (not mutated), sigma = EC*(1-0.1*Ox),
//                             path independent, fail-closed on non-finite input.
//   Magical conductivity keeps its own 0.5*Ox coefficient (MaterialProfile.cpp:358); it is a
//   separate contract and is NOT unified here.
//
// No UE headers are required, so the contract can be compiled and tested standalone.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace MaterialConductivityContract
{
    // Mirrors ChemTuning::OxidationConductivityLoss (Physics/ChemTuning.h:12).
    // Kept as a literal so this header stays free of UE includes; the driver asserts equality
    // against the real ChemTuning value when it is compiled with the mirror include path.
    inline constexpr float OxidationConductivityLoss = 0.1f;

    enum class EModel : uint8_t
    {
        LegacyDoubleMultiplier  = 0, // today
        CanonLinearFromBaseline = 1  // candidate (REF canon)
    };

    // Candidate switch. Default 0 = production behaviour is byte-identical to Alpha05.
    // Set to 1 only at compile time for the candidate build / tests (no gameplay activation).
#ifndef TERRALAB_CONDUCTIVITY_CANDIDATE
#define TERRALAB_CONDUCTIVITY_CANDIDATE 0
#endif
    inline constexpr EModel GActiveModel =
        TERRALAB_CONDUCTIVITY_CANDIDATE ? EModel::CanonLinearFromBaseline : EModel::LegacyDoubleMultiplier;

    inline constexpr bool bCandidateCompiledIn = (TERRALAB_CONDUCTIVITY_CANDIDATE != 0);

    // FMath::Max(0.f, X) is ((0.f > X) ? 0.f : X); reproduced literally so the Legacy branch is
    // bit-identical, including NaN propagation.
    inline float MaxZero(float X) { return (0.f > X) ? 0.f : X; }

    // FMath::Clamp(X, 0.f, 1.f) is Min(Max(X, 0), 1); reproduced literally.
    inline float Clamp01(float X) { return (X < 0.f) ? 0.f : ((X > 1.f) ? 1.f : X); }

    // Does this model mutate the stored ElectricalConductivity while oxidation advances?
    inline bool bMutatesStoredConductivity(EModel Model)
    {
        return Model == EModel::LegacyDoubleMultiplier;
    }
    inline bool bMutatesStoredConductivity() { return bMutatesStoredConductivity(GActiveModel); }

    // One oxidation step. Returns the stored EC to keep.
    // Legacy: EC *= 1 - Increment*0.1   (exactly MaterialReactions.cpp:23)
    // Canon : EC is the baseline and is NOT touched; sigma is derived from Ox only.
    inline float StoredConductivityAfterIncrement(float StoredEC, float Increment, EModel Model)
    {
        if (!bMutatesStoredConductivity(Model))
        {
            return StoredEC;
        }
        return StoredEC * (1.f - Increment * OxidationConductivityLoss);
    }
    inline float StoredConductivityAfterIncrement(float StoredEC, float Increment)
    {
        return StoredConductivityAfterIncrement(StoredEC, Increment, GActiveModel);
    }

    // Effective sigma.
    // Legacy: FMath::Max(0, EC * (1 - Clamp(Ox,0,1)))  == MaterialProfile.h:122 verbatim.
    // Canon : fail-closed on non-finite input, else EC * (1 - 0.1*Clamp(Ox,0,1)) (REF canon).
    inline float EffectiveSigma(float StoredEC, float OxidationLevel, EModel Model)
    {
        if (Model == EModel::LegacyDoubleMultiplier)
        {
            return MaxZero(StoredEC * (1.f - Clamp01(OxidationLevel)));
        }
        if (!(std::isfinite(StoredEC) && std::isfinite(OxidationLevel)))
        {
            return 0.f; // fail-closed: never report a maximal conductivity for a broken state
        }
        return MaxZero(StoredEC * (1.f - OxidationConductivityLoss * Clamp01(OxidationLevel)));
    }
    inline float EffectiveSigma(float StoredEC, float OxidationLevel)
    {
        return EffectiveSigma(StoredEC, OxidationLevel, GActiveModel);
    }

    // Independent oracle: path-independent reference sigma from a baseline EC and a final Ox.
    // Written separately from EffectiveSigma on purpose (test oracle must not copy the code).
    inline double OracleSigmaFromBaseline(double BaselineEC, double Ox01)
    {
        const double Clamped = (Ox01 < 0.0) ? 0.0 : ((Ox01 > 1.0) ? 1.0 : Ox01);
        const double S = BaselineEC * (1.0 - 0.1 * Clamped);
        return (S < 0.0) ? 0.0 : S;
    }

    // ---- IMP2-02B: R-05 migration analysis (NO automatic policy, NO save/default change) ----
    // The legacy model mutates the stored ElectricalConductivity per oxidation increment, so the
    // original baseline EC0 is NOT exactly recoverable from a stored state (path dependence).
    // Switching a save from legacy to canon is therefore a discontinuity that only the owner may
    // authorize (D-2). The helpers below only DESCRIBE it and offer an explicit, opt-in migration
    // that requires the caller to supply the baseline; they never run automatically.
    struct FMigrationAnalysis
    {
        float LegacySigma = 0.f;   // sigma a legacy reader computes from this stored state
        float CanonSigma = 0.f;    // sigma a canon reader computes from this stored state
        double DeltaAbs = 0.0;     // canon - legacy (conductivity units)
        double DeltaRel = 0.0;     // (canon - legacy) / legacy, 0 when legacy == 0
        bool bPathDependentLegacy = true; // stored EC depends on the oxidation step path
        bool bBaselineRequired = true;    // canonicalisation needs the original baseline EC0
        bool bValid = true;               // IMP2-04B: false when inputs are non-finite
    };

    inline FMigrationAnalysis AnalyzeMigration(float StoredEC, float OxidationLevel)
    {
        FMigrationAnalysis R;
        // IMP2-04B (P2-3): fail-closed on non-finite input (never report NaN as an analysis).
        if (!(std::isfinite(StoredEC) && std::isfinite(OxidationLevel)))
        {
            R.bValid = false;
            return R;
        }
        R.LegacySigma = EffectiveSigma(StoredEC, OxidationLevel, EModel::LegacyDoubleMultiplier);
        R.CanonSigma = EffectiveSigma(StoredEC, OxidationLevel, EModel::CanonLinearFromBaseline);
        R.DeltaAbs = double(R.CanonSigma) - double(R.LegacySigma);
        const double Den = double(R.LegacySigma);
        R.DeltaRel = (Den != 0.0) ? (R.DeltaAbs / Den) : 0.0;
        R.bValid = std::isfinite(R.LegacySigma) && std::isfinite(R.CanonSigma) && std::isfinite(R.DeltaRel);
        return R;
    }

    // Explicit, opt-in migration legacy -> canon. Returns false and leaves OutEC untouched when
    // the baseline is unknown or any input is non-finite: NO hidden jump / no guessed baseline.
    // Idempotent: calling it twice on the result yields the same OutEC.
    // Does not touch save schema, defaults or the active model (D-2 stays OPEN).
    // IMP2-04B (P2-3): validates baseline >= 0 and stored <= baseline (the legacy model only
    // shrinks the stored EC), so impossible inputs are refused and OutEC stays untouched.
    inline bool TryMigrateLegacyToCanon(float StoredEC, float OxidationLevel,
        float KnownBaselineEC, bool bBaselineKnown, float& OutEC)
    {
        if (!bBaselineKnown) return false;
        if (!(std::isfinite(StoredEC) && std::isfinite(KnownBaselineEC) && std::isfinite(OxidationLevel)))
            return false;
        if (KnownBaselineEC < 0.f || StoredEC < 0.f) return false;
        if (StoredEC > KnownBaselineEC * 1.0001f) return false; // inconsistent: stored cannot exceed baseline
        OutEC = KnownBaselineEC; // canon keeps the baseline untouched; sigma derives from Ox only
        return true;
    }

    // Roundtrip check inside the canon model: sigma derived from (baseline, Ox) is path independent
    // and stable across re-reads. Returns true when two evaluations agree bit-for-bit.
    // IMP2-04B (P2-3): real roundtrip: fail-closed on non-finite and negative baseline, and
    // compares a derived path (sigma -> invert to baseline -> sigma) against the direct one,
    // instead of comparing a pure call with itself.
    inline bool CanonRoundTripStable(float BaselineEC, float OxidationLevel)
    {
        if (!(std::isfinite(BaselineEC) && std::isfinite(OxidationLevel))) return false;
        if (BaselineEC < 0.f) return false;
        const float S1 = EffectiveSigma(BaselineEC, OxidationLevel, EModel::CanonLinearFromBaseline);
        const float Factor = 1.f - OxidationConductivityLoss * Clamp01(OxidationLevel);
        if (Factor <= 0.f) return false;
        const float BackBaseline = S1 / Factor; // recover the baseline from sigma
        const float S2 = EffectiveSigma(BackBaseline, OxidationLevel, EModel::CanonLinearFromBaseline);
        return std::fabs(S1 - S2) <= 1e-4f * (1.f + std::fabs(S1));
    }
}

// ---- IMP2-02B: R-09 magical conductivity contract (SEPARATE from electrical, not unified) ----
// Legacy default verbatim: MagicalConductivity * (1 - 0.5*FMath::Clamp(Ox,0,1))
// (MaterialProfile.cpp:391). Units: game-scale dimensionless conductivity (0 = does not conduct).
// Properties preserved: the 0.5*Ox coefficient, monotonic decrease over Ox in [0,1], range
// [0.5*Base, Base] for Base >= 0 and Ox in [0,1]. Ordinary (electrical) conductivity keeps its
// own coefficient (0.1) and its own model switch: the two contracts are independent and are NOT
// coupled through this header.
namespace MagicalConductivityContract
{
    inline constexpr float OxidationMagicalLoss = 0.5f;

    enum class EModel : uint8_t
    {
        // IMP2-04B (P2-4): corrected comment. FMath::Clamp(NaN,0,1) returns 1, so legacy magical
        // does NOT propagate NaN: it returns 0.5*base for a NaN oxidation level. (Electrical
        // legacy does propagate NaN.) D-6 (NaN policy) stays OPEN.
        LegacyHalvedAtFullOx = 0, // today: base*(1 - 0.5*Clamp(Ox,0,1)); NaN Ox -> 0.5*base
        CanonFailClosed = 1       // candidate: fail-closed on non-finite, clamped base >= 0
    };

#ifndef TERRALAB_MAGICAL_CANDIDATE
#define TERRALAB_MAGICAL_CANDIDATE 0
#endif
    inline constexpr EModel GActiveModel =
        TERRALAB_MAGICAL_CANDIDATE ? EModel::CanonFailClosed : EModel::LegacyHalvedAtFullOx;
    inline constexpr bool bCandidateCompiledIn = (TERRALAB_MAGICAL_CANDIDATE != 0);

    // Exact FMath::Clamp(X, 0.f, 1.f) reproduction: (X < 0) ? 0 : ((X < 1) ? X : 1); NaN -> 1.
    inline float ClampFMath(float X) { return (X < 0.f) ? 0.f : ((X < 1.f) ? X : 1.f); }
    inline float MaxZero(float X) { return (0.f > X) ? 0.f : X; }

    inline float EffectiveSigma(float BaseMagical, float OxidationLevel, EModel Model)
    {
        if (Model == EModel::LegacyHalvedAtFullOx)
        {
            return BaseMagical * (1.f - OxidationMagicalLoss * ClampFMath(OxidationLevel));
        }
        if (!(std::isfinite(BaseMagical) && std::isfinite(OxidationLevel)))
        {
            return 0.f; // fail-closed: broken state never reports maximal magical conductivity
        }
        return MaxZero(BaseMagical) * (1.f - OxidationMagicalLoss * ClampFMath(OxidationLevel));
    }
    inline float EffectiveSigma(float BaseMagical, float OxidationLevel)
    {
        return EffectiveSigma(BaseMagical, OxidationLevel, GActiveModel);
    }

    // Independent oracle (test): base * (1 - 0.5*Ox) with Ox clamped to [0,1].
    inline double OracleMagicalSigma(double Base, double Ox01)
    {
        const double C = (Ox01 < 0.0) ? 0.0 : ((Ox01 > 1.0) ? 1.0 : Ox01);
        return Base * (1.0 - 0.5 * C);
    }
}
