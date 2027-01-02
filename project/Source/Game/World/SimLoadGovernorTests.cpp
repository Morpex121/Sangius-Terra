// SIM-LOAD-C gates: the budget governor (World/SimLoadGovernor.h). Frames are fed
// virtually (FeedFrameMs) so no real frame times are pinned; the water side is
// exercised through the facade's public API only.
// Unity discipline: SimLoadGov* helpers, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "World/SimLoadGovernor.h"
#include "Runes/WaterBudgetFixture.h"
#include "World/WorldRulesData.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace SimLoadGov
{
    bool BeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    USimLoadGovernorSubsystem* Gov(UWorld* World)
    {
        return World ? World->GetSubsystem<USimLoadGovernorSubsystem>() : nullptr;
    }

    void FeedFrames(USimLoadGovernorSubsystem* InGov, int32 NumFrames, float FrameMs)
    {
        for (int32 i = 0; i < NumFrames; ++i) { InGov->FeedFrameMs(FrameMs); }
    }

    uint64 HashLevels(const TArray<int32>& Levels)
    {
        uint64 Hash = 1469598103934665603ull; // FNV-1a 64 offset basis
        for (const int32 Level : Levels)
        {
            Hash ^= static_cast<uint64>(static_cast<uint32>(Level));
            Hash *= 1099511628211ull;
        }
        return Hash;
    }

    double SumParticleMassKg(const WaterSph::FCore& Core)
    {
        double Sum = 0.0;
        for (const WaterSph::FParticle& Particle : Core.GetParticles())
        {
            Sum += static_cast<double>(Particle.MassKg);
        }
        return Sum;
    }

    // Real Chaos body (same path as StTerrainLakeVolumeTests): a registered movable
    // mesh with a valid physics body, so IsSimulatingPhysics() reports true.
    AActor* SpawnSimulatingBody(UWorld* World, const FVector& Location)
    {
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        if (!World || !Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Mesh->SetCollisionResponseToAllChannels(ECR_Block);
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Location);
        Mesh->SetSimulatePhysics(true);
        return Actor;
    }

    // Primitive the census must EXAMINE but never count (no mesh -> no physics
    // body, so IsSimulatingPhysics() is false without creating Chaos state).
    void AddInertPrimitive(AActor* Actor)
    {
        if (!Actor) { return; }
        UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Actor);
        Comp->SetMobility(EComponentMobility::Movable);
        Actor->AddInstanceComponent(Comp);
        Comp->RegisterComponent();
    }
}

// 1. Frames inside the budget: level stays 0, caps stay original, no transitions.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovWaitTest, "Game.SimLoad.GovIntentionalWait",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovWaitTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovWait"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) return false;
    auto* Gov = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor"), Gov)) return false;
    for (int32 I=0; I<360; ++I) Gov->FeedTimedFrameMs(33.55f,25.55f,.25f);
    TestTrue(TEXT("30 fps cap keeps full quality and counts overshoot"),
        Gov->GetLevel()==0 && FMath::IsNearlyEqual(Gov->GetP95Ms(),8.25f,.01f));
    for (int32 I=0; I<400; ++I) Gov->FeedTimedFrameMs(55.f,15.f,5.f);
    TestTrue(TEXT("real pressure still escalates"), Gov->GetLevel()>0 && Gov->GetP95Ms()==45.f);
    const int32 Peak = Gov->GetLevel();
    for (int32 I=0; I<360; ++I) Gov->FeedTimedFrameMs(33.55f,25.55f,.25f);
    TestTrue(TEXT("calm hold uses wall seconds"), Gov->GetLevel()<Peak);
    for (int32 I=0; I<80; ++I) Gov->FeedTimedFrameMs(48.f,50.f,1.f);
    return TestEqual(TEXT("stale idle cannot hide a hitch"), Gov->GetP95Ms(),48.f);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovNoEffectUnderBudgetTest,
    "Game.SimLoad.GovNoEffectUnderBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovNoEffectUnderBudgetTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovBudget"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }
    URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("water facade"), Water)) { return false; }

    const int32 CapLocalBefore = Water->SphCore().Params.ActiveCapLocal;
    const int32 CapGlobalBefore = Water->SphCore().Params.ActiveCapGlobal;

    SimLoadGov::FeedFrames(Governor, 600, 16.f);

    TestEqual(TEXT("level stays 0"), Governor->GetLevel(), 0);
    TestEqual(TEXT("no transitions"), Governor->GetTransitionCount(), 0);
    TestTrue(TEXT("p95 inside the budget"), Governor->GetP95Ms() <= 16.5f);
    TestEqual(TEXT("local cap untouched"), Water->SphCore().Params.ActiveCapLocal, CapLocalBefore);
    TestEqual(TEXT("global cap untouched"), Water->SphCore().Params.ActiveCapGlobal, CapGlobalBefore);
    TestTrue(TEXT("stats string reports level 0"),
        Governor->GetStatsString().Contains(TEXT("level=0")));
    return true;
}

