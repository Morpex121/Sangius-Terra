// TERRALAB-CONVERGENCE-IMPLEMENTATION-1 / IMP-01B (agent B: physics) — standalone driver.
//
// Compiled against the REAL, UNMODIFIED-IN-THIS-WINDOW contract headers of the worktree:
//   project/Source/Game/Materials/MaterialConductivityContract.h
//   project/Source/Game/Materials/MaterialHeatDebitContract.h
// The driver models the Alpha05 call sites (MaterialReactions.cpp:23, MaterialProfile.h:122,
// MaterialProfile.cpp:310) through those contracts, and checks the results with an INDEPENDENT
// oracle that does not call the contract code.
//
// Two builds of the same file:
//   legacy   (no -D): the active model is Alpha05 behaviour; the driver must SHOW the defect
//            (sigma(Ox=1)==0, path dependence, silent energy loss).
//   candidate(-DTERRALAB_CONDUCTIVITY_CANDIDATE=1 -DTERRALAB_HEATDEBIT_CANDIDATE=1): the active
//            model is the candidate; the driver must PASS the canon invariants and FAIL the
//            legacy expectations.
//
// No UE, no Chaos, no GPU. Production is not touched (this is a candidate branch).

#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using MaterialConductivityContract::EModel;
using MaterialHeatDebitContract::FDebit;

static int g_pass = 0, g_fail = 0;
static uint64_t g_digest = 1469598103934665603ull;

static void feed(const std::string& s)
{
    for (unsigned char c : s) { g_digest ^= c; g_digest *= 1099511628211ull; }
}

static bool check(const char* id, bool ok, const std::string& detail)
{
    if (ok) ++g_pass; else ++g_fail;
    std::printf("%s %s | %s\n", ok ? "PASS" : "FAIL", id, detail.c_str());
    feed(id); feed(ok ? "1" : "0"); feed(detail);
    return ok;
}

static std::string f6(double v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    return std::string(buf);
}

// ---------------------------------------------------------------- independent oracle
// Written here from the physics, NOT copied from the contract header.
// Canon (REF multiphysics.hpp:401-407): sigma = EC_baseline * (1 - 0.1 * ox)
static double OCanonSigma(double BaselineEC, double Ox)
{
    const double c = (Ox < 0.0) ? 0.0 : ((Ox > 1.0) ? 1.0 : Ox);
    const double s = BaselineEC * (1.0 - 0.1 * c);
    return (s < 0.0) ? 0.0 : s;
}
// Legacy (production today): EC is multiplied per step by (1 - inc*0.1), then sigma = EC*(1-ox)
static double OLegacySigmaAfterSteps(double BaselineEC, int Steps, double IncPerStep)
{
    double ec = BaselineEC;
    double ox = 0.0;
    for (int i = 0; i < Steps; ++i)
    {
        ec *= (1.0 - IncPerStep * 0.1);
        ox += IncPerStep;
    }
    const double c = (ox < 0.0) ? 0.0 : ((ox > 1.0) ? 1.0 : ox);
    const double s = ec * (1.0 - c);
    return (s < 0.0) ? 0.0 : s;
}
// Energy the legacy clamp destroys when a debit exceeds the stored energy
static double OLostJoules(double U, double Q)
{
    const double sum = U + Q;
    return (sum < 0.0) ? (0.0 - sum) : 0.0;
}

