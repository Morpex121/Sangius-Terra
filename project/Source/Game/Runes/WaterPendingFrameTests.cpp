#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "World/SimLoadGovernor.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterPendingFrame,"Game.Water.Pending.FrameAccumulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterPendingFrame::RunTest(const FString&)
{
    TArray<double> Individual,Totals;
    for (int Instance=0;Instance<2;++Instance)
    {
        CreatureFightFixture::FWorld Fixture(Instance?TEXT("PendingB"):TEXT("PendingA"));
        auto* W=Fixture.Get();
        if (!W->HasBegunPlay()) W->GetWorldSettings()->NotifyBeginPlay();
        auto* Water=URuneShallowWaterSubsystem::Get(W);
        auto* Gov=W->GetSubsystem<USimLoadGovernorSubsystem>();
        if (!Water || !Gov) return false;
        auto& C=Water->SphCore();
        TestTrue(TEXT("new world clean"),C.LastCoarsen().CoveredVisits==0);
        WaterSph::FCore Base;
        for (int I=0;I<512;++I)
            Base.AddLatticeGrain(FVector::ZeroVector,FVector(I,0,0),2,WaterSph::ETier::LocalActive);
        Base.Params.ActiveCapLocal=511;
        for (int R=0;R<11;++R)
        {
            ++GFrameCounter;
            W->Tick(LEVELTICK_All,1.f/60.f);
            C=Base;
            const uint64 Frame=GFrameCounter;
            int Visits=0,Passes=0,Merges=0;
            double Index=0;
            const double Start=FPlatformTime::Seconds();
            for (int K=0;K<8;++K)
            {
                const double T=FPlatformTime::Seconds();
                C.EnforceCaps();
                Individual.Add(1.e6*(FPlatformTime::Seconds()-T));
                const auto S=C.LastCoarsen();
                Visits+=S.Visits; Passes+=S.Passes; Merges+=S.Merges;
                Index+=S.IndexUs;
            }
            const double Us=(FPlatformTime::Seconds()-Start)*1.e6;
            Totals.Add(Us);
            if (Frame!=GFrameCounter || Visits!=262144 || Passes!=8 || Merges!=0 || !C.LastCoarsen().Unresolved())
            {
                AddError(TEXT("wrong frame accounting")); return false;
            }
            if (!R)
                AddInfo(FString::Printf(TEXT("PP frame=%llu requests=8 visits=%d rounds/rebuilds=%d merges=%d indexUs=%.2f totalUs=%.2f"),Frame,Visits,Passes,Merges,Index,Us));
        }
        TestTrue(TEXT("current negative"),Gov->GetStatsString().Contains(TEXT("unresolved=1 pending=0")));
        auto& X=C.GetParticlesMutable();
        X[1].Vel=FVector::ZeroVector;
        X[1].EnergyJ=0;
        const FString Stats=Gov->GetStatsString();
        TestTrue(TEXT("no stale governor proof"),Stats.Contains(TEXT("unresolved=0")) && Stats.Contains(TEXT("searchStale=1")));
        C.EnforceCaps();
        TestTrue(TEXT("compatible after complete traversal"),C.CapsRespected() && C.LastCoarsen().Merges==1);
        C=Base;
        C.EnforceCaps();
    }
    for (auto* A:{&Individual,&Totals})
    {
        A->Sort();
        const int N=A->Num();
        AddInfo(FString::Printf(TEXT("PP %s n=%d medianUs=%.2f p95Us=%.2f maxUs=%.2f"),
            A==&Individual?TEXT("single"):TEXT("frame8"),N,((*A)[N/2-1]+(*A)[N/2])*.5,
            (*A)[(95*N+99)/100-1],A->Last()));
    }
    return true;
}
#endif