// 2. 40 ms frames: the ladder climbs 0 -> 1 -> 2 -> 3, one step at a time, and
// never exceeds 3; consecutive transitions honour the 3 s cooldown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovLadderUpTest,
    "Game.SimLoad.GovLadderUp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovLadderUpTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovLadder"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    TArray<int32> Levels;
    Levels.Reserve(800);
    for (int32 Frame = 0; Frame < 800; ++Frame)
    {
        Governor->FeedFrameMs(40.f);
        Levels.Add(Governor->GetLevel());
    }

    TestEqual(TEXT("final level 3"), Governor->GetLevel(), 3);

    int32 Previous = Levels[0];
    double LastChangeSec = 0.0;
    TArray<int32> Ladder;
    Ladder.Add(Previous);
    for (int32 i = 1; i < Levels.Num(); ++i)
    {
        const int32 Current = Levels[i];
        TestTrue(TEXT("level never above MaxLevel"),
            Current <= USimLoadGovernorSubsystem::MaxLevel);
        if (Current != Previous)
        {
            TestEqual(TEXT("rise is exactly one level"), Current, Previous + 1);
            const double NowSec = (i + 1) * 0.040;
            if (Ladder.Num() > 1)
            {
                TestTrue(TEXT("cooldown respected between rises"),
                    NowSec - LastChangeSec >= USimLoadGovernorSubsystem::MinSecondsBetweenTransitions - 1e-3);
            }
            LastChangeSec = NowSec;
            Previous = Current;
            Ladder.Add(Current);
        }
    }
    AddInfo(FString::Printf(TEXT("ladder steps=%d transitions=%d last_p95=%.2f"),
        Ladder.Num() - 1, Governor->GetTransitionCount(), Governor->GetP95Ms()));
    TestEqual(TEXT("three rises to level 3"), Ladder.Num(), 4);
    return true;
}

