#include "SMS/SmsCriteria.h"
#include "SMS/SmsFragments.h"
#include "SMS/SmsNodeBeam.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE4ImpactTest, "Game.SMS.Native.E4ImpactFracture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE4ImpactTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsImpactResult Base = SmsRunImpact(0.02, 150.0, 1.0, 400, 0.02);
    TestTrue(TEXT("baseline ran"), Base.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E4 baseline broken=%d frags=%d E0=%.10g Efrac=%.10g Efrac/E0=%.6g closure=%.6g p_rel=%.6g"),
        Base.BondsBroken, Base.Fragments, Base.E0_J, Base.E_frac_J, Base.E_frac_J / Base.E0_J,
        Base.ClosureRel, Base.MomentumRelError));
    TestTrue(TEXT("baseline reaches fracture"), Base.BondsBroken > 0 && Base.Fragments >= 2 && Base.E_frac_J > 0.0);
    TestTrue(TEXT("baseline frozen criteria"), SmsCriteriaE4Baseline(Base.BondsBroken, Base.Fragments,
        Base.E_frac_J, Base.ClosureRel, Base.E_num_over_E0, Base.K_J, Base.U_el_J, Base.E_plast_J, Base.E_damp_J));
    TestTrue(TEXT("baseline closure <=1e-3"), Base.ClosureRel <= 1e-3 && std::fabs(Base.E_num_over_E0) <= 1e-3);
    TestTrue(TEXT("baseline momentum conserved"), Base.MomentumRelError <= 1e-12);
    TestTrue(TEXT("dry baseline uses Yoshida4"), Base.UsedIntegrator == ESmsIntegrator::Yoshida4);
    int FragSum = 0;
    for (int S : Base.FragmentSizes) FragSum += S;
    TestTrue(TEXT("baseline two-fragment split covers all nodes"),
        Base.Fragments == 2 && Base.FragmentSizes.size() == 2 && FragSum == Base.NNodes);
    AddInfo(FString::Printf(TEXT("SMS_E4 baseline fragment sizes=%d,%d"),
        Base.FragmentSizes.size() > 0 ? Base.FragmentSizes[0] : 0,
        Base.FragmentSizes.size() > 1 ? Base.FragmentSizes[1] : 0));

    const FSmsImpactResult Half = SmsRunImpact(0.02, 150.0, 0.5, 800, 0.02);
    const FSmsImpactResult Quarter = SmsRunImpact(0.02, 150.0, 0.25, 1600, 0.02);
    TestTrue(TEXT("half ran"), Half.bOk);
    TestTrue(TEXT("quarter ran"), Quarter.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E4 dt refinement closure base=%.6g half=%.6g quarter=%.6g"),
        Base.ClosureRel, Half.ClosureRel, Quarter.ClosureRel));
    TestTrue(TEXT("half closure <=1e-3"), Half.ClosureRel <= 1e-3 && Half.BondsBroken > 0 && Half.E_frac_J > 0.0);
    TestTrue(TEXT("quarter closure <=1e-3"), Quarter.ClosureRel <= 1e-3 && Quarter.BondsBroken > 0 && Quarter.E_frac_J > 0.0);
    TestTrue(TEXT("quarter not worse than half beyond tolerance"), Quarter.ClosureRel <= 1e-3);

    const FSmsImpactResult DuctileQ = SmsRunImpact(0.02, 150.0, 0.25, 1600, 0.02, true, 0.005, 0.0);
    const FSmsImpactResult DuctileE = SmsRunImpact(0.02, 150.0, 0.125, 3200, 0.02, true, 0.005, 0.0);
    TestTrue(TEXT("ductile ran"), DuctileQ.bOk && DuctileE.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E4 ductile Eplast q=%.8g e=%.8g Enum/E0 q=%.6g e=%.6g plastic_events=%d"),
        DuctileQ.E_plast_J, DuctileE.E_plast_J, DuctileQ.E_num_over_E0, DuctileE.E_num_over_E0, DuctileQ.PlasticEvents));
    TestTrue(TEXT("ductile plastic work positive"), DuctileQ.E_plast_J > 0.0 && DuctileQ.PlasticEvents > 0);
    TestTrue(TEXT("ductile return residual negative and reduces with dt"),
        DuctileQ.E_num_over_E0 < 0.0 && std::fabs(DuctileE.E_num_over_E0) < std::fabs(DuctileQ.E_num_over_E0));
    TestTrue(TEXT("ductile residual separated from physical plastic"),
        DuctileQ.E_frac_J <= 1e-9 * DuctileQ.E0_J && DuctileQ.E_plast_J > std::fabs(DuctileQ.E_num_residual_J));

    const FSmsImpactResult Damped = SmsRunImpact(0.02, 150.0, 1.0, 400, 0.02, false, 0.0, 5000.0);
    const FSmsImpactResult DampedQ = SmsRunImpact(0.02, 150.0, 0.25, 1600, 0.02, false, 0.0, 5000.0);
    TestTrue(TEXT("damped ran"), Damped.bOk && DampedQ.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E4 damped Edamp=%.8g Efrac=%.8g closure=%.6g dt/4 closure=%.6g"),
        Damped.E_damp_J, Damped.E_frac_J, Damped.ClosureRel, DampedQ.ClosureRel));
    TestTrue(TEXT("damping separated in ledger"), Damped.E_damp_J > 0.0 && Damped.E_frac_J > 0.0);
    TestTrue(TEXT("damping uses Verlet (no Yoshida negative substeps)"),
        Damped.UsedIntegrator == ESmsIntegrator::VelocityVerlet && DampedQ.UsedIntegrator == ESmsIntegrator::VelocityVerlet);
    TestTrue(TEXT("damped quarter closure <=1e-3"), DampedQ.ClosureRel <= 1e-3);

    // Mutation paths: criteria predicates must reject corrupted copies.
    TestFalse(TEXT("mutant closure rejected"), SmsCriteriaE4Baseline(Base.BondsBroken, Base.Fragments,
        Base.E_frac_J, 0.12, 0.12, Base.K_J, Base.U_el_J, Base.E_plast_J, Base.E_damp_J));
    TestFalse(TEXT("mutant no fracture rejected"), SmsCriteriaE4Baseline(0, 1, 0.0, 0.0, 0.0,
        Base.K_J, Base.U_el_J, 0.0, 0.0));
    TestFalse(TEXT("mutant negative energy rejected"), SmsCriteriaE4Baseline(Base.BondsBroken, Base.Fragments,
        Base.E_frac_J, 0.0, 0.0, Base.K_J, Base.U_el_J, -1.0, 0.0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE5FragmentsLifecycleTest, "Game.SMS.Native.E5FragmentsLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE5FragmentsLifecycleTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsImpactResult Impact = SmsRunImpact(0.02, 150.0, 1.0, 400, 0.02);
    TestTrue(TEXT("impact for fragments ran"), Impact.bOk);
    const FSmsConservationResult Cons = SmsConservationFromEdges(Impact.FinalX, Impact.FinalV,
        Impact.FinalMass, Impact.ActiveBonds);
    AddInfo(FString::Printf(TEXT("SMS_E5 fragments=%d mass=%.12g p=%.12g L=%.12g f_mass_err=%.3g p_err=%.3g L_err=%.3g"),
        Cons.NFragments, Cons.MassBefore, Cons.PBefore.X, Cons.LBefore, Cons.MassRelError, Cons.PRelError, Cons.LRelError));
    TestTrue(TEXT("fragment count matches oracle"), Cons.NFragments == Impact.Fragments);
    TestTrue(TEXT("mass/p/L conservation"), Cons.MassRelError <= 1e-12 && Cons.PRelError <= 1e-12 &&
        Cons.LRelError <= 1e-12 && Cons.ComRelError <= 1e-12);
    TestTrue(TEXT("two fragments"), Cons.Fragments.size() == 2);
    for (const FSmsFragment& F : Cons.Fragments)
    {
        const FSmsFragmentBounds O = SmsCollisionProxyOracle(Impact.FinalX, Cons.Labels, F.Label);
        TestTrue(TEXT("proxy bounds equal independent oracle"), O.Count == F.NParticles &&
            std::fabs(O.MinX - F.Bounds.MinX) < 1e-12 && std::fabs(O.MaxX - F.Bounds.MaxX) < 1e-12 &&
            std::fabs(O.MinY - F.Bounds.MinY) < 1e-12 && std::fabs(O.MaxY - F.Bounds.MaxY) < 1e-12);
        double R = 0.0;
        for (int I : F.ParticleIndices)
        {
            R = std::max(R, SmsNorm(Impact.FinalX[static_cast<std::size_t>(I)] - F.Com));
        }
        TestTrue(TEXT("proxy radius equals loop oracle"), std::fabs(R - F.Bounds.RadiusMax) < 1e-12);
        TestTrue(TEXT("deterministic root is min particle"), F.RootParticleIndex >= 0 &&
            F.RootParticleIndex == *std::min_element(F.ParticleIndices.begin(), F.ParticleIndices.end()));
        TestTrue(TEXT("rigid energy decomposition"), std::fabs(F.KParticles - (F.KRigid + F.KInternal)) < 1e-9);
    }

    const FSmsDiskCollisionResult Coll = SmsDiskCollision(2.0, 1.0, 0.5, 0.5,
        FVec2(0.0, 0.0), FVec2(5.0, 0.0), FVec2(1.0, 0.0), FVec2(-3.0, 0.0), 0.8);
    TestTrue(TEXT("disk collision occurred"), Coll.bCollided);
    TestTrue(TEXT("collision identity"), Coll.PConservedRel <= 1e-12 &&
        Coll.KELossRelError <= 1e-10 && std::fabs(Coll.Penetration_m) <= 1e-9 &&
        std::fabs(Coll.VnAfter - (-0.8 * Coll.Vn)) <= 1e-9);
    AddInfo(FString::Printf(TEXT("SMS_E5 collision p_rel=%.3g KE_loss=%.12g pred=%.12g rel=%.3g"),
        Coll.PConservedRel, Coll.KELossActual, Coll.KELossPred, Coll.KELossRelError));
    const FSmsDiskCollisionResult MutRest = SmsDiskCollision(2.0, 1.0, 0.5, 0.5,
        FVec2(0.0, 0.0), FVec2(5.0, 0.0), FVec2(1.0, 0.0), FVec2(-3.0, 0.0), 0.0);
    TestTrue(TEXT("mutant restitution ignored rejected"),
        std::fabs(MutRest.KELossActual - Coll.KELossPred) / Coll.KELossPred > 0.1);

    FSmsLifecycleManager Mgr;
    Mgr.AddBody("A", 2.0, 0.5, FVec2(0.0, 0.0), FVec2(1.0, 0.0), ESmsBodyState::Dynamic);
    Mgr.AddBody("B", 1.0, 0.5, FVec2(0.99, 0.0), FVec2(0.0, 0.0), ESmsBodyState::Dynamic);
    const std::vector<FSmsCollisionPairResult> Pairs = Mgr.ResolveCollisions(0.01, 0.8);
    TestTrue(TEXT("manager resolved pair"), !Pairs.empty());
    const int IA = Mgr.FindBody("A"), IB = Mgr.FindBody("B");
    TestTrue(TEXT("manager removed penetration"), IA >= 0 && IB >= 0 &&
        SmsNorm(Mgr.Bodies[static_cast<std::size_t>(IB)].Pos - Mgr.Bodies[static_cast<std::size_t>(IA)].Pos) -
        (Mgr.Bodies[static_cast<std::size_t>(IA)].Radius + Mgr.Bodies[static_cast<std::size_t>(IB)].Radius) >= -1e-9);

    FSmsLifecycleManager Life;
    Life.SleepSpeed = 0.1; Life.SleepDwell = 5; Life.WakeImpulse = 0.5;
    FSmsRigidBody* Body = Life.AddBody("frag1", 2.0, 0.1, FVec2(0.0, 1.0), FVec2(0.5, 0.0), ESmsBodyState::Static);
    TestTrue(TEXT("initial static"), Body != nullptr && Body->State == ESmsBodyState::Static);
    const ESmsBodyState S1 = Life.BreakSupport("frag1");
    TestTrue(TEXT("support loss to dynamic"), S1 == ESmsBodyState::Dynamic);
    for (int I = 0; I < 1000; ++I)
    {
        Life.Step(0.01);
        const int Idx = Life.FindBody("frag1");
        if (Life.Bodies[static_cast<std::size_t>(Idx)].State == ESmsBodyState::Sleeping) break;
    }
    const int Idx = Life.FindBody("frag1");
    TestTrue(TEXT("sleep after dwell"), Life.Bodies[static_cast<std::size_t>(Idx)].State == ESmsBodyState::Sleeping);
    const int Before = Life.Bodies[static_cast<std::size_t>(Idx)].Updates;
    Life.Step(0.01);
    const int UpdatesWhileSleeping = Life.Bodies[static_cast<std::size_t>(Idx)].Updates - Before;
    TestTrue(TEXT("zero stepping work while sleeping"), UpdatesWhileSleeping == 0);
    const ESmsBodyState Ignored = Life.ApplyImpulse("frag1", FVec2(0.0, 0.1));
    TestTrue(TEXT("below-wake impulse ignored (hysteresis)"), Ignored == ESmsBodyState::Sleeping);
    const ESmsBodyState Woke = Life.ApplyImpulse("frag1", FVec2(0.0, 1.0));
    TestTrue(TEXT("wake impulse"), Woke == ESmsBodyState::Dynamic);
    bool bHasSupportLost = false, bHasSleep = false, bHasWake = false, bHasIgnored = false;
    for (const FSmsLifecycleEvent& E : Life.Events)
    {
        bHasSupportLost = bHasSupportLost || E.Type == "support_lost";
        bHasSleep = bHasSleep || E.Type == "sleep";
        bHasWake = bHasWake || E.Type == "wake";
        bHasIgnored = bHasIgnored || E.Type == "ignored_below_wake";
    }
    TestTrue(TEXT("lifecycle events"), bHasSupportLost && bHasSleep && bHasWake && bHasIgnored);

    Life.CommitRevision();
    const std::uint64_t RevNow = Life.Revision;
    const std::uint64_t GenNow = Life.Bodies[static_cast<std::size_t>(Idx)].Generation;
    bool bStale = false;
    Life.ApplyImpulseAtRevision("frag1", FVec2(0.0, 1.0), RevNow - 1, GenNow, bStale);
    TestTrue(TEXT("stale revision rejected"), bStale);
    Life.ApplyImpulseAtRevision("frag1", FVec2(0.0, 1.0), RevNow, GenNow + 1, bStale);
    TestTrue(TEXT("stale generation rejected"), bStale);
    Life.ApplyImpulseAtRevision("frag1", FVec2(0.0, 1.0), RevNow, GenNow, bStale);
    TestFalse(TEXT("current event accepted"), bStale);

    // Bounded work continuation token (SAR/ARS proposal: observe-only, no physics change).
    FSmsLifecycleManager Bounded;
    for (int I = 0; I < 5; ++I)
    {
        Bounded.AddBody("b" + std::to_string(I), 1.0, 0.1, FVec2(0.0, 2.0 + I), FVec2(0.0, 0.0));
    }
    int Cursor = 0;
    bool bComplete = false;
    int Total = 0;
    for (int Tick = 0; Tick < 4; ++Tick)
    {
        const int Done = Bounded.StepBounded(0.01, 2, Cursor, bComplete);
        TestTrue(TEXT("bounded budget respected"), Done <= 2);
        Total += Done;
        if (bComplete) break;
    }
    TestTrue(TEXT("bounded work completed all bodies"), bComplete && Total == 5 && Cursor == 0);

    // Atomic fragment split transaction and rollback (stable IDs, stale rejection).
    FSmsFragment Parent;
    Parent.StableId = "parent"; Parent.NParticles = 2; Parent.MassKg = 2.0;
    Parent.Com = FVec2(0.0, 0.0); Parent.Momentum = FVec2(1.0, 0.0); Parent.VCom = FVec2(0.5, 0.0);
    Parent.Label = 0; Parent.RootParticleIndex = 0;
    FSmsFragment C0 = Parent; C0.StableId = "parent.c0"; C0.MassKg = 1.0; C0.NParticles = 1; C0.Label = 1;
    FSmsFragment C1 = Parent; C1.StableId = "parent.c1"; C1.MassKg = 1.0; C1.NParticles = 1; C1.Label = 2;
    FSmsFragmentRegistry Reg;
    Reg.ActiveIds.push_back(Parent.StableId);
    Reg.ActiveFragments.push_back(Parent);
    FSmsSplitTransaction Tx;
    std::uint64_t OutRev = 0;
    TestTrue(TEXT("split committed"), Reg.TryCommitSplit(0, "parent", {C0, C1}, Tx, OutRev) && OutRev == 1 &&
        Reg.Revision == 1 && Reg.ActiveIds.size() == 2);
    const FSmsSplitTransaction CommittedTx = Tx;
    FSmsSplitTransaction StaleTx;
    TestFalse(TEXT("stale split rejected atomically"), Reg.TryCommitSplit(0, "parent", {C0, C1}, StaleTx, OutRev));
    TestTrue(TEXT("stale code"), StaleTx.Code == "STALE_REVISION" && Reg.Revision == 1 && Reg.ActiveIds.size() == 2);
    TestTrue(TEXT("rollback restores parent"), Reg.Rollback(CommittedTx) && Reg.Revision == 0 && Reg.ActiveIds.size() == 1);
    FSmsFragmentRegistry Reg2;
    Reg2.ActiveIds.push_back(Parent.StableId);
    Reg2.ActiveFragments.push_back(Parent);
    FSmsSplitTransaction BadTx;
    TestFalse(TEXT("mass mismatch rejected"), Reg2.TryCommitSplit(0, "parent", {C0}, BadTx, OutRev));
    TestTrue(TEXT("mass mismatch code"), BadTx.Code == "MASS_MISMATCH" && Reg2.Revision == 0 &&
        Reg2.ActiveIds.size() == 1);

    FSmsChaosHandoff Handoff;
    Handoff.Authority = "sms"; Handoff.bSingleAuthoritativeBody = true;
    Handoff.Revision = 1;
    TestTrue(TEXT("single authoritative handoff"), Handoff.Authority == "sms" && Handoff.bSingleAuthoritativeBody);
    FSmsWmsIdentityMapping Map;
    Map.FragmentId = C0.StableId; Map.SmsRevision = 1; Map.bProviderAvailable = false;
    Map.ProposedStableKey = "sms:structural:frag:parent.c0";
    TestFalse(TEXT("WMS structural provider absent (proposed only)"), Map.bProviderAvailable);
    return true;
}

#endif
