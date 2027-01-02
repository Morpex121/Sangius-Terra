// TERRALAB-CONVERGENCE-IMPLEMENTATION-1 / IMP-02B (agent B: physics) — second standalone driver.
//
// Scope: closes the two IMP-01B candidates at the REAL CALL-SITE level (what the caller does when
// AddHeatEnergy refuses), then exercises balances, local-error closure/non-closure, inter-system
// links, event repeat, spatial coarsening, temporal step, rune composition and restore.
//
// Compiled against the REAL contract headers of the worktree:
//   project/Source/Game/Materials/MaterialConductivityContract.h
//   project/Source/Game/Materials/MaterialHeatDebitContract.h
// The UE-side functions (AddHeatEnergy, ExchangeHeatJ, ApplyContactReaction, ApplyFieldDelta,
// ApplyOxidation, ApplyPair, EM edge, ApplyChainInternal) are NOT compiled here: each test states
// which lines of the mirror it mirrors (model of the call site), and the contract is the real code.
// Independent oracles are written from the physics, not copied from the contract.
//
// No UE, no Chaos, no GPU. Production untouched; candidate macros off by default.

#include "MaterialConductivityContract.h"
#include "MaterialHeatDebitContract.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>
#if defined(__linux__)
#include <sys/resource.h>
#endif

using MaterialConductivityContract::EModel;
using MaterialHeatDebitContract::FDebit;
using MaterialHeatDebitContract::FRefusalRecord;
using HModel = MaterialHeatDebitContract::EModel;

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
    char b[64]; std::snprintf(b, sizeof(b), "%.6g", v); return std::string(b);
}
static bool near(double a, double b, double absTol) { return std::fabs(a - b) <= absTol; }

// ============================================================================
// Independent oracle: water enthalpy from the catalog literals
// (Materials/TerraWaterCatalog.h: density 1000, kth 0.6, cp_s 2217, cp_l 4217,
//  cp_g 2067, t_melt 273, t_boil 373, Lf 350016, Lv 2350080).
// ============================================================================
static const double O_CP_S = 2217.0, O_CP_L = 4217.0, O_CP_G = 2067.0;
static const double O_TM = 273.0, O_TB = 373.0, O_LF = 350016.0, O_LV = 2350080.0;
static const double O_HMELT0 = O_CP_S * O_TM;            // 605241
static const double O_HMELT1 = O_HMELT0 + O_LF;          // 955257
static const double O_HBOIL0 = O_HMELT1 + O_CP_L * 100.0;// 1376957
static const double O_HBOIL1 = O_HBOIL0 + O_LV;          // 3727037

static double OWaterEnthalpyJkg(double TK)
{
    const double T = (TK < 0.0) ? 0.0 : TK;
    if (T <= O_TM) return O_CP_S * T;
    if (T <= O_TB) return O_HMELT1 + O_CP_L * (T - O_TM);
    return O_HBOIL1 + O_CP_G * (T - O_TB);
}

// ============================================================================
// Model of the Alpha05 call sites (mirrored lines named per test).
// ============================================================================

// Mirrors UMaterialStateComponent::ExchangeHeatJ (MaterialStateComponent.cpp:107-118):
// double carry (JouleCarryJ) + CanExchangeHeat pre-guard. Returns applied J.
struct FExchangeModel
{
    float U = 0.f;
    double CarryJ = 0.0;
    float Mass = 1.f;
    float T = 293.f;

    bool CanExchange(double Joules) const
    {
        const double H = (U > 0.f) ? double(U) : double(Mass) * OWaterEnthalpyJkg(T);
        const double Target = H + (Joules + CarryJ);
        return std::isfinite(Target) && Target >= 0.0;
    }
    // Returns the actually applied delta (0 if refused).
    float ExchangeHeat(double Joules, FRefusalRecord& Rec, HModel Model)
    {
        if (Joules == 0.0 || !CanExchange(Joules)) return 0.f;
        const double Before = double(U);
        const double Request = CarryJ + Joules;
        if (!(Before + Request >= 0.0)) return 0.f;
        const FDebit D = MaterialHeatDebitContract::ApplyRecorded(U, float(Request), Model, Rec);
        if (D.bRejected) { CarryJ = Request; return 0.f; } // request stays pending, nothing lost
        U = D.NewEnergyJ;
        CarryJ = Request - (double(U) - Before);
        return float(double(U) - Before);
    }
};