// 3. After overload the descent is one level at a time on calm frames; changes of
// GetLevel() between frames are COUNTED (SIMLOAD-C2 harness fix), not samples.
// Harness time scale: the p95 window is 2.0 s of MODEL time and the 3 s cooldown
// runs from t=0, so 8.0 s of 40 ms frames reach level 2 and the lingering 40 ms
// window legitimately completes the rise to 3 at ~9.4 s (cooldown 6.2 + 3.0)
// before the 8 s calm hold can start; the calm tail then walks 3->2->1->0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovHysteresisDownTest,
    "Game.SimLoad.GovHysteresisDown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovHysteresisDownTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovHysteresis"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    SimLoadGov::FeedFrames(Governor, 200, 40.f); // 8.0 s -> level 2 at ~6.2 s
    TestEqual(TEXT("overload reaches level 2"), Governor->GetLevel(), 2);

    const double PhaseSec = 8.0;
    const double StepSec = 0.020;
    TArray<int32> Changes;    // new level at every change of GetLevel() between frames
    TArray<double> ChangeSec; // model time of that change
    int32 Previous = Governor->GetLevel();
    for (int32 Frame = 0; Frame < 2400; ++Frame)
    {
        Governor->FeedFrameMs(static_cast<float>(StepSec * 1000.0));
        const int32 Current = Governor->GetLevel();
        if (Current != Previous)
        {
            Changes.Add(Current);
            ChangeSec.Add(PhaseSec + (Frame + 1) * StepSec);
            Previous = Current;
        }
    }
    FString ChangeText;
    for (int32 i = 0; i < Changes.Num(); ++i)
    {
        ChangeText += FString::Printf(TEXT("%d@%.2fs "), Changes[i], ChangeSec[i]);
    }
    AddInfo(FString::Printf(TEXT("calm 20 ms phase: changes=[%s] final=%d transitions=%d"),
        *ChangeText, Governor->GetLevel(), Governor->GetTransitionCount()));
    TestEqual(TEXT("calm frames descend to 0"), Governor->GetLevel(), 0);

    // Every change is a single level; the calm tail walks 3 -> 2 -> 1 -> 0 with
    // each step holding a full 8-12 s calm window.
    int32 Prev = 2;
    int32 FirstDown = INDEX_NONE;
    for (int32 i = 0; i < Changes.Num(); ++i)
    {
        if (!TestEqual(TEXT("level changes by exactly one step"),
            FMath::Abs(Changes[i] - Prev), 1))
        {
            return false;
        }
        if (FirstDown == INDEX_NONE && Changes[i] < Prev) { FirstDown = i; }
        Prev = Changes[i];
    }
    if (!TestTrue(TEXT("calm phase contains a descent"), FirstDown != INDEX_NONE)) { return false; }
    TArray<int32> Descent;
    int32 Ref = (FirstDown == 0) ? 2 : Changes[FirstDown - 1];
    double PrevSec = (FirstDown == 0) ? PhaseSec : ChangeSec[FirstDown - 1];
    for (int32 i = FirstDown; i < Changes.Num(); ++i)
    {
        if (!TestEqual(TEXT("descent is exactly one level"), Changes[i], Ref - 1)) { return false; }
        const double GapSec = ChangeSec[i] - PrevSec;
        if (!TestTrue(TEXT("every descent step holds a full 8-12 s calm window"),
            GapSec >= USimLoadGovernorSubsystem::CalmHoldSeconds - 1e-3 && GapSec <= 12.0 + 1e-3))
        {
            AddInfo(FString::Printf(TEXT("descent gap out of expectation: %.3f s at %d->%d"),
                GapSec, Ref, Changes[i]));
            return false;
        }
        Ref = Changes[i];
        PrevSec = ChangeSec[i];
        Descent.Add(Changes[i]);
    }
    TestEqual(TEXT("descent observed as 3,2,1,0"), Descent.Num(), 3);
    TestTrue(TEXT("descent ends at level 0"), Descent.Num() > 0 && Descent.Last() == 0);

    // Oscillating input: alternating 16/40 ms frames over 11.2 s of model time.
    // No window is calm (p95 = 40 ms), so each level is reachable at most once;
    // level TRANSITIONS are counted between frames, bound derived from MaxLevel.
    const int32 TransitionsBefore = Governor->GetTransitionCount();
    int32 ObservedChanges = 0;
    int32 LevelPrev = Governor->GetLevel();
    for (int32 Pair = 0; Pair < 200; ++Pair)
    {
        Governor->FeedFrameMs(16.f);
        if (Governor->GetLevel() != LevelPrev) { ++ObservedChanges; LevelPrev = Governor->GetLevel(); }
        Governor->FeedFrameMs(40.f);
        if (Governor->GetLevel() != LevelPrev) { ++ObservedChanges; LevelPrev = Governor->GetLevel(); }
    }
    const int32 OscillatingTransitions = Governor->GetTransitionCount() - TransitionsBefore;
    const int32 Bound = USimLoadGovernorSubsystem::MaxLevel; // schedule has zero calm windows
    AddInfo(FString::Printf(TEXT("oscillating 16/40 over 11.2 s: transitions=%d observed=%d bound=%d"),
        OscillatingTransitions, ObservedChanges, Bound));
    TestEqual(TEXT("frame-observed changes match the transition counter"),
        ObservedChanges, OscillatingTransitions);
    TestTrue(TEXT("oscillating transitions within the data-derived bound"),
        OscillatingTransitions <= Bound);
    return true;
}

