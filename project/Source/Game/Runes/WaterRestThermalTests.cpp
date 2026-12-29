#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runes/WaterSphCore.h"
#include "Materials/MaterialProfile.h"

namespace WaterRestTest
{
    // One liquid, fixed cp, sensible enthalpy relative to 290 K. No ledger input.
    constexpr double Cp = 4217.;
    constexpr double ReferenceK = 290.;
    struct FBalance
    {
        double Mass = 0., Heat = 0., Kinetic = 0.;
        FVector Momentum = FVector::ZeroVector;
        explicit FBalance(const WaterSph::FCore& Core)
        {
            const auto& V = Core.GetVolume();
            Mass = V.MassKg;
            Heat = V.MassKg * Cp * (V.TemperatureK - ReferenceK);
            for (const auto& P : Core.GetParticles())
            {
                Mass += P.MassKg;
                Heat += double(P.MassKg) * Cp * (P.TemperatureK - ReferenceK);
                Momentum += P.Vel * P.MassKg;
                Kinetic += 0.5e-4 * P.MassKg * P.Vel.SizeSquared();
            }
        }
    };
    static void Settle(WaterSph::FCore& Core)
    {
        for (int32 I=0; I<Core.Params.SleepFramesRequired+Core.Params.SleepCooldownFrames; ++I)
            Core.StepSleep(Core.Params.FixedDtS);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterRestThermalTest,"Game.Water.RestThermal.Continuity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterRestThermalTest::RunTest(const FString&)
{
    using namespace WaterRestTest;
    TestEqual(TEXT("catalog liquid cp"), double(MakeWaterProfile().SpecificHeatLiquid_JkgK), Cp, 1.e-6);
    WaterSph::FCore C;
    WaterSph::FVolume V;
    V.MassKg = .016;
    V.TemperatureK = 290.f;
    C.SetVolume(V);
    C.AddLatticeGrain(FVector::ZeroVector, FVector(.3,-.4,0.), 2.f, WaterSph::ETier::LocalActive);
    C.GetParticlesMutable()[0].TemperatureK = 320.f;
    const double HotMass = double(.008f);
    const double ExpectedJ = HotMass * Cp * 30.;
    const double ExpectedKg = .016 + HotMass;
    const FBalance Before(C);
    TestEqual(TEXT("initial mass"),Before.Mass,ExpectedKg,1.e-9);
    TestEqual(TEXT("initial heat"),Before.Heat,ExpectedJ,1.e-6);
    TestTrue(TEXT("incoming vector momentum"), Before.Momentum.Equals(FVector(.0024,-.0032,0),1.e-9));
    TestEqual(TEXT("incoming KE"),Before.Kinetic,1.e-7,1.e-12);
    Settle(C);
    const FBalance Rest(C);
    TestEqual(TEXT("sole owner is REST"),C.ParticleCount(),0);
    TestEqual(TEXT("REST mass"),Rest.Mass,ExpectedKg,1.e-9);
    TestEqual(TEXT("REST heat"),Rest.Heat,ExpectedJ,1.e-6);
    TestEqual(TEXT("mixed T"),double(C.GetVolume().TemperatureK),300.,1.e-6);
    TestTrue(TEXT("hydrostatic sink"),Rest.Momentum.IsZero() && Rest.Kinetic==0.);
    if (!TestEqual(TEXT("one partial wake"),C.WakeFromVolume(FVector::ZeroVector,10.f,1),1)) return false;
    const FBalance Awake(C);
    TestEqual(TEXT("awake heat including residual REST"),Awake.Heat,ExpectedJ,1.e-6);
    TestEqual(TEXT("awake T"),double(C.GetParticles()[0].TemperatureK),300.,1.e-6);
    TestTrue(TEXT("wake adds no motion"),Awake.Momentum.IsZero() && Awake.Kinetic==0.);
    TestEqual(TEXT("sleep kinetic exit"),double(C.Ledger()[0].DeltaEnergyJ),Before.Kinetic,1.e-12);
    TestEqual(TEXT("ordinary wake has no latent transfer"),C.Ledger().Last().EnthalpyJ,0.,1.e-6);
    AddInfo(FString::Printf(TEXT("REST1 first m=%.12g heatJ=%.12g/%.12g/%.12g p=%s KE=%.12g->%.12g latent=%.12g"),
        ExpectedKg,Before.Heat,Rest.Heat,Awake.Heat,*Before.Momentum.ToString(),Before.Kinetic,Awake.Kinetic,C.Ledger().Last().EnthalpyJ));
    double MaxDM=0., MaxDQ=0.;
    for (int32 I=0; I<4096; ++I)
    {
        Settle(C);
        if (C.ParticleCount()!=0) { AddError(TEXT("residual active grain")); return false; }
        const FBalance Sleeping(C);
        if (C.WakeFromVolume(FVector::ZeroVector,10.f,1)!=1) { AddError(TEXT("lost wake")); return false; }
        const FBalance Waking(C);
        MaxDM = FMath::Max3(MaxDM,FMath::Abs(Sleeping.Mass-ExpectedKg),FMath::Abs(Waking.Mass-ExpectedKg));
        MaxDQ = FMath::Max3(MaxDQ,FMath::Abs(Sleeping.Heat-ExpectedJ),FMath::Abs(Waking.Heat-ExpectedJ));
    }
    AddInfo(FString::Printf(TEXT("REST1 cycles=4096 maxDMkg=%.12g maxDQJ=%.12g"),MaxDM,MaxDQ));
    TestTrue(TEXT("cycle mass bound"),MaxDM<=1.e-6);
    TestTrue(TEXT("cycle energy bound"),MaxDQ<=1.e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterRestPhaseTest,"Game.Water.RestThermal.Latent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterRestPhaseTest::RunTest(const FString&)
{
    // Isothermal transition at Tm. External phase owner removes/restores mL.
    // Choose a 5 cm lattice cell so mass is exactly representable in float.
    WaterSph::FCore C;
    C.Params.GrainRadiusNearCm = 5.f;
    WaterSph::FVolume V;
    V.MassKg = 0.;
    V.TemperatureK = MakeWaterProfile().MeltingPoint_K;
    C.SetVolume(V);
    C.AddLatticeGrain(FVector::ZeroVector,FVector::ZeroVector,5.f,WaterSph::ETier::LocalActive);
    constexpr double L = 350016.;
    constexpr double Expected = .125 * L;
    const auto Enthalpy = [&C]()
    {
        // Reference h(ice,Tm)=0, h(liquid,Tm)=L. Read phase and mass from state.
        double H = C.GetVolume().bFrozen ? 0. : C.GetVolume().MassKg*350016.;
        for (const auto& P : C.GetParticles()) H += P.MassKg*350016.;
        return H;
    };
    TestEqual(TEXT("liquid enthalpy"),Enthalpy(),Expected,1.e-6);
    V.bFrozen = true;
    C.SetVolume(V);
    WaterRestTest::Settle(C);
    TestEqual(TEXT("ice mass"),C.GetVolume().MassKg,.125,1.e-9);
    TestEqual(TEXT("ice enthalpy"),Enthalpy(),0.,1.e-6);
    TestEqual(TEXT("latent to phase owner"),C.Ledger().Last().EnthalpyJ,Expected,1.e-6);
    V=C.GetVolume();
    V.bFrozen=false;
    C.SetVolume(V);
    if (!TestEqual(TEXT("one thaw"),C.WakeFromVolume(FVector::ZeroVector,10.f,1),1)) return false;
    TestEqual(TEXT("thawed enthalpy"),Enthalpy(),Expected,1.e-6);
    TestEqual(TEXT("thawed Tm"),double(C.GetParticles()[0].TemperatureK),double(V.TemperatureK),1.e-6);
    TestEqual(TEXT("latent from phase owner"),C.Ledger().Last().EnthalpyJ,-Expected,1.e-6);
    AddInfo(FString::Printf(TEXT("REST1 phase m=0.125 hJ=%.1f/0/%.1f latentJ=%.1f/%.1f"),Expected,Enthalpy(),C.Ledger()[0].EnthalpyJ,C.Ledger().Last().EnthalpyJ));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterRestFrontTest,"Game.Water.RestThermal.Front",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterRestFrontTest::RunTest(const FString&)
{
    using namespace WaterRestTest;
    WaterSph::FCore Core;
    WaterSph::FVolume V;
    V.MassKg = .016;
    V.TemperatureK = 290.;
    V.bWellMixed = false;
    Core.SetVolume(V);
    Core.AddLatticeGrain(FVector::ZeroVector,FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive);
    Core.GetParticlesMutable()[0].TemperatureK = 320.;
    const FBalance Before(Core);
    Settle(Core);
    TestEqual(TEXT("spatial gradient retained"), Core.ParticleCount(),1);
    TestTrue(TEXT("no receipt for deferred sleep"),Core.Ledger().IsEmpty());
    TestEqual(TEXT("unmixed heat"),FBalance(Core).Heat,Before.Heat,1.e-6);
    TestEqual(TEXT("unmixed volume unchanged"),Core.GetVolume().TemperatureK,290.,1.e-6);
    if (!Core.ParticleCount()) return false;
    V.bWellMixed = true;
    Core.SetVolume(V);
    for (double K : {double(MakeWaterProfile().MeltingPoint_K),double(MakeWaterProfile().BoilingPoint_K)})
    {
        Core.GetParticlesMutable()[0].TemperatureK = K;
        Settle(Core);
        if (!TestEqual(TEXT("phase boundary stays active"),Core.ParticleCount(),1)) return false;
    }
    Core.GetParticlesMutable()[0].TemperatureK = 290.;
    Settle(Core);
    TestEqual(TEXT("eligible after front resolves"),Core.ParticleCount(),0);
    {
        WaterSph::FCore Lake;
        auto Rest=V;
        Rest.bWellMixed=false;
        Rest.TemperatureK=290.;
        Lake.SetVolume(Rest);
        for(int32 I=0;I<2;++I)
            Lake.AddLatticeGrain(FVector(I*20.,0.,0.),FVector::ZeroVector,2.f,WaterSph::ETier::LocalActive);
        Lake.GetParticlesMutable()[1].TemperatureK=320.;
        const double BeforeKg=Lake.GetVolume().MassKg;
        const double ShareKg=Lake.GetParticles()[0].MassKg;
        Rest.TemperatureK=295.;
        Lake.SetLakeBulk(Rest);
        TestTrue(TEXT("bulk temperature follows owner"),Lake.GetParticles()[0].TemperatureK==295.);
        TestTrue(TEXT("distinct front retained"),Lake.GetParticles()[1].TemperatureK==320.);
        Settle(Lake);
        TestTrue(TEXT("only the uniform grain returns"),Lake.ParticleCount()==1 &&
            Lake.GetParticles()[0].TemperatureK==320. && Lake.GetVolume().MassKg==BeforeKg+ShareKg);
    }
    TestEqual(TEXT("returned once"),Core.Ledger().Num(),1);

    // Empty reservoir, two active portions. Cold and hot in both insertion orders.
    for (int32 Order=0; Order<2; ++Order)
    {
        WaterSph::FCore Pair;
        V.MassKg=0.;
        Pair.SetVolume(V);
        for (int32 I=0; I<2; ++I)
        {
            const bool Warm=I==Order;
            Pair.AddLatticeGrain(FVector(I*3.,0.,0.),FVector::ZeroVector,Warm ? 2.f : 3.f,WaterSph::ETier::LocalActive);
            Pair.GetParticlesMutable().Last().TemperatureK=Warm ? 325. : 284.;
        }
        const FBalance Start(Pair);
        Settle(Pair);
        TestEqual(TEXT("both portions slept"),Pair.ParticleCount(),0);
        const FBalance Mixed(Pair);
        TestEqual(TEXT("two active heat"),Mixed.Heat,Start.Heat,1.e-6);
        TestEqual(TEXT("two active mass"),Mixed.Mass,Start.Mass,1.e-9);
        TestEqual(TEXT("full wake incl remainder"),Pair.WakeFromVolume(FVector::ZeroVector,10.f,8),5);
        const FBalance Full(Pair);
        TestTrue(TEXT("nonnegative residual"),Pair.GetVolume().MassKg>=0.);
        TestEqual(TEXT("full wake heat"),Full.Heat,Start.Heat,1.e-6);
        TestEqual(TEXT("full wake mass"),Full.Mass,Start.Mass,1.e-9);
        TestEqual(TEXT("no false thaw event"),Pair.GetVfxStats().ThawEvents,0);
        AddInfo(FString::Printf(TEXT("REST1 two-active order=%d T=%.10f Q=%.10f/%.10f/%.10f"),Order,Pair.GetVolume().TemperatureK,Start.Heat,Mixed.Heat,Full.Heat));
    }
    return true;
}
#endif
