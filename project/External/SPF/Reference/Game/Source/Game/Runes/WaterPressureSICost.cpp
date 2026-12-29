#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSiCost,"Game.Water.PressureSI.TickCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterSiCost::RunTest(const FString&)
{
    for (int N:{128,512})
    {
        CreatureFightFixture::FWorld Fixture(N==128?TEXT("SI128"):TEXT("SI512"));
        auto* W=Fixture.Get();
        if (!W->HasBegunPlay()) W->GetWorldSettings()->NotifyBeginPlay();
        auto* Bridge=URuneShallowWaterSubsystem::Get(W);
        if (!Bridge) return false;
        auto& C=Bridge->SphCore();
        WaterSph::FCore Base;
        Base.bProbeWorldStep=true;
        Base.SetBoundary(FBox(FVector(-100,-100,-50),FVector(100,100,100)));
        for (int I=0;I<N;++I)
            Base.AddLatticeGrain(FVector(2*(I%8),2*((I/8)%8),2*(I/64)),FVector::ZeroVector,2,WaterSph::ETier::LocalActive);
        for (int Steps:{1,4})
        {
            TArray<double> Time;
            for (int I=0;I<6;++I)
            {
                C=Base;
                C.Probe.Timed=I==0;
                C.Probe.Count=I==0;
                ++GFrameCounter;
                W->Tick(LEVELTICK_All,Steps/60.f);
                const auto& A=C.Work();
                const auto& P=C.Probe;
                if (!TestEqual(TEXT("world fixed steps"),int(A.Steps),Steps)) return false;
                if (I==0)
                {
                    TestTrue(TEXT("real interactions"),P.Hits>0);
                    AddInfo(FString::Printf(TEXT("SI1 profile N=%d steps=%d sub=%lld hits=%lld us density=%.2f pressure=%.2f viscosity=%.2f build=%.2f integration=%.2f boundary=%.2f sleep=%.2f"),
                        N,Steps,A.Substeps,P.Hits,1.e6*A.DensitySec,1.e6*P.Pressure,1.e6*P.Viscosity,
                        1.e6*P.Build,1.e6*P.Integration,1.e6*A.BoundarySec,1.e6*A.SleepSec));
                }
                else Time.Add(1.e6*A.StepSec);
            }
            Time.Sort();
            AddInfo(FString::Printf(TEXT("SI1 cost N=%d steps=%d medianUs=%.2f maxUs=%.2f"),N,Steps,Time[2],Time.Last()));
        }
    }
    return true;
}
#endif