// LOG-50. Same 512 -> 128 target with independently verified local contacts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovCapsCompatibleTest,
    "Game.SimLoad.GovCapsCompatible",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovCapsCompatibleTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovCompatible"));
    UWorld* W=World.Get();
    if (!TestTrue(TEXT("world begun play"),SimLoadGov::BeginPlay(W))) return false;
    auto* Governor=SimLoadGov::Gov(W);
    auto* Water=URuneShallowWaterSubsystem::Get(W);
    if (!TestTrue(TEXT("water and governor"),Governor && Water)) return false;
    auto& Core=Water->SphCore();
    WaterSph::FVolume Volume;
    Volume.Bounds=FBox(FVector(-500,-500,0),FVector(500,500,100));
    Volume.MassKg=1000.;
    Core.SetVolume(Volume);
    Core.SetBoundary(Volume.Bounds);
    WaterBudgetFixture::Seed(*this,Core,128);
    const double Sum0=SimLoadGov::SumParticleMassKg(Core);
    TestEqual(TEXT("initial grains"),Core.ParticleCount(),512);
    // A direct jump needs 384 merges. The first request can do at most 256.
    const int32 OriginalSplashCap=Water->GetVfxCap();
    Water->MarkFluidInteracted(FVector::ZeroVector);
    TestEqual(TEXT("reserve baseline pool"),Water->RequestSplashParticles(FVector::ZeroVector,OriginalSplashCap),OriginalSplashCap);
    Governor->SetForcedLevel(2);
    TestEqual(TEXT("halve splash admission"),Water->GetVfxCap(),OriginalSplashCap/2);
    TestEqual(TEXT("existing grants remain"),Water->GetActiveFluidParticleCount(),OriginalSplashCap);
    TestEqual(TEXT("over budget blocks new splash"),Water->RequestSplashParticles(FVector::ZeroVector,1),0);
    Water->ReleaseSplashParticles(OriginalSplashCap);
    TestEqual(TEXT("level 2"),Governor->GetLevel(),2);
    TestEqual(TEXT("quartered target"),Core.Params.ActiveCapLocal,128);
    const FString Pending=Governor->GetStatsString();
    AddInfo(Pending);
    TestTrue(TEXT("pending work, not refusal"),Pending.Contains(TEXT("target=128 overTarget=1 unresolved=0 pending=1"))
        && Core.LastCoarsen().Merges==256);
    Core.EnforceCaps();
    const FString Done=Governor->GetStatsString();
    AddInfo(Done);
    TestTrue(TEXT("governor reports completion"),Done.Contains(TEXT("target=128 overTarget=0 unresolved=0 pending=0")));
    TestTrue(TEXT("grains fit the quartered cap"),Core.ParticleCount()<=128);
    TestTrue(TEXT("cap merges actually happened"),Core.GetVfxStats().CoarsenFines>0);
    WaterBudgetFixture::CheckIslands(*this,Core,128,Volume.MassKg);
    Governor->SetForcedLevel(0);
    TestEqual(TEXT("restore full splash admission"),Water->GetVfxCap(),OriginalSplashCap);
    TestTrue(TEXT("mass closure"),FMath::Abs(SimLoadGov::SumParticleMassKg(Core)-Sum0)<=1.e-6*Sum0);
    return true;
}