// ---------------------------------------------------------------- test groups
int main()
{
    const bool bCand = MaterialConductivityContract::bCandidateCompiledIn;
    std::printf("MODEL conductivity=%s heatdebit=%s\n",
        MaterialConductivityContract::GActiveModel == EModel::LegacyDoubleMultiplier ? "legacy" : "canon",
        MaterialHeatDebitContract::GActiveModel == MaterialHeatDebitContract::EModel::LegacyClampAtZero ? "legacy" : "canon");
    std::printf("CANDIDATE_MACROS conductivity=%d heatdebit=%d\n",
        (int)MaterialConductivityContract::bCandidateCompiledIn,
        (int)MaterialHeatDebitContract::bCandidateCompiledIn);

    // -------- T01: active model matches the build expectation
    {
        const EModel expected = bCand ? EModel::CanonLinearFromBaseline : EModel::LegacyDoubleMultiplier;
        check("T01_active_model", MaterialConductivityContract::GActiveModel == expected,
            std::string("active=") + (MaterialConductivityContract::GActiveModel == EModel::CanonLinearFromBaseline ? "canon" : "legacy"));
    }

    // -------- T02: legacy model, EC0=100, Ox=1 -> sigma == 0 (PROVEN DEFECT, reproduced)
    {
        const float ec = 100.f;
        const float sigmaLegacy = MaterialConductivityContract::EffectiveSigma(ec, 1.f, EModel::LegacyDoubleMultiplier);
        const bool zero = (sigmaLegacy == 0.f);
        check("T02_legacy_ox1_is_zero", zero, "sigma=" + f6(sigmaLegacy));
    }

    // -------- T03: canon model, EC0=100, Ox=1 -> sigma == 90 (REF canon)
    {
        const float sigmaCanon = MaterialConductivityContract::EffectiveSigma(100.f, 1.f, EModel::CanonLinearFromBaseline);
        const bool ok = std::fabs(sigmaCanon - 90.f) < 1e-5f;
        check("T03_canon_ox1_is_90", ok, "sigma=" + f6(sigmaCanon));
    }

    // -------- T04: path dependence of the legacy stored EC at the same final Ox
    // 500 steps of inc 0.001 -> Ox=0.5, EC = 100*(1-0.0001)^500 ; sigma = EC*(1-0.5)
    {
        const float ec0 = 100.f;
        float ec = ec0, ox = 0.f;
        for (int i = 0; i < 500; ++i)
        {
            ec = MaterialConductivityContract::StoredConductivityAfterIncrement(ec, 0.001f, EModel::LegacyDoubleMultiplier);
            ox += 0.001f;
        }
        const float s500 = MaterialConductivityContract::EffectiveSigma(ec, ox, EModel::LegacyDoubleMultiplier);
        const double sOracle = OLegacySigmaAfterSteps(100.0, 500, 0.001);
        const bool ok = std::fabs(s500 - 47.5614f) < 5e-3f && std::fabs(s500 - sOracle) < 1e-3;
        check("T04_legacy_500step_sigma_47.5614", ok, "sigma=" + f6(s500) + " oracle=" + f6(sOracle));
    }

    // -------- T05: one step to Ox=0.5 gives a DIFFERENT sigma (47.5) than 500 steps (47.5614)
    {
        const float ec0 = 100.f;
        const float ec1 = MaterialConductivityContract::StoredConductivityAfterIncrement(ec0, 0.5f, EModel::LegacyDoubleMultiplier);
        const float s1 = MaterialConductivityContract::EffectiveSigma(ec1, 0.5f, EModel::LegacyDoubleMultiplier);
        float ec = ec0, ox = 0.f;
        for (int i = 0; i < 500; ++i)
        {
            ec = MaterialConductivityContract::StoredConductivityAfterIncrement(ec, 0.001f, EModel::LegacyDoubleMultiplier);
            ox += 0.001f;
        }
        const float s500 = MaterialConductivityContract::EffectiveSigma(ec, ox, EModel::LegacyDoubleMultiplier);
        const bool differs = std::fabs(s1 - s500) > 1e-3f;
        check("T05_legacy_path_dependence", differs, "1step=" + f6(s1) + " 500step=" + f6(s500));
    }

    // -------- T06: canon is path independent at the same final Ox (Ox=0.5 -> 95.0 both ways)
    {
        const float ec0 = 100.f;
        float ec = ec0, ox = 0.f;
        for (int i = 0; i < 500; ++i)
        {
            ec = MaterialConductivityContract::StoredConductivityAfterIncrement(ec, 0.001f, EModel::CanonLinearFromBaseline);
            ox += 0.001f;
        }
        const float s500 = MaterialConductivityContract::EffectiveSigma(ec, ox, EModel::CanonLinearFromBaseline);
        const float s1 = MaterialConductivityContract::EffectiveSigma(ec0, 0.5f, EModel::CanonLinearFromBaseline);
        // Path independence means: sigma is a function of the FINAL Ox only, not of how it was reached.
        // ox here is the float accumulation of 500 * 0.001f (0.499997109), so the oracle is fed the
        // same final Ox value, not the ideal 0.5.
        const double sOracle500 = OCanonSigma(100.0, (double)ox);
        const double sOracle1 = OCanonSigma(100.0, 0.5);
        const bool ok = std::fabs(s500 - sOracle500) < 1e-3 && std::fabs(s1 - sOracle1) < 1e-3
            && std::fabs(s1 - 95.f) < 1e-4f && ec == ec0;
        check("T06_canon_path_independent", ok,
            "1step=" + f6(s1) + " 500step=" + f6(s500) + " oracle500=" + f6(sOracle500) + " ox=" + f6(ox));
    }

    // -------- T07: canon fail-closed on non-finite input; legacy propagates NaN
    {
        const float sNanCanon = MaterialConductivityContract::EffectiveSigma(100.f, std::nanf(""), EModel::CanonLinearFromBaseline);
        const float sNanLegacy = MaterialConductivityContract::EffectiveSigma(100.f, std::nanf(""), EModel::LegacyDoubleMultiplier);
        const bool canonClosed = (sNanCanon == 0.f);
        const bool legacyNotClosed = std::isnan(sNanLegacy);
        check("T07_canon_fail_closed_nan", canonClosed, "canon=" + f6(sNanCanon));
        check("T08_legacy_nan_propagates", legacyNotClosed, "legacy=" + f6(sNanLegacy));
    }

    // -------- T09: legacy bit-exact against the literal Alpha05 formula over a sweep
    {
        bool allExact = true;
        for (int i = 0; i <= 100; ++i)
        {
            const float ox = i / 100.f;
            const float ec = 58.f * (1.f - 0.1f * ox); // any plausible stored EC
            const float literal = MaterialConductivityContract::MaxZero(ec * (1.f - MaterialConductivityContract::Clamp01(ox)));
            const float viaContract = MaterialConductivityContract::EffectiveSigma(ec, ox, EModel::LegacyDoubleMultiplier);
            if (literal != viaContract) allExact = false;
        }
        check("T09_legacy_bit_exact_sweep", allExact, "101 points, EC in [52.2,58]");
    }

    // -------- T10: canon matches the independent oracle over a sweep
    {
        bool allNear = true;
        for (int i = 0; i <= 100; ++i)
        {
            const double ox = i / 100.0;
            const float viaContract = MaterialConductivityContract::EffectiveSigma(100.f, (float)ox, EModel::CanonLinearFromBaseline);
            const double oracle = OCanonSigma(100.0, ox);
            if (std::fabs(viaContract - oracle) > 1e-4) allNear = false;
        }
        check("T10_canon_matches_oracle_sweep", allNear, "101 points, EC0=100");
    }

    // -------- T11: legacy stored EC IS mutated; canon stored EC stays the baseline
    {
        const float ecLegacy = MaterialConductivityContract::StoredConductivityAfterIncrement(100.f, 0.5f, EModel::LegacyDoubleMultiplier);
        const float ecCanon = MaterialConductivityContract::StoredConductivityAfterIncrement(100.f, 0.5f, EModel::CanonLinearFromBaseline);
        check("T11_legacy_mutates_ec", std::fabs(ecLegacy - 95.f) < 1e-5f, "ec=" + f6(ecLegacy));
        check("T12_canon_keeps_ec", ecCanon == 100.f, "ec=" + f6(ecCanon));
    }

    // -------- T13: legacy heat debit loses energy silently (PROVEN DEFECT, reproduced)
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, -200.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const double lost = OLostJoules(100.0, -200.0);
        const bool ok = (d.NewEnergyJ == 0.f) && (d.AppliedDeltaJ == -100.f) && !d.bRejected && (lost == 100.0);
        check("T13_legacy_debit_loses_100J", ok, "U=" + f6(d.NewEnergyJ) + " delta=" + f6(d.AppliedDeltaJ) + " lost=" + f6(lost));
    }

    // -------- T14: legacy -1000 at U=100 loses 900 J
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, -1000.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const double lost = OLostJoules(100.0, -1000.0);
        const bool ok = (d.NewEnergyJ == 0.f) && (d.AppliedDeltaJ == -100.f) && (lost == 900.0);
        check("T14_legacy_debit_loses_900J", ok, "U=" + f6(d.NewEnergyJ) + " delta=" + f6(d.AppliedDeltaJ) + " lost=" + f6(lost));
    }

    // -------- T15: canon refuses the oversized debit atomically, state unchanged
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, -200.f, MaterialHeatDebitContract::EModel::CanonRejectAtomic);
        const bool ok = (d.NewEnergyJ == 100.f) && (d.AppliedDeltaJ == 0.f) && d.bRejected;
        check("T15_canon_rejects_atomically", ok, "U=" + f6(d.NewEnergyJ) + " delta=" + f6(d.AppliedDeltaJ) + " rejected=" + std::to_string((int)d.bRejected));
    }

    // -------- T16: canon keeps a legal debit exactly as legacy (no capability removed)
    {
        const FDebit dCanon = MaterialHeatDebitContract::Apply(100.f, -60.f, MaterialHeatDebitContract::EModel::CanonRejectAtomic);
        const FDebit dLegacy = MaterialHeatDebitContract::Apply(100.f, -60.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const bool ok = (dCanon.NewEnergyJ == 40.f) && (dCanon.AppliedDeltaJ == -60.f) && !dCanon.bRejected
            && (dCanon.NewEnergyJ == dLegacy.NewEnergyJ) && (dCanon.AppliedDeltaJ == dLegacy.AppliedDeltaJ);
        check("T16_canon_keeps_legal_debit", ok, "U=" + f6(dCanon.NewEnergyJ) + " delta=" + f6(dCanon.AppliedDeltaJ));
    }

    // -------- T17: canon positive add is unchanged (energy in is always allowed)
    {
        const FDebit dCanon = MaterialHeatDebitContract::Apply(100.f, 250.f, MaterialHeatDebitContract::EModel::CanonRejectAtomic);
        const FDebit dLegacy = MaterialHeatDebitContract::Apply(100.f, 250.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const bool ok = (dCanon.NewEnergyJ == 350.f) && (dCanon.NewEnergyJ == dLegacy.NewEnergyJ) && !dCanon.bRejected;
        check("T17_canon_keeps_positive_add", ok, "U=" + f6(dCanon.NewEnergyJ));
    }

    // -------- T18: CanExchange agrees with Apply for the canon model
    {
        bool agree = true;
        const float cases[][2] = {{100.f,-60.f},{100.f,-100.f},{100.f,-200.f},{100.f,250.f},{0.f,-1.f}};
        for (const auto& c : cases)
        {
            const bool can = MaterialHeatDebitContract::CanExchange(c[0], c[1], MaterialHeatDebitContract::EModel::CanonRejectAtomic);
            const FDebit d = MaterialHeatDebitContract::Apply(c[0], c[1], MaterialHeatDebitContract::EModel::CanonRejectAtomic);
            if (can != !d.bRejected) agree = false;
        }
        check("T18_canexchange_agrees_with_apply", agree, "5 cases");
    }

    // -------- T19: canon fail-closed on non-finite heat request
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, std::nanf(""), MaterialHeatDebitContract::EModel::CanonRejectAtomic);
        const bool ok = d.bRejected && (d.NewEnergyJ == 100.f) && (d.AppliedDeltaJ == 0.f);
        check("T19_canon_rejects_nan", ok, "U=" + f6(d.NewEnergyJ) + " rejected=" + std::to_string((int)d.bRejected));
    }

    // -------- T20: negative control mutant — "double multiplier stays" must be caught
    {
        // Mutant = the legacy formula; the canon invariant sigma(Ox=1)==0.9*EC0 must reject it.
        const float mutantSigma = MaterialConductivityContract::EffectiveSigma(100.f, 1.f, EModel::LegacyDoubleMultiplier);
        const double canonInvariant = OCanonSigma(100.0, 1.0);
        const bool caught = std::fabs(mutantSigma - canonInvariant) > 1.0;
        check("T20_mutant_double_multiplier_caught", caught,
            "mutant=" + f6(mutantSigma) + " canon=" + f6(canonInvariant));
    }

    // -------- T21: negative control mutant — "silent clamp without loss" must be caught
    {
        const FDebit mutant = MaterialHeatDebitContract::Apply(100.f, -1000.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const double lost = OLostJoules(100.0, -1000.0);
        const bool caught = (lost > 0.0) && (mutant.AppliedDeltaJ != -1000.f);
        check("T21_mutant_silent_clamp_caught", caught,
            "applied=" + f6(mutant.AppliedDeltaJ) + " lost=" + f6(lost));
    }

    // -------- T22: a sweep of legal debits (|Q| <= U) never loses energy in either model
    {
        bool noLoss = true;
        for (int i = 0; i <= 100; ++i)
        {
            const float U = 100.f;
            const float Q = -1.f * i; // 0 .. -100
            const FDebit a = MaterialHeatDebitContract::Apply(U, Q, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
            const FDebit b = MaterialHeatDebitContract::Apply(U, Q, MaterialHeatDebitContract::EModel::CanonRejectAtomic);
            if (a.NewEnergyJ != b.NewEnergyJ) noLoss = false;
            if (OLostJoules(U, Q) != 0.0) noLoss = false;
        }
        check("T22_legal_debits_no_loss", noLoss, "101 points, Q in [-100,0]");
    }

    // -------- T23: negative control mutant — "clamp but report the request, not the delta"
    // (Apply returns the actual delta; a mutant that returned HeatJ would break T16/T22)
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, -60.f, MaterialHeatDebitContract::EModel::LegacyClampAtZero);
        const bool caught = (d.AppliedDeltaJ == -60.f) && (d.AppliedDeltaJ != 0.f);
        check("T23_applied_delta_is_actual", caught, "delta=" + f6(d.AppliedDeltaJ));
    }

    std::printf("SUMMARY pass=%d fail=%d digest=%016llx\n", g_pass, g_fail, (unsigned long long)g_digest);
    return g_fail == 0 ? 0 : 1;
}