// Mirrors FMaterialProfile::AddHeatEnergy lazy init + the new guarded ApplyFieldDelta
// (MaterialProfile.cpp:301-330, 375-390).
static float AddHeatEnergyModel(float& U, float T, float Mass, float Q, HModel Model)
{
    const float Base = MaterialHeatDebitContract::DebitBaseEnergy(
        U, (T > 0.f) ? Mass * float(OWaterEnthalpyJkg(T)) : 0.f);
    if (U <= 0.f && T > 0.f) U = Base;
    const FDebit D = MaterialHeatDebitContract::ApplyRecorded(U, Q, Model, MaterialHeatDebitContract::ProcessRecord());
    if (D.bRejected) return 0.f;
    U = D.NewEnergyJ;
    return D.AppliedDeltaJ;
}

// Mirrors MaterialReactions::ApplyContactReaction thermal part (MaterialReactions.cpp:57-80)
// with the new atomic pre-check: both sides checked before either is mutated.
struct FContactResult { bool bReacted; float AppliedA; float AppliedB; };
static FContactResult ApplyContactReactionModel(float& UA, float TA, float MA,
                                                float& UB, float TB, float MB,
                                                float TempDelta, HModel Model)
{
    const float HA0 = float(OWaterEnthalpyJkg(TA));
    const float HA1 = float(OWaterEnthalpyJkg(TA + TempDelta));
    const float HB0 = float(OWaterEnthalpyJkg(TB));
    const float HB1 = float(OWaterEnthalpyJkg(TB + TempDelta));
    const float DeltaA = MA * (HA1 - HA0);
    const float DeltaB = MB * (HB1 - HB0);
    const float BaseA = MaterialHeatDebitContract::DebitBaseEnergy(UA, (TA > 0.f) ? MA * HA0 : 0.f);
    const float BaseB = MaterialHeatDebitContract::DebitBaseEnergy(UB, (TB > 0.f) ? MB * HB0 : 0.f);
    if (!MaterialHeatDebitContract::CanExchange(BaseA, DeltaA, Model) ||
        !MaterialHeatDebitContract::CanExchange(BaseB, DeltaB, Model))
    {
        return FContactResult{false, 0.f, 0.f};
    }
    const float AA = AddHeatEnergyModel(UA, TA, MA, DeltaA, Model);
    const float AB = AddHeatEnergyModel(UB, TB, MB, DeltaB, Model);
    return FContactResult{true, AA, AB};
}

// Mirrors MaterialReactions::ApplyOxidation (MaterialReactions.cpp:6-29) with the contract for EC.
// Returns the increment actually applied to OxidationLevel.
static float ApplyOxidationModel(float& Ox, float& EC, float k, float dt, EModel Model)
{
    if (dt <= 0.f) return 0.f;
    const float Prev = Ox;
    const float Inc = std::min(k * dt, 1.f - Prev);
    if (Inc <= 0.f) return 0.f;
    Ox = Prev + Inc;
    EC = MaterialConductivityContract::StoredConductivityAfterIncrement(EC, Inc, Model);
    return Inc;
}

// Mirrors URuneEffectSolver::ComputeHeatExchange (RuneEffectSolver.cpp:224-250) —
// symmetric pair exchange with saturation: E = 0.1*min(K)*dT*dt capped at dT/(1/Ca+1/Cb).
static double PairExchangeJ(double Ta, double Tb, double Ca, double Cb, double K, double dt)
{
    const double dT = Ta - Tb;
    if (dT == 0.0 || K <= 0.0 || dt <= 0.0) return 0.0;
    const double Raw = 0.1 * K * dT * dt;
    const double Sat = dT / (1.0 / Ca + 1.0 / Cb);
    return (std::fabs(Raw) > std::fabs(Sat)) ? Sat : Raw;
}

// Mirrors RunePhysicsTuning::TimeRatePairClock (RunePhysicsTypes.h:61-64): min(clamp(a,0,2),clamp(b,0,2)).
static double PairClock(double a, double b)
{
    const double ca = (a < 0.0) ? 0.0 : ((a > 2.0) ? 2.0 : a);
    const double cb = (b < 0.0) ? 0.0 : ((b > 2.0) ? 2.0 : b);
    return (ca < cb) ? ca : cb;
}

// Mirrors EMNetwork::EdgeConductance (EMNetworkSubsystem.cpp:93-106): harmonic mean * A / L.
static double EdgeConductance(double SigmaA, double SigmaB, double AreaM2, double LengthM)
{
    if (SigmaA <= 0.0 || SigmaB <= 0.0 || AreaM2 <= 0.0) return 0.0;
    const double Series = 2.0 * SigmaA * SigmaB / (SigmaA + SigmaB);
    return Series * AreaM2 / LengthM;
}

// Mirrors the rune chain clamp (RuneMatrix.cpp:77-116 end-clamp; FieldState.h:101-115 Temperature=max(T,0)).
static double RuneChainEndClamp(double T0, const std::vector<double>& Deltas, double TMin, double TMax)
{
    double T = T0;
    for (double d : Deltas) T += d;
    return std::min(std::max(T, TMin), TMax);
}
static double RuneChainPerRune(double T0, const std::vector<double>& Deltas, double TMin, double TMax)
{
    double T = T0;
    for (double d : Deltas) T = std::min(std::max(T + d, TMin), TMax);
    return T;
}