// The original sparse wake spiral exercises the natural overload ladder.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovCapsMassConservedTest,
    "Game.SimLoad.GovCapsMassConserved",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovCapsMassConservedTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovCaps"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }
    URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("water facade"), Water)) { return false; }

    WaterSph::FCore& Core = Water->SphCore();
    WaterSph::FVolume Volume;
    Volume.Bounds = FBox(FVector(-2000.f, -2000.f, -2000.f), FVector(2000.f, 2000.f, 0.f));
    Volume.DensityKgM3 = 1000.f;
    Volume.SurfaceZCm = 0.f;
    Volume.TemperatureK = WaterSph::WaterRefTemperatureK;
    Volume.MassKg = 512.0 * 0.008; // 512 lattice cells at dx=2 cm, rho0=1000 kg/m3
    Core.SetVolume(Volume);
    Core.SetBoundary(Volume.Bounds);

    const int32 Spawned = Core.WakeFromVolume(FVector(0.f, 0.f, -100.f), 600.f, 512);
    const WaterSph::FCore Before=Core;
    TestEqual(TEXT("512 active grains spawned"), Spawned, 512);
    TestEqual(TEXT("grain count before governor"), Core.ParticleCount(), 512);

    const double Sum0 = SimLoadGov::SumParticleMassKg(Core);
    const double Vol0 = Core.GetVolume().MassKg;
    TestTrue(TEXT("spawned mass is the expected patch"), Sum0 > 4.0 && Sum0 < 4.2);

    // Harness time scale (SIMLOAD-C2): 8.0 s of 40 ms frames reach level 2 (~6.2 s)
    // but not level 3 (~9.3 s); the old 20 s feed would have reached 3.
    SimLoadGov::FeedFrames(Governor, 200, 40.f);
    TestEqual(TEXT("overload reaches level 2"), Governor->GetLevel(), 2);

    const int32 GrainsAfter = Core.ParticleCount();
    const double Sum1 = SimLoadGov::SumParticleMassKg(Core);
    const double Vol1 = Core.GetVolume().MassKg;
    const double Residual = (Sum1 + (Vol1 - Vol0)) - Sum0;
    AddInfo(FString::Printf(TEXT("grain ledger: spawned=%d after=%d residual=%.12f kg"),
        Spawned, GrainsAfter, Residual));

    const FString Refused=Governor->GetStatsString();
    AddInfo(Refused);
    TestTrue(TEXT("governor reports blocked target"),Refused.Contains(TEXT("target=128 overTarget=1 unresolved=1 pending=0")));
    TestTrue(TEXT("grains are not silently dropped"), GrainsAfter > 0);
    WaterBudgetFixture::CheckSparse(*this,Core,Before);
    TestTrue(TEXT("ledger closure holds in double (1e-6 of mass)"),
        FMath::Abs(Residual) <= 1e-6 * FMath::Max(Sum0, 1.0));
    return true;
}

// 5. After the descent the caps are restored EXACTLY (512 / 4096).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovRestoresCapsTest,
    "Game.SimLoad.GovRestoresCaps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovRestoresCapsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovRestore"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }
    URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("water facade"), Water)) { return false; }

    const int32 CapLocalBefore = Water->SphCore().Params.ActiveCapLocal;
    const int32 CapGlobalBefore = Water->SphCore().Params.ActiveCapGlobal;
    TestEqual(TEXT("baseline local cap is 512"), CapLocalBefore, 512);
    TestEqual(TEXT("baseline global cap is 4096"), CapGlobalBefore, 4096);

    // Harness time scale (SIMLOAD-C2): 4.0 s of 40 ms frames reach level 1 (~3.1 s)
    // but not level 2 (~6.2 s); the old 10.4 s feed would have reached 3.
    SimLoadGov::FeedFrames(Governor, 100, 40.f);
    TestEqual(TEXT("rise to level 1"), Governor->GetLevel(), 1);
    TestEqual(TEXT("local cap halved"), Water->SphCore().Params.ActiveCapLocal, 256);
    TestEqual(TEXT("global cap halved"), Water->SphCore().Params.ActiveCapGlobal, 2048);

    SimLoadGov::FeedFrames(Governor, 1800, 20.f);
    TestEqual(TEXT("back to level 0"), Governor->GetLevel(), 0);
    TestEqual(TEXT("local cap restored exactly"),
        Water->SphCore().Params.ActiveCapLocal, CapLocalBefore);
    TestEqual(TEXT("global cap restored exactly"),
        Water->SphCore().Params.ActiveCapGlobal, CapGlobalBefore);
    return true;
}

// 6. Fixed frame schedule -> identical level sequence on two independent worlds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovDeterminismTest,
    "Game.SimLoad.GovDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovDeterminismTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    TArray<int32> LevelsA;
    TArray<int32> LevelsB;
    uint64 HashA = 0;
    uint64 HashB = 0;
    int32 FinalA = -1;
    int32 FinalB = -1;

    {
        CreatureFightFixture::FWorld WorldA(TEXT("SimLoadGovDetA"));
        UWorld* WA = WorldA.Get();
        if (!TestTrue(TEXT("world A begun play"), SimLoadGov::BeginPlay(WA))) { return false; }
        USimLoadGovernorSubsystem* GovernorA = SimLoadGov::Gov(WA);
        if (!TestNotNull(TEXT("governor A"), GovernorA)) { return false; }
        for (int32 Frame = 0; Frame < 600; ++Frame)
        {
            GovernorA->FeedFrameMs(40.f);
            LevelsA.Add(GovernorA->GetLevel());
        }
        for (int32 Frame = 0; Frame < 600; ++Frame)
        {
            GovernorA->FeedFrameMs(20.f);
            LevelsA.Add(GovernorA->GetLevel());
        }
        for (int32 Frame = 0; Frame < 240; ++Frame)
        {
            GovernorA->FeedFrameMs((Frame % 3 == 0) ? 45.f : 16.f);
            LevelsA.Add(GovernorA->GetLevel());
        }
        HashA = SimLoadGov::HashLevels(LevelsA);
        FinalA = GovernorA->GetLevel();
    }

    {
        CreatureFightFixture::FWorld WorldB(TEXT("SimLoadGovDetB"));
        UWorld* WB = WorldB.Get();
        if (!TestTrue(TEXT("world B begun play"), SimLoadGov::BeginPlay(WB))) { return false; }
        USimLoadGovernorSubsystem* GovernorB = SimLoadGov::Gov(WB);
        if (!TestNotNull(TEXT("governor B"), GovernorB)) { return false; }
        for (int32 Frame = 0; Frame < 600; ++Frame)
        {
            GovernorB->FeedFrameMs(40.f);
            LevelsB.Add(GovernorB->GetLevel());
        }
        for (int32 Frame = 0; Frame < 600; ++Frame)
        {
            GovernorB->FeedFrameMs(20.f);
            LevelsB.Add(GovernorB->GetLevel());
        }
        for (int32 Frame = 0; Frame < 240; ++Frame)
        {
            GovernorB->FeedFrameMs((Frame % 3 == 0) ? 45.f : 16.f);
            LevelsB.Add(GovernorB->GetLevel());
        }
        HashB = SimLoadGov::HashLevels(LevelsB);
        FinalB = GovernorB->GetLevel();
    }

    AddInfo(FString::Printf(TEXT("determinism schedule hash=%llu levels=%d final=%d"),
        static_cast<unsigned long long>(HashA), LevelsA.Num(), FinalA));
    TestTrue(TEXT("identical level sequence"), LevelsA == LevelsB);
    TestTrue(TEXT("identical schedule hash"), HashA == HashB);
    TestEqual(TEXT("identical final level"), FinalA, FinalB);
    return true;
}

// 7. The read-only UFUNCTIONs are reflected (console / Python / BP can find them).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovStatsReflectedTest,
    "Game.SimLoad.GovStatsReflected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovStatsReflectedTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovReflect"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    UClass* Class = USimLoadGovernorSubsystem::StaticClass();
    TestNotNull(TEXT("GetLevel reflected"), Class->FindFunctionByName(TEXT("GetLevel")));
    TestNotNull(TEXT("GetP95Ms reflected"), Class->FindFunctionByName(TEXT("GetP95Ms")));
    TestNotNull(TEXT("GetStatsString reflected"), Class->FindFunctionByName(TEXT("GetStatsString")));
    TestNotNull(TEXT("GetTransitionCount reflected"), Class->FindFunctionByName(TEXT("GetTransitionCount")));

    SimLoadGov::FeedFrames(Governor, 120, 16.f);
    const FString Stats = Governor->GetStatsString();
    AddInfo(FString::Printf(TEXT("stats: %s"), *Stats));
    TestTrue(TEXT("stats string carries level"), Stats.Contains(TEXT("level=")));
    TestTrue(TEXT("stats string carries p95"), Stats.Contains(TEXT("p95=")));
    TestTrue(TEXT("stats string carries bodies"), Stats.Contains(TEXT("bodies=")));
    TestTrue(TEXT("stats string carries grains"), Stats.Contains(TEXT("grains=")));
    TestTrue(TEXT("stats string carries vfx"), Stats.Contains(TEXT("vfx=")));
    return true;
}