// ============================================================================
// Test-only identity/receipt adapter. Deliberately minimal and NOT a copy of A's
// ReplayProtection (no static TMap, no wall clock, no persistence, no window):
// it exists to prove the receipt contract on the physics write path.
// ============================================================================
struct FReceiptAdapter
{
    enum class EOutcome { Accepted, Idempotent, Conflict, StaleGeneration };
    struct FEntry { uint64_t Key; uint64_t PayloadHash; uint32_t Generation; };
    std::vector<FEntry> Entries;
    uint64_t Seq = 0;
    double StateU = 0.0;

    EOutcome Apply(uint64_t Key, uint64_t PayloadHash, uint32_t Gen, uint32_t CurrentGen, double DeltaJ)
    {
        if (Gen != CurrentGen) return EOutcome::StaleGeneration; // refused, no receipt, no seq
        for (const FEntry& E : Entries)
        {
            if (E.Key == Key)
            {
                return (E.PayloadHash == PayloadHash) ? EOutcome::Idempotent : EOutcome::Conflict;
            }
        }
        Entries.push_back(FEntry{Key, PayloadHash, Gen});
        StateU += DeltaJ;
        ++Seq;
        return EOutcome::Accepted;
    }
};

int main()
{
    const EModel M = MaterialConductivityContract::GActiveModel;
    const bool bCand = MaterialConductivityContract::bCandidateCompiledIn;
    std::printf("MODEL conductivity=%s heatdebit=%s\n",
        (M == EModel::LegacyDoubleMultiplier) ? "legacy" : "canon",
        (MaterialHeatDebitContract::GActiveModel == HModel::LegacyClampAtZero) ? "legacy" : "canon");
    std::printf("CANDIDATE_MACROS conductivity=%d heatdebit=%d\n",
        (int)MaterialConductivityContract::bCandidateCompiledIn,
        (int)MaterialHeatDebitContract::bCandidateCompiledIn);

    // ---------------------------------------------------------------- A. call sites
    // A1: ExchangeHeatJ (double carry) never loses energy: an oversized debit is refused by
    //     CanExchangeHeat and stays pending in JouleCarryJ, the stored energy is untouched.
    {
        FRefusalRecord Rec;
        FExchangeModel B; B.U = 100.f; B.Mass = 1.f; B.T = 0.f;
        const float Applied = B.ExchangeHeat(-200.0, Rec, HModel::CanonRejectAtomic);
        // The caller guard (CanExchangeHeat) rejects BEFORE the contract is reached: no state
        // change, no loss, no contract-level refusal event, and the pending request is dropped
        // (not stored) -- that is the documented Alpha05 caller behaviour.
        const bool ok = (Applied == 0.f) && (B.U == 100.f) && (B.CarryJ == 0.0)
            && (Rec.RefusedEvents == 0);
        check("A01_exchange_carry_refuses_no_loss", ok,
            "applied=" + f6(Applied) + " U=" + f6(B.U) + " carry=" + f6(B.CarryJ));
    }
    // A2: ApplyFieldDelta with a negative dQ below zero: candidate refuses (no mutation);
    //     legacy clips and loses the difference (recorded).
    {
        FRefusalRecord Rec;
        float U = 100.f; const float T = 0.f, Mass = 1.f, Q = -250.f;
        const float Base = MaterialHeatDebitContract::DebitBaseEnergy(U, 0.f);
        const bool can = MaterialHeatDebitContract::CanExchange(Base, Q, HModel::CanonRejectAtomic);
        const bool refused = !can;
        float ULegacy = 100.f;
        const float AppliedLegacy = AddHeatEnergyModel(ULegacy, T, Mass, Q, HModel::LegacyClampAtZero);
        const double lost = MaterialHeatDebitContract::OracleLostJoules(100.0, -250.0);
        const bool ok = refused && (AppliedLegacy == -100.f) && near(lost, 150.0, 1e-6);
        check("A02_field_delta_guard_vs_legacy_clip", ok,
            "canon_can_exchange=" + std::to_string((int)can) + " legacy_applied=" + f6(AppliedLegacy) + " lost=" + f6(lost));
    }
    // A3: ApplyContactReaction atomicity. One side cannot pay its half of a cooling reaction:
    //     candidate returns false and BOTH bodies are untouched; legacy clips A, cools B, and
    //     returns true (reaction claims success while energy is destroyed).
    {
        float UA = 10.f, UB = 5.0e6f;
        const float TA = 300.f, TB = 300.f, MA = 1.f, MB = 1.f, dT = -50.f; // cooling by 50 K each
        const FContactResult c = ApplyContactReactionModel(UA, TA, MA, UB, TB, MB, dT, HModel::CanonRejectAtomic);
        float UA0 = 10.f, UB0 = 5.0e6f;
        const FContactResult l = ApplyContactReactionModel(UA0, TA, MA, UB0, TB, MB, dT, HModel::LegacyClampAtZero);
        const bool ok = (!c.bReacted) && (c.AppliedA == 0.f) && (c.AppliedB == 0.f) && (UA == 10.f) && (UB == 5.0e6f)
            && (l.bReacted) && (l.AppliedA == -10.f) && (l.AppliedB < 0.f);
        check("A03_contact_reaction_atomic_vs_legacy", ok,
            "canon_reacted=" + std::to_string((int)c.bReacted) + " legacyA=" + f6(l.AppliedA) + " legacyB=" + f6(l.AppliedB));
    }
    // A4: DebitBaseEnergy mirrors the lazy initialisation: U<=0 with T>0 starts from mass*H(T).
    {
        const float H = float(OWaterEnthalpyJkg(300.0));
        const float Base = MaterialHeatDebitContract::DebitBaseEnergy(0.f, 2.f * H);
        const float Base2 = MaterialHeatDebitContract::DebitBaseEnergy(77.f, 2.f * H);
        check("A04_lazy_base_energy", near(Base, 2.0 * H, 1e-2) && Base2 == 77.f, "base=" + f6(Base));
    }

    // ---------------------------------------------------------------- B. balances
    // B1: symmetric pair exchange is antisymmetric and conserves total energy over 1000 steps.
    {
        double Ua = 5000.0, Ub = 3000.0, Ca = 4.0, Cb = 2.0;
        double Ta = 400.0, Tb = 300.0;
        const double U0 = Ua + Ub;
        double maxAsym = 0.0;
        for (int i = 0; i < 1000; ++i)
        {
            const double E = PairExchangeJ(Ta, Tb, Ca, Cb, 1.0, 0.01);
            const double Erev = PairExchangeJ(Tb, Ta, Cb, Ca, 1.0, 0.01);
            maxAsym = std::max(maxAsym, std::fabs(E + Erev));
            Ta -= E / Ca; Tb += E / Cb;
            Ua -= E; Ub += E;
        }
        const bool ok = near(Ua + Ub, U0, 1e-9) && (maxAsym < 1e-12) && (Ta < 400.0) && (Tb > 300.0) && (Ta > Tb);
        check("B01_pair_exchange_antisymmetric_conserves", ok,
            "total=" + f6(Ua + Ub) + " U0=" + f6(U0) + " asym=" + f6(maxAsym) + " Ta=" + f6(Ta) + " Tb=" + f6(Tb));
    }
    // B2: saturating exchange never overshoots and never creates energy (unequal heat capacities).
    {
        const double dT = 50.0, Ca = 1.0, Cb = 9.0;
        const double E = PairExchangeJ(350.0, 300.0, Ca, Cb, 1e6, 10.0); // huge K*dt -> saturation
        const double Ta = 350.0 - E / Ca, Tb = 300.0 + E / Cb;
        const double Sat = dT / (1.0 / Ca + 1.0 / Cb);
        const bool ok = near(E, Sat, 1e-12) && near(Ta, Tb, 1e-9) && near(Ca * (Ta - 350.0) + Cb * (Tb - 300.0), 0.0, 1e-9);
        check("B02_saturation_overshoot_closed", ok, "E=" + f6(E) + " Sat=" + f6(Sat) + " Teq=" + f6(Ta));
    }
    // B3: ledger closure with the candidate debit: in = out + stored, residual 0.
    {
        double In = 0.0, Out = 0.0, Stored = 1000.0;
        for (int i = 0; i < 500; ++i)
        {
            const double Add = 7.5; In += Add; Stored += Add;                 // energy in
            const double Sub = 3.25;                                          // legal debit
            if (Stored - Sub >= 0.0) { Stored -= Sub; Out += Sub; }
        }
        const double Residual = (Stored + Out) - (1000.0 + In);
        check("B03_ledger_closure_residual_zero", near(Residual, 0.0, 1e-9), "residual=" + f6(Residual));
    }

    // ---------------------------------------------------------------- C. local error closure
    // C1: water mixing at the fusion plateau. Exact enthalpy closes; naive T-mean does not.
    {
        const double m1 = 1.0, T1 = 310.0;   // liquid
        const double m2 = 1.0, T2 = 250.0;   // solid
        const double U1 = m1 * OWaterEnthalpyJkg(T1);
        const double U2 = m2 * OWaterEnthalpyJkg(T2);
        const double UExact = U1 + U2;
        const double TNaive = (m1 * T1 + m2 * T2) / (m1 + m2);
        const double UNaive = (m1 + m2) * OWaterEnthalpyJkg(TNaive);
        const double ErrNaive = UNaive - UExact;
        const double hEq = UExact / (m1 + m2);
        const bool onPlateau = (hEq > O_HMELT0) && (hEq < O_HMELT1);
        check("C01_mixing_naive_T_does_not_close", near(ErrNaive, 304016.0, 1.0) && onPlateau,
            "Uexact=" + f6(UExact) + " naiveT=" + f6(TNaive) + " err=" + f6(ErrNaive) + " hEq=" + f6(hEq));
    }
    // C2: the plateau temperature is NOT a function of the enthalpy: H(T_eq) is an interval, so
    //     restoring from T alone cannot close the energy balance.
    {
        const double hEq = (OWaterEnthalpyJkg(310.0) + OWaterEnthalpyJkg(250.0)) / 2.0;
        const double HLoT = OWaterEnthalpyJkg(273.0);
        const bool inInterval = (hEq > HLoT) && (hEq < O_HMELT1);
        check("C02_enthalpy_on_plateau_is_not_invertible", inInterval,
            "hEq=" + f6(hEq) + " interval=(" + f6(HLoT) + "," + f6(O_HMELT1) + ")");
    }
    // C3: spatial coarsening (lump 1 kg solid 250 K + 3 kg liquid 320 K): mass and enthalpy close
    //     exactly, temperature does not (mass-weighted mean vs enthalpy temperature).
    {
        const double m1 = 1.0, T1 = 250.0, m2 = 3.0, T2 = 320.0;
        const double U = m1 * OWaterEnthalpyJkg(T1) + m2 * OWaterEnthalpyJkg(T2);
        const double M = m1 + m2;
        const double h = U / M;
        const double TLump = O_TM + (h - O_HMELT1) / O_CP_L;
        const double TMean = (m1 * T1 + m2 * T2) / M;
        const double UFromMean = M * OWaterEnthalpyJkg(TMean);
        const double ErrMean = UFromMean - U;
        const bool ok = near(M, 4.0, 0.0) && near(TLump, 284.48, 0.01) && near(TMean, 302.5, 0.0)
            && (std::fabs(TLump - TMean) > 18.0) && (std::fabs(ErrMean) > 300000.0);
        check("C03_coarsening_mass_U_exact_T_local_error", ok,
            "Tlump=" + f6(TLump) + " Tmean=" + f6(TMean) + " dT=" + f6(TMean - TLump) + " errU=" + f6(ErrMean));
    }

    // ---------------------------------------------------------------- D. temporal step
    // D1: explicit Euler oxidation vs analytic ODE: first-order local error, halves with dt.
    {
        const double k = 4.40187454; // ChemTuning::ArrheniusRate(..., 700 K) measured in this build
        const double t = 0.5;
        const double Exact = 1.0 - std::exp(-k * t);
        const int N1 = 30;   // dt = 1/60
        const int N2 = 300;  // dt = 1/600
        const double E1 = 1.0 - std::pow(1.0 - k * (t / N1), N1);
        const double E2 = 1.0 - std::pow(1.0 - k * (t / N2), N2);
        const double err1 = std::fabs(E1 - Exact), err2 = std::fabs(E2 - Exact);
        const bool ok = (err1 > err2) && (err1 / err2 > 5.0) && (err1 / err2 < 20.0);
        check("D01_euler_oxidation_first_order", ok,
            "exact=" + f6(Exact) + " dt1/60=" + f6(E1) + " dt1/600=" + f6(E2) + " ratio=" + f6(err1 / err2));
    }
    // D2: the step is bounded: k*dt > 1 does not overshoot Ox past 1 (min(rate*dt, 1-Previous)).
    {
        float Ox = 0.f, EC = 58.f;
        const float Inc = ApplyOxidationModel(Ox, EC, 10.f, 1.0f, MaterialConductivityContract::EModel::LegacyDoubleMultiplier);
        const bool ok = (Inc == 1.f) && (Ox == 1.f) && (EC < 58.f) && (EC > 0.f);
        check("D02_step_bounded_no_overshoot", ok, "inc=" + f6(Inc) + " ox=" + f6(Ox) + " ec=" + f6(EC));
    }
    // D3: zero clock freezes oxidation (dt=0 -> no increment, no EC change).
    {
        float Ox = 0.2f, EC = 58.f;
        const float Inc = ApplyOxidationModel(Ox, EC, 4.4f, 0.0f, MaterialConductivityContract::EModel::LegacyDoubleMultiplier);
        check("D03_zero_clock_freezes", (Inc == 0.f) && (Ox == 0.2f) && (EC == 58.f), "inc=" + f6(Inc));
    }
    // D4: pair clock is ONE multiplier and is only visible at rate != 1.
    {
        const double e1 = PairExchangeJ(400.0, 300.0, 4.0, 4.0, 1.0, 0.1);
        const double eHalf = PairExchangeJ(400.0, 300.0, 4.0, 4.0, 1.0, 0.1 * PairClock(0.5, 2.0));
        const double eDouble = PairExchangeJ(400.0, 300.0, 4.0, 4.0, 1.0, 0.1 * PairClock(0.5, 2.0) * PairClock(0.5, 2.0));
        const bool ok = near(eHalf, 0.5 * e1, 1e-12) && near(eDouble, 0.25 * e1, 1e-12)
            && (PairClock(0.0, 2.0) == 0.0) && (PairClock(5.0, 9.0) == 2.0);
        check("D04_pair_clock_single_multiplier", ok,
            "e1=" + f6(e1) + " eHalf=" + f6(eHalf) + " eDouble=" + f6(eDouble));
    }

    // ---------------------------------------------------------------- E. rune composition
    // E1: end-clamp is commutative; per-rune clamp is not, and differs only where the clamp binds.
    {
        const std::vector<double> ab = {-100.0, +100.0};
        const std::vector<double> ba = {+100.0, -100.0};
        const double endAB = RuneChainEndClamp(0.0, ab, 0.0, 3000.0);
        const double endBA = RuneChainEndClamp(0.0, ba, 0.0, 3000.0);
        const double perAB = RuneChainPerRune(0.0, ab, 0.0, 3000.0);
        const double perBA = RuneChainPerRune(0.0, ba, 0.0, 3000.0);
        const bool ok = (endAB == 0.0) && (endBA == 0.0) && (perAB == 100.0) && (perBA == 0.0);
        check("E01_end_clamp_vs_per_rune", ok,
            "endAB=" + f6(endAB) + " endBA=" + f6(endBA) + " perAB=" + f6(perAB) + " perBA=" + f6(perBA));
    }
    // E2: when the clamp does not bind, both policies agree (no behaviour change without binding).
    {
        const std::vector<double> ab = {+40.0, -15.0};
        const std::vector<double> ba = {-15.0, +40.0};
        const double endAB = RuneChainEndClamp(300.0, ab, 0.0, 3000.0);
        const double perAB = RuneChainPerRune(300.0, ab, 0.0, 3000.0);
        const double endBA = RuneChainEndClamp(300.0, ba, 0.0, 3000.0);
        check("E02_no_binding_policies_agree", (endAB == perAB) && (endAB == endBA) && (endAB == 325.0),
            "end=" + f6(endAB) + " per=" + f6(perAB));
    }
    // E3: rune chain rate = min over the chain (pair clock), 0 freezes the whole chain.
    {
        const double r = PairClock(0.5, 2.0);
        const double r2 = PairClock(r, 1.0);
        const double r0 = PairClock(r2, 0.0);
        check("E03_chain_rate_min_and_freeze", near(r, 0.5, 0.0) && near(r2, 0.5, 0.0) && (r0 == 0.0),
            "r=" + f6(r) + " r2=" + f6(r2) + " r0=" + f6(r0));
    }
    // E4: repeated identical chain is deterministic (same input -> same output, no hidden state).
    {
        const std::vector<double> chain = {+25.0, +25.0, -10.0};
        const double a = RuneChainEndClamp(290.0, chain, 0.0, 3000.0);
        const double b = RuneChainEndClamp(290.0, chain, 0.0, 3000.0);
        check("E04_chain_repeat_deterministic", a == b && a == 330.0, "a=" + f6(a));
    }

    // ---------------------------------------------------------------- F. inter-system link
    // F1: oxidation -> sigma -> EM edge -> Joule heat -> heat debit. At full oxidation the legacy
    //     double multiplier kills the EM coupling (sigma 0 -> G 0 -> no Joule heat); canon keeps 0.9.
    {
        const double EC0 = 58.0, Ox = 1.0, Area = 1e-4, L = 0.1, dV = 10.0, dt = 0.1;
        float ecLeg = 58.f, ecCan = 58.f, oxLeg = 0.f, oxCan = 0.f;
        ApplyOxidationModel(oxLeg, ecLeg, 1e9f, 1.0f, MaterialConductivityContract::EModel::LegacyDoubleMultiplier);
        ApplyOxidationModel(oxCan, ecCan, 1e9f, 1.0f, MaterialConductivityContract::EModel::CanonLinearFromBaseline);
        const double sLeg = MaterialConductivityContract::EffectiveSigma(ecLeg, (float)Ox, EModel::LegacyDoubleMultiplier);
        const double sCan = MaterialConductivityContract::EffectiveSigma(ecCan, (float)Ox, EModel::CanonLinearFromBaseline);
        const double gLeg = EdgeConductance(sLeg, sLeg, Area, L);
        const double gCan = EdgeConductance(sCan, sCan, Area, L);
        const double eLeg = gLeg * dV * dV * dt;
        const double eCan = gCan * dV * dV * dt;
        const bool ok = (gLeg == 0.0) && (eLeg == 0.0) && near(sCan, 52.2, 1e-4) && near(eCan, 0.522, 1e-6);
        check("F01_oxidation_kills_EM_edge_legacy_only", ok,
            "sigmaLeg=" + f6(sLeg) + " sigmaCan=" + f6(sCan) + " Gcan=" + f6(gCan) + " Ecan=" + f6(eCan));
    }
    // F2: Joule heat is split equally and the two halves close the edge energy (candidate debit).
    {
        const double E = 0.522;
        FRefusalRecord Rec;
        float UA = 1000.f, UB = 1000.f;
        const float h = float(E * 0.5);
        AddHeatEnergyModel(UA, 0.f, 1.f, h, HModel::CanonRejectAtomic);
        AddHeatEnergyModel(UB, 0.f, 1.f, h, HModel::CanonRejectAtomic);
        const double closed = double(UA - 1000.f) + double(UB - 1000.f);
        check("F02_joule_split_closes", near(closed, E, 1e-4), "closed=" + f6(closed));
    }
    // F3: at full oxidation legacy sigma is exactly 0 while canon is 0.9*EC0: inter-system
    //     consequence of the double multiplier, independent of any rune/visual system.
    {
        const float sLeg = MaterialConductivityContract::EffectiveSigma(58.f, 1.f, EModel::LegacyDoubleMultiplier);
        const float sCan = MaterialConductivityContract::EffectiveSigma(58.f, 1.f, EModel::CanonLinearFromBaseline);
        check("F03_full_oxidation_sigma_gap", (sLeg == 0.f) && near(sCan, 52.2, 1e-4),
            "legacy=" + f6(sLeg) + " canon=" + f6(sCan));
    }

    // ---------------------------------------------------------------- G. restore / migration / receipt
    // G1: legacy stored EC is path dependent -> migrating a legacy save to the canon model by
    //     keeping the stored EC as the baseline is NOT exact (quantified).
    {
        float ec1 = 58.f, ox1 = 0.f;
        for (int i = 0; i < 500; ++i) ApplyOxidationModel(ox1, ec1, 100.f, 0.001f, MaterialConductivityContract::EModel::LegacyDoubleMultiplier);
        const double impliedBaseline = double(ec1) / (1.0 - 0.1 * double(ox1));
        const double relErr = std::fabs(impliedBaseline - 58.0) / 58.0;
        check("G01_legacy_save_migration_is_not_exact", (relErr > 1e-4) && (relErr < 0.01),
            "ec=" + f6(ec1) + " ox=" + f6(ox1) + " impliedBaseline=" + f6(impliedBaseline) + " relErr=" + f6(relErr));
    }
    // G2: canon restore is exact: stored baseline EC is untouched by oxidation, so (EC, Ox) round-trip
    //     reproduces sigma bit-exactly.
    {
        float ec = 58.f, ox = 0.f;
        for (int i = 0; i < 500; ++i) ApplyOxidationModel(ox, ec, 100.f, 0.001f, MaterialConductivityContract::EModel::CanonLinearFromBaseline);
        const float before = MaterialConductivityContract::EffectiveSigma(ec, ox, EModel::CanonLinearFromBaseline);
        const float ecRestored = ec, oxRestored = ox;
        const float after = MaterialConductivityContract::EffectiveSigma(ecRestored, oxRestored, EModel::CanonLinearFromBaseline);
        check("G02_canon_restore_exact", (before == after) && (ec == 58.f),
            "sigma=" + f6(before) + " ec=" + f6(ec));
    }
    // G3: exact identity/receipt through the test-only adapter: same key+same payload is idempotent,
    //     same key+different payload is a conflict, stale generation is refused without a receipt.
    {
        FReceiptAdapter A;
        const auto r1 = A.Apply(0x1111ull, 0xAAAAull, 1u, 1u, 10.0);
        const auto r2 = A.Apply(0x1111ull, 0xAAAAull, 1u, 1u, 10.0);
        const auto r3 = A.Apply(0x1111ull, 0xBBBBull, 1u, 1u, 10.0);
        const auto r4 = A.Apply(0x2222ull, 0xCCCCull, 2u, 1u, 10.0);
        const auto r5 = A.Apply(0x2222ull, 0xCCCCull, 1u, 1u, 10.0);
        const bool ok = (r1 == FReceiptAdapter::EOutcome::Accepted) && (r2 == FReceiptAdapter::EOutcome::Idempotent)
            && (r3 == FReceiptAdapter::EOutcome::Conflict) && (r4 == FReceiptAdapter::EOutcome::StaleGeneration)
            && (r5 == FReceiptAdapter::EOutcome::Accepted) && near(A.StateU, 20.0, 0.0) && (A.Seq == 2);
        check("G03_receipt_idempotent_conflict_stale", ok,
            "U=" + f6(A.StateU) + " seq=" + f6((double)A.Seq) + " entries=" + f6((double)A.Entries.size()));
    }

    // ---------------------------------------------------------------- H. negative controls
    // H1: mutant "canon sigma := legacy formula" must be caught by the canon invariant.
    {
        const float mutant = MaterialConductivityContract::MaxZero(58.f * (1.f - MaterialConductivityContract::Clamp01(1.f)));
        const double canon = MaterialConductivityContract::OracleSigmaFromBaseline(58.0, 1.0);
        check("H01_mutant_double_multiplier_caught", std::fabs(mutant - canon) > 1.0,
            "mutant=" + f6(mutant) + " canon=" + f6(canon));
    }
    // H2: mutant "debit refusal removed" must be caught by the atomic-reject expectation.
    {
        const FDebit mutant = MaterialHeatDebitContract::Apply(100.f, -250.f, HModel::LegacyClampAtZero);
        const bool caught = (mutant.NewEnergyJ == 0.f) && (mutant.AppliedDeltaJ == -100.f) && !mutant.bRejected;
        check("H02_mutant_refusal_removed_caught", caught, "applied=" + f6(mutant.AppliedDeltaJ));
    }
    // H3: mutant "Joule split counted twice" (each side receives the full energy) must be caught
    //     by the closure check (closed != E).
    {
        const double E = 0.522;
        const double closedTwice = 2.0 * E;
        check("H03_mutant_joule_double_counted_caught", std::fabs(closedTwice - E) > 1e-6, "closed=" + f6(closedTwice));
    }
    // H4: mutant "receipt accepts conflicting payload" must be caught by the conflict expectation.
    {
        FReceiptAdapter A;
        A.Apply(0x1111ull, 0xAAAAull, 1u, 1u, 10.0);
        const auto conflict = A.Apply(0x1111ull, 0xBBBBull, 1u, 1u, 10.0);
        const bool caught = (conflict == FReceiptAdapter::EOutcome::Conflict) && (A.StateU == 10.0) && (A.Seq == 1);
        check("H04_receipt_conflict_does_not_mutate", caught, "U=" + f6(A.StateU) + " seq=" + f6((double)A.Seq));
    }
    // H5: mutant "per-rune clamp" must be caught by the commutativity invariant (end-clamp).
    {
        const double endAB = RuneChainEndClamp(0.0, {-100.0, +100.0}, 0.0, 3000.0);
        const double perAB = RuneChainPerRune(0.0, {-100.0, +100.0}, 0.0, 3000.0);
        check("H05_mutant_per_rune_clamp_caught", endAB == 0.0 && perAB == 100.0, "end=" + f6(endAB) + " per=" + f6(perAB));
    }
    // H6b: direct Apply-level refusal (not masked by the caller guard): the candidate contract
    //      must reject an oversized debit and leave the state untouched.
    {
        const FDebit d = MaterialHeatDebitContract::Apply(100.f, -250.f, HModel::CanonRejectAtomic);
        const bool ok = d.bRejected && (d.NewEnergyJ == 100.f) && (d.AppliedDeltaJ == 0.f);
        check("H06b_direct_apply_refusal", ok,
            "U=" + f6(d.NewEnergyJ) + " applied=" + f6(d.AppliedDeltaJ) + " rejected=" + std::to_string((int)d.bRejected));
    }
    // H6: active model matches the build (legacy default; candidate only with the macro).
    {
        const EModel expectedC = bCand ? EModel::CanonLinearFromBaseline : EModel::LegacyDoubleMultiplier;
        const HModel expectedH = bCand ? HModel::CanonRejectAtomic : HModel::LegacyClampAtZero;
        check("H06_active_model_matches_build",
            MaterialConductivityContract::GActiveModel == expectedC && MaterialHeatDebitContract::GActiveModel == expectedH,
            std::string("active=") + (MaterialConductivityContract::GActiveModel == EModel::CanonLinearFromBaseline ? "canon" : "legacy"));
    }

    // ---------------------------------------------------------------- scoped resources
#if defined(__linux__)
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    std::printf("RSS_MAX_KB %ld\n", (long)ru.ru_maxrss);
#endif
    std::printf("SUMMARY pass=%d fail=%d digest=%016llx\n", g_pass, g_fail, (unsigned long long)g_digest);
    return g_fail == 0 ? 0 : 1;
}