// 8. RHI root cause (1): the old engine-dt feed was clamped at 125 ms and simply
// did not see 3 fps frames. A 300 ms frame stream (3 fps) must lift the level
// within 6 s of MODEL time; the time-based window needs 8 frames (2.4 s), the
// second evaluation follows at 2.7 s, so the rise lands at ~2.7 s.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovTimeWindowFastTest,
    "Game.SimLoad.GovTimeWindowFast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovTimeWindowFastTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovTimeFast"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    const double FrameSec = 0.300;
    int32 RiseFrame = -1;
    for (int32 Frame = 0; Frame < 25; ++Frame)
    {
        Governor->FeedFrameMs(300.f);
        if (RiseFrame < 0 && Governor->GetLevel() > 0) { RiseFrame = Frame; }
    }
    AddInfo(FString::Printf(TEXT("300 ms stream: rise_frame=%d p95=%.2f window_ms=%.0f stats=%s"),
        RiseFrame, Governor->GetP95Ms(),
        (RiseFrame >= 0) ? (RiseFrame + 1) * FrameSec * 1000.0 : 0.0,
        *Governor->GetStatsString()));
    if (!TestTrue(TEXT("a 300 ms frame stream lifts the level"), RiseFrame >= 0)) { return false; }
    const double RiseSec = (RiseFrame + 1) * FrameSec;
    TestTrue(TEXT("rise within 6 s of model time"), RiseSec <= 6.0 + 1e-3);
    TestTrue(TEXT("stats carry the window span"), Governor->GetStatsString().Contains(TEXT("window_ms=")));
    return true;
}

// 9. The overload must fill the time window: 40 x 300 ms frames = 12 s of MODEL
// time, so the ladder climbs to level 3 (~3.3/6.3/9.3 s). Then 20 ms frames must
// walk it down one step at a time, each step holding a full 8-12 s calm window:
// the 2 s window flushes the 300 ms frames (~1.3 s), then CalmHoldSeconds of
// continuous calm elapses, so the first descent lands ~9.5 s after the switch.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovTimeWindowDownTest,
    "Game.SimLoad.GovTimeWindowDown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovTimeWindowDownTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovTimeDown"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    // 12 s of 3 fps frames: the window fills and the ladder reaches level 3.
    SimLoadGov::FeedFrames(Governor, 40, 300.f);
    if (!TestEqual(TEXT("overload lifts the level"), Governor->GetLevel(), 3)) { return false; }

    const double SwitchSec = 12.0;
    const double StepSec = 0.020;
    TArray<int32> Rolled;     // new level at every change of GetLevel() between frames
    TArray<double> ChangeSec; // model time of that change
    int32 Previous = Governor->GetLevel();
    for (int32 Frame = 0; Frame < 2500; ++Frame)
    {
        Governor->FeedFrameMs(static_cast<float>(StepSec * 1000.0));
        const int32 Current = Governor->GetLevel();
        if (Current != Previous)
        {
            Rolled.Add(Current);
            ChangeSec.Add(SwitchSec + (Frame + 1) * StepSec);
            Previous = Current;
        }
    }
    FString RolledText;
    for (int32 i = 0; i < Rolled.Num(); ++i)
    {
        RolledText += FString::Printf(TEXT("%d@%.2fs "), Rolled[i], ChangeSec[i]);
    }
    AddInfo(FString::Printf(TEXT("20 ms stream after 12.0 s overload: changes=[%s] final=%d p95=%.2f"),
        *RolledText, Governor->GetLevel(), Governor->GetP95Ms()));
    TestEqual(TEXT("calm frames descend to level 0"), Governor->GetLevel(), 0);
    TestEqual(TEXT("descent observed as 3,2,1,0"), Rolled.Num(), 3);
    for (int32 i = 0; i < Rolled.Num(); ++i)
    {
        if (!TestEqual(TEXT("descent is exactly one level"), Rolled[i], 2 - i)) { return false; }
        const double FromSec = (i == 0) ? SwitchSec : ChangeSec[i - 1];
        const double GapSec = ChangeSec[i] - FromSec;
        if (!TestTrue(TEXT("each descent step takes 8-12 s of model time"),
            GapSec >= 8.0 - 1e-3 && GapSec <= 12.0 + 1e-3))
        {
            AddInfo(FString::Printf(TEXT("descent step out of expectation: %.3f s"), GapSec));
            return false;
        }
    }
    return true;
}

// 10. RHI root cause (3): 400 raw StaticMeshActor Chaos bodies are invisible to
// URuneActiveBodyBudget (the budget is never told about them), but the world
// census sees them and the overload trigger fires.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovCensusSeesRawBodiesTest,
    "Game.SimLoad.GovCensusSeesRawBodies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovCensusSeesRawBodiesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovCensusBodies"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    int32 Spawned = 0;
    for (int32 i = 0; i < 400; ++i)
    {
        const FVector Location(static_cast<float>(i % 20) * 200.f,
            static_cast<float>(i / 20) * 200.f, 5000.f);
        if (SimLoadGov::SpawnSimulatingBody(W, Location)) { ++Spawned; }
    }
    if (!TestEqual(TEXT("400 raw SimulatingPhysics bodies spawned"), Spawned, 400)) { return false; }

    // 3.2 s of calm 16 ms frames: the census runs at 0.5/1.0/... and the only
    // overload source is the body metric.
    SimLoadGov::FeedFrames(Governor, 200, 16.f);

    const FString Stats = Governor->GetStatsString();
    AddInfo(FString::Printf(TEXT("census=%d trunc=%d level=%d stats=%s"),
        Governor->GetCensusCount(), Governor->GetCensusTruncations(),
        Governor->GetLevel(), *Stats));
    TestTrue(TEXT("census sees at least 400 raw bodies"), Governor->GetCensusCount() >= 400);

    // The budget counter is blind to these bodies (no TryActivate happened); the
    // stats bodies= field must stay far below the census.
    int32 BudgetField = -1;
    {
        FString Left;
        FString Right;
        if (Stats.Split(TEXT("bodies="), &Left, &Right)) { BudgetField = FCString::Atoi(*Right); }
    }
    TestTrue(TEXT("budget counter stays far below the census"),
        BudgetField >= 0 && BudgetField < Governor->GetCensusCount());
    TestTrue(TEXT("census trigger lifted the level"), Governor->GetLevel() >= 1);
    return true;
}

// 11. The census walk is bounded: at most MaxCensusComponentsPerCall primitive
// components per call, the rest resumes on the next call, and a truncated call
// bumps the truncation counter. 420 actors x 5 inert primitives = 2100 examined.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLoadGovCensusBoundedTest,
    "Game.SimLoad.GovCensusBounded",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLoadGovCensusBoundedTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld World(TEXT("SimLoadGovCensusBounded"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLoadGov::BeginPlay(W))) { return false; }
    USimLoadGovernorSubsystem* Governor = SimLoadGov::Gov(W);
    if (!TestNotNull(TEXT("governor subsystem"), Governor)) { return false; }

    int32 SpawnedActors = 0;
    for (int32 i = 0; i < 420; ++i)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = W->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Actor) { continue; }
        ++SpawnedActors;
        for (int32 Component = 0; Component < 5; ++Component)
        {
            SimLoadGov::AddInertPrimitive(Actor);
        }
    }
    if (!TestEqual(TEXT("420 actors x 5 primitives = 2100 examined components"), SpawnedActors, 420))
    {
        return false;
    }

    // Census calls at 0.5 s (first 2000) and 1.0 s (remaining 100).
    SimLoadGov::FeedFrames(Governor, 100, 16.f);
    AddInfo(FString::Printf(TEXT("bounded census: examined_last=%d truncations=%d census=%d"),
        Governor->GetCensusExaminedLastCall(), Governor->GetCensusTruncations(),
        Governor->GetCensusCount()));
    TestTrue(TEXT("one call never examines more than the cap"),
        Governor->GetCensusExaminedLastCall() <= USimLoadGovernorSubsystem::MaxCensusComponentsPerCall);
    TestTrue(TEXT("the walk made progress"), Governor->GetCensusExaminedLastCall() > 0);
    TestTrue(TEXT("truncated call is counted"), Governor->GetCensusTruncations() >= 1);
    TestEqual(TEXT("no inert primitive is counted as a body"), Governor->GetCensusCount(), 0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
