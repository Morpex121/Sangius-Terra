#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Levels/MaterialLabHeatPad.h"
#include "Levels/TestRoomGameMode.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/Paths.h"
#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableLabJournalSave.h"
#include "Playable/PlayableLabMapGate.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainZoneHeight.h"

namespace PlayableLabTest
{
    static float PlayableLabGroundZ()
    {
        TArray<StTerrain::FZoneDef> Zones;
        StTerrain::FZoneHeightCtx Ctx;
        FString Error;
        if (StTerrain::LoadZoneHeightCtx(FPaths::ProjectDir() / TEXT("docs/data/world"), Zones, Ctx, Error))
        {
            return static_cast<float>(StTerrain::ZoneHeightM(Ctx, 0.0, 0.0) * 100.0);
        }
        return 0.f;
    }
}

// TERRALAB-PLAYABLE-EXPERIENCE-1: the playable director builds real
// MaterialState samples, the heat slab starts dormant, and the wooden log is a
// registered SLICE compound that cuts through SliceRouter.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabGuideSamplesTest,
    "Game.Playable.GuideSamples",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabGuideSamplesTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("PlayableLabGuideSamples"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("world"), World)) { return false; }

    const float Ground = PlayableLabTest::PlayableLabGroundZ();
    const FVector Spawn(0.f, 0.f, Ground + 200.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayableLabDirector* Director = World->SpawnActor<APlayableLabDirector>(
        FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!TestNotNull(TEXT("director"), Director)) { return false; }
    Director->SetupPlayableSlice(Spawn, nullptr, nullptr);

    TestEqual(TEXT("ten guide objectives"), Director->GetObjectiveCount(), 10);
    AActor* Water = Director->GetWaterSample();
    AActor* Copper = Director->GetCopperSample();
    AActor* Log = Director->GetLogSample();
    AMaterialLabHeatPad* Pad = Director->GetHeatPad();
    if (!TestNotNull(TEXT("water sample"), Water)
        || !TestNotNull(TEXT("copper sample"), Copper)
        || !TestNotNull(TEXT("slice log"), Log)
        || !TestNotNull(TEXT("heat slab"), Pad))
    {
        return false;
    }

    UMaterialStateComponent* WaterState = Water->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("water material state"), WaterState)) { return false; }
    TestTrue(TEXT("water is freezable"), WaterState->Profile.bIsFreezable);
    TestTrue(TEXT("basin mass convention 1 kg"), FMath::IsNearlyEqual(WaterState->MassKg, 1.f, 1.e-4f));
    TestEqual(TEXT("water starts liquid"), WaterState->GetPhase(), EMaterialPhase::Liquid);

    UMaterialStateComponent* CopperState = Copper->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("copper material state"), CopperState)) { return false; }
    TestTrue(TEXT("copper is a solid metal at ambient"),
        CopperState->GetPhase() == EMaterialPhase::Solid && CopperState->Profile.Temperature_K < 320.f);
    TestTrue(TEXT("heat slab starts dormant"), Pad->HeatJPerSec <= 0.f);

    TestTrue(TEXT("wood log registered as SLICE compound"), SliceRouter::IsCompound(Log));
    UMaterialStateComponent* LogState = Log->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("log material state"), LogState)) { return false; }
    TestTrue(TEXT("log material is wood"), LogState->Profile.MaterialName.ToString().Len() > 0);

    const FVector LogCenter = Log->GetActorLocation();
    const bool bCut = SliceRouter::TrySlice(Log, LogCenter, FVector::ForwardVector, 11.f);
    TestTrue(TEXT("Claw slice cuts the log through SliceRouter"), bCut);
    TestTrue(TEXT("sliced log is retired (hidden)"), Log->IsHidden());
    Director->DebugCaptureLogPiecesForTest();
    Director->RunObjectivePoll();
    TestTrue(TEXT("slice objective completes from the real cut state"), Director->IsObjectiveDone(6));

    int32 Pieces = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->ActorHasTag(TEXT("MaterialLabSlicePiece")) && !It->IsHidden())
        {
            ++Pieces;
        }
    }
    TestTrue(TEXT("slice spawned at least two halves"), Pieces >= 2);
    return true;
}

// Journal save carries completed guide steps and experiment log across a
// SaveGameToSlot / LoadGameFromSlot round trip.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabJournalRoundTripTest,
    "Game.Playable.JournalRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabJournalRoundTripTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const FString Slot = TEXT("TerraLab_Playable_Journal_Test");
    UPlayableLabJournalSave* Save = NewObject<UPlayableLabJournalSave>();
    if (!TestNotNull(TEXT("save object"), Save)) { return false; }
    Save->CompletedSteps = { 0, 1, 4, 5, 6, 7 };
    Save->JournalLines = { TEXT("t=  1.0s  cast Fehu x1 -> Copper [T=320K]"),
        TEXT("t=  2.0s  cast Isa x1 -> Water [ice=100%]") };
    Save->PlaySeconds = 42.5f;
    if (!TestTrue(TEXT("save to slot"), UGameplayStatics::SaveGameToSlot(Save, Slot, 0)))
    {
        return false;
    }
    UPlayableLabJournalSave* Loaded = Cast<UPlayableLabJournalSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
    const bool bOk = TestNotNull(TEXT("load from slot"), Loaded);
    if (bOk)
    {
        TestEqual(TEXT("completed step count"), Loaded->CompletedSteps.Num(), 6);
        TestEqual(TEXT("journal line count"), Loaded->JournalLines.Num(), 2);
        TestTrue(TEXT("play time restored"), FMath::IsNearlyEqual(Loaded->PlaySeconds, 42.5f, 1.e-3f));
    }
    UGameplayStatics::DeleteGameInSlot(Slot, 0);
    return bOk;
}

// TERRALAB-PLAYABLE-EXPERIENCE-2: R is an explicit lab service reset.
// It must not duplicate sources, leave cut pieces/chips behind, keep a
// heated slab alive, or fail when a sample is displaced/missing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabResetSafetyTest,
    "Game.Playable.ResetSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabResetSafetyTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("PlayableLabResetSafety"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const float Ground = PlayableLabTest::PlayableLabGroundZ();
    const FVector Spawn(0.f, 0.f, Ground + 200.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayableLabDirector* Director = World->SpawnActor<APlayableLabDirector>(
        FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!TestNotNull(TEXT("director"), Director)) { return false; }
    Director->SetupPlayableSlice(Spawn, nullptr, nullptr);

    AActor* OldWater = Director->GetWaterSample();
    AActor* OldCopper = Director->GetCopperSample();
    AActor* OldLog = Director->GetLogSample();
    AMaterialLabHeatPad* Pad = Director->GetHeatPad();
    if (!TestNotNull(TEXT("water"), OldWater) || !TestNotNull(TEXT("copper"), OldCopper)
        || !TestNotNull(TEXT("log"), OldLog) || !TestNotNull(TEXT("pad"), Pad))
    {
        return false;
    }
    const FVector CopperAnchor = OldCopper->GetActorLocation();

    auto CountTagged = [World](const TCHAR* Tag)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (IsValid(*It) && It->ActorHasTag(FName(Tag))) { ++Count; }
        }
        return Count;
    };
    TestEqual(TEXT("three field props at start"), CountTagged(TEXT("PlayableFieldProp")), 3);
    TestEqual(TEXT("one water source at start"), CountTagged(TEXT("PlayableWater")), 1);

    // Cut the log, tag lineage exactly like the production cast hooks do,
    // then verify reset removes source + every piece/chip and does not duplicate.
    TestTrue(TEXT("cut log"), SliceRouter::TrySlice(OldLog, OldLog->GetActorLocation(), FVector::ForwardVector, 11.f));
    Director->DebugCaptureLogPiecesForTest();
    TestTrue(TEXT("lineage captured"), Director->GetLogLineageCount() >= 2);
    TestTrue(TEXT("pieces spawned"), CountTagged(TEXT("MaterialLabSlicePiece")) >= 2);
    Director->RunObjectivePoll();
    TestTrue(TEXT("slice objective from state"), Director->IsObjectiveDone(6));

    // Repeated cut: cut one playable half again; lineage must grow and reset
    // must remove every generation (halves + all chips), not just the first.
    const int32 FirstLineage = Director->GetLogLineageCount();
    AActor* HalfToRecut = nullptr;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (IsValid(*It) && It->ActorHasTag(TEXT("PlayableLogPiece"))
            && It->ActorHasTag(TEXT("MaterialLabSlicePiece")) && !It->ActorHasTag(TEXT("SliceKerfChip")))
        {
            HalfToRecut = *It;
            break;
        }
    }
    if (TestNotNull(TEXT("a playable half exists for recut"), HalfToRecut))
    {
        const bool bSecondCut = SliceRouter::TrySlice(HalfToRecut, HalfToRecut->GetActorLocation(),
            FVector::ForwardVector, 11.f);
        TestTrue(TEXT("second cut of a playable half succeeds"), bSecondCut);
        if (bSecondCut)
        {
            Director->DebugCaptureLogPiecesForTest();
            TestTrue(TEXT("lineage grows after repeated cut"), Director->GetLogLineageCount() > FirstLineage);
        }
    }
    // Foreign object must never be removed by our reset.
    FActorSpawnParameters ForeignParams;
    ForeignParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Foreign = World->SpawnActor<AActor>(FVector(5000.f, 5000.f, 0.f), FRotator::ZeroRotator, ForeignParams);
    if (Foreign) { Foreign->Tags.Add(TEXT("MaterialLabSlicePiece")); }

    Director->DebugLabResetStation(2);
    AActor* NewLog = Director->GetLogSample();
    TestTrue(TEXT("log replaced"), IsValid(NewLog) && NewLog != OldLog);
    TestTrue(TEXT("new log compound registered"), IsValid(NewLog) && SliceRouter::IsCompound(NewLog));
    TestTrue(TEXT("new log intact"), IsValid(NewLog) && !NewLog->IsHidden());
    TestEqual(TEXT("lineage cleared"), Director->GetLogLineageCount(), 0);
    TestEqual(TEXT("no orphan slice pieces/chips after log reset"), CountTagged(TEXT("MaterialLabSlicePiece")), Foreign ? 1 : 0);
    TestTrue(TEXT("foreign piece not deleted by lab reset"), !Foreign || IsValid(Foreign));
    TestEqual(TEXT("one log source after reset"), CountTagged(TEXT("PlayableSliceLog")), 1);
    if (IsValid(Foreign)) { Foreign->Destroy(); }
    Director->DebugLabResetStation(2);
    AActor* ThirdLog = Director->GetLogSample();
    TestTrue(TEXT("repeated reset replaces log"), IsValid(ThirdLog) && ThirdLog != NewLog);
    TestEqual(TEXT("repeated reset still one log source"), CountTagged(TEXT("PlayableSliceLog")), 1);
    TestEqual(TEXT("repeated reset no orphan pieces"), CountTagged(TEXT("MaterialLabSlicePiece")), 0);
    // Externally missing log: reset still recreates from the station anchor.
    if (IsValid(ThirdLog)) { ThirdLog->Destroy(); }
    Director->DebugLabResetStation(2);
    AActor* RebuiltLog = Director->GetLogSample();
    TestTrue(TEXT("missing log recreated"), IsValid(RebuiltLog) && !RebuiltLog->IsHidden());
    TestTrue(TEXT("recreated log compound registered"), IsValid(RebuiltLog) && SliceRouter::IsCompound(RebuiltLog));
    TestEqual(TEXT("still one log source after missing reset"), CountTagged(TEXT("PlayableSliceLog")), 1);

    // Frozen water reset -> single fresh liquid body.
    UMaterialStateComponent* WaterState = OldWater->FindComponentByClass<UMaterialStateComponent>();
    if (TestNotNull(TEXT("water state"), WaterState))
    {
        WaterState->Profile.Temperature_K = 260.f;
        WaterState->Profile.SolidFraction = 0.2f;
        WaterState->Profile.Phase = EMaterialPhase::Solid;
        Director->DebugCastRequestedForTest();
        Director->DebugCastFeedbackForTest(true, ERuneId::Isa, OldWater, OldWater->GetActorLocation());
        Director->RunObjectivePoll();
        TestTrue(TEXT("freeze objective from state after causal Isa touch"), Director->IsObjectiveDone(5));
    }
    Director->DebugLabResetStation(0);
    AActor* NewWater = Director->GetWaterSample();
    TestTrue(TEXT("water replaced"), IsValid(NewWater) && NewWater != OldWater);
    TestEqual(TEXT("one water source after reset"), CountTagged(TEXT("PlayableWater")), 1);
    if (IsValid(NewWater))
    {
        if (const UMaterialStateComponent* NewState = NewWater->FindComponentByClass<UMaterialStateComponent>())
        {
            TestTrue(TEXT("water reset back to ambient Liquid"),
                NewState->GetPhase() == EMaterialPhase::Liquid && NewState->Profile.Temperature_K < 310.f);
            TestTrue(TEXT("water mass convention preserved"), FMath::IsNearlyEqual(NewState->MassKg, 1.f, 1.e-4f));
        }
    }

    // Heated, displaced copper + active gravity well: reset still produces one
    // fresh ambient copper at the anchor, slab dormant; feedback names active field.
    if (UMaterialStateComponent* CopperState = OldCopper->FindComponentByClass<UMaterialStateComponent>())
    {
        CopperState->Profile.Temperature_K = 600.f;
        Director->DebugCastRequestedForTest();
        Director->DebugCastFeedbackForTest(true, ERuneId::Fehu, OldCopper, OldCopper->GetActorLocation());
        Director->RunObjectivePoll();
        TestTrue(TEXT("heat objective from state after causal Fehu touch"), Director->IsObjectiveDone(4));
    }
    OldCopper->SetActorLocation(FVector(5000.f, 5000.f, 100.f));
    AGravityWellActor* Well = AGravityWellActor::SpawnWell(World, CopperAnchor + FVector(100.f, 0.f, 0.f),
        800.f, 10.f, 5.f, FString(), 0);
    Director->DebugLabResetStation(1);
    AActor* NewCopper = Director->GetCopperSample();
    TestTrue(TEXT("copper replaced"), IsValid(NewCopper) && NewCopper != OldCopper);
    TestTrue(TEXT("copper back at anchor"), IsValid(NewCopper) && FVector::Dist(NewCopper->GetActorLocation(), CopperAnchor) <= 5.f);
    TestTrue(TEXT("slab dormant after copper reset"), Pad->HeatJPerSec <= 0.f);
    TestTrue(TEXT("feedback warns active field"), Director->GetFeedbackText().Contains(TEXT("active gravity field")));
    TestEqual(TEXT("one copper source after reset"), CountTagged(TEXT("PlayableCopper")), 1);
    if (IsValid(NewCopper))
    {
        if (const UMaterialStateComponent* NewState = NewCopper->FindComponentByClass<UMaterialStateComponent>())
        {
            TestTrue(TEXT("copper reset ambient Solid"),
                NewState->GetPhase() == EMaterialPhase::Solid && NewState->Profile.Temperature_K < 310.f);
        }
    }
    if (IsValid(Well)) { Well->Destroy(); }

    // Externally missing sample: reset still recreates from the station anchor.
    NewCopper->Destroy();
    Director->DebugLabResetStation(1);
    AActor* RebuiltCopper = Director->GetCopperSample();
    TestTrue(TEXT("missing copper recreated"), IsValid(RebuiltCopper) && RebuiltCopper != NewCopper);
    TestTrue(TEXT("recreated copper at anchor"), IsValid(RebuiltCopper)
        && FVector::Dist(RebuiltCopper->GetActorLocation(), CopperAnchor) <= 5.f);
    TestEqual(TEXT("still one copper source"), CountTagged(TEXT("PlayableCopper")), 1);

    // Field block reset.
    Director->DebugLabResetStation(3);
    TestEqual(TEXT("three field props after reset"), CountTagged(TEXT("PlayableFieldProp")), 3);
    return true;
}

// TERRALAB-PLAYABLE-EXPERIENCE-2: objective triggers read state, not button presses.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabObjectiveStateTest,
    "Game.Playable.ObjectiveStateSources",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabObjectiveStateTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("PlayableLabObjectiveState"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const float Ground = PlayableLabTest::PlayableLabGroundZ();
    const FVector Spawn(0.f, 0.f, Ground + 200.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APawn* Pawn = World->SpawnActor<ATestRoomPlayerCharacter>(Spawn, FRotator::ZeroRotator, Params);
    if (Pawn && !Pawn->HasActorBegunPlay())
    {
        // The fixture world already ran BeginPlay before this pawn was spawned;
        // dispatch it so Loadout::BeginPlay installs the default 5 sockets.
        Pawn->DispatchBeginPlay();
    }
    APlayableLabDirector* Director = World->SpawnActor<APlayableLabDirector>(
        FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("director"), Director)) { return false; }
    Director->SetupPlayableSlice(Spawn, Pawn, nullptr);
    Director->DebugResetObjectivesForTest();
    Director->RunObjectivePoll();

    TestFalse(TEXT("explore not done at spawn"), Director->IsObjectiveDone(0));
    TestFalse(TEXT("field effect not done with no field"), Director->IsObjectiveDone(7));
    Pawn->SetActorLocation(Spawn + FVector(300.f, 0.f, 0.f));
    Director->RunObjectivePoll();
    TestTrue(TEXT("explore completes from pawn position"), Director->IsObjectiveDone(0));

    URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    if (TestNotNull(TEXT("loadout"), Loadout))
    {
        Loadout->AddSlotToChain(0);
        TestTrue(TEXT("chain objective from pending chain state"), Director->IsObjectiveDone(2));
        Loadout->ClearChain();
    }

    if (AActor* Copper = Director->GetCopperSample())
    {
        if (UMaterialStateComponent* S = Copper->FindComponentByClass<UMaterialStateComponent>())
        {
            S->Profile.Temperature_K = 310.f;
            Director->RunObjectivePoll();
            TestFalse(TEXT("copper drift alone does NOT complete heat objective"), Director->IsObjectiveDone(4));
            Director->DebugCastRequestedForTest();
            Director->DebugCastFeedbackForTest(true, ERuneId::Fehu, Copper, Copper->GetActorLocation());
            Director->RunObjectivePoll();
            TestTrue(TEXT("heat objective completes after causal Fehu touch"), Director->IsObjectiveDone(4));
        }
    }
    if (AActor* Water = Director->GetWaterSample())
    {
        if (UMaterialStateComponent* S = Water->FindComponentByClass<UMaterialStateComponent>())
        {
            S->Profile.Temperature_K = 260.f;
            S->Profile.SolidFraction = 0.2f;
            S->Profile.Phase = EMaterialPhase::Solid;
            Director->RunObjectivePoll();
            TestFalse(TEXT("frozen state without Isa touch does NOT complete freeze objective"), Director->IsObjectiveDone(5));
            Director->DebugCastRequestedForTest();
            Director->DebugCastFeedbackForTest(true, ERuneId::Isa, Water, Water->GetActorLocation());
            Director->RunObjectivePoll();
            TestTrue(TEXT("freeze objective completes after causal Isa touch"), Director->IsObjectiveDone(5));
        }
    }
    if (AActor* Log = Director->GetLogSample())
    {
        Log->SetActorHiddenInGame(true);
        Director->RunObjectivePoll();
        TestFalse(TEXT("hidden log alone does NOT complete slice objective"), Director->IsObjectiveDone(6));
        Director->DebugLabResetStation(2);
        AActor* FreshLog = Director->GetLogSample();
        if (TestNotNull(TEXT("fresh log after reset"), FreshLog))
        {
            TestTrue(TEXT("cut fresh log"), SliceRouter::TrySlice(FreshLog, FreshLog->GetActorLocation(), FVector::ForwardVector, 11.f));
            Director->DebugCaptureLogPiecesForTest();
            Director->RunObjectivePoll();
            TestTrue(TEXT("slice objective completes from cut + lineage + closing ledger"), Director->IsObjectiveDone(6));
        }
    }
    AGravityWellActor* Well = AGravityWellActor::SpawnWell(World, FVector(300.f, -500.f, 50.f),
        1000.f, 10.f, 2.f, FString(), 0);
    Director->RunObjectivePoll();
    TestFalse(TEXT("live gravity well alone does NOT complete field objective"), Director->IsObjectiveDone(7));
    if (IsValid(Well)) { Well->Destroy(); }
    AActor* FieldBlock = nullptr;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (IsValid(*It) && It->ActorHasTag(TEXT("PlayableFieldProp"))) { FieldBlock = *It; break; }
    }
    if (TestNotNull(TEXT("field block"), FieldBlock))
    {
        Director->DebugCastRequestedForTest();
        Director->DebugCastFeedbackForTest(true, ERuneId::Raidho, nullptr, FVector(300.f, -500.f, 50.f));
        FieldBlock->SetActorLocation(FieldBlock->GetActorLocation() + FVector(60.f, 0.f, 0.f));
        Director->RunObjectivePoll();
        TestTrue(TEXT("field objective completes after block moves >=25 cm after field cast"), Director->IsObjectiveDone(7));
    }
    Pawn->SetActorLocation(FVector(0.f, -19000.f, Ground + 200.f));
    Director->RunObjectivePoll();
    TestTrue(TEXT("lake objective from pawn distance"), Director->IsObjectiveDone(8));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabMapGateTest,
    "Game.Playable.MapGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabMapGateTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    using PlayableLabMapGate::IsTerraLabMap;
    TestTrue(TEXT("exact map"), IsTerraLabMap(TEXT("L_TerraLab")));
    TestTrue(TEXT("PIE prefix 0"), IsTerraLabMap(TEXT("UEDPIE_0_L_TerraLab")));
    TestTrue(TEXT("PIE prefix multi-digit"), IsTerraLabMap(TEXT("UEDPIE_12_L_TerraLab")));
    TestFalse(TEXT("suffix map rejected"), IsTerraLabMap(TEXT("L_TerraLab2")));
    TestFalse(TEXT("suffix _Test rejected"), IsTerraLabMap(TEXT("L_TerraLab_Test")));
    TestFalse(TEXT("prefix My rejected"), IsTerraLabMap(TEXT("MyL_TerraLab")));
    TestFalse(TEXT("prefix X_ rejected"), IsTerraLabMap(TEXT("X_L_TerraLab")));
    TestFalse(TEXT("PIE suffix map rejected"), IsTerraLabMap(TEXT("UEDPIE_0_L_TerraLab_Test")));
    TestFalse(TEXT("launch-world prefix rejected"), IsTerraLabMap(TEXT("UEDPIE_0_L_TerraLab2")));
    TestFalse(TEXT("PIE without digits rejected"), IsTerraLabMap(TEXT("UEDPIE_L_TerraLab")));
    TestFalse(TEXT("case differs rejected"), IsTerraLabMap(TEXT("l_terralab")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayableLabCombinedThermalCycleTest,
    "Game.Playable.CombinedThermalCycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayableLabCombinedThermalCycleTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("PlayableLabCombinedCycle"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    const float Ground = PlayableLabTest::PlayableLabGroundZ();
    const FVector Spawn(0.f, 0.f, Ground + 200.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayableLabDirector* Director = World->SpawnActor<APlayableLabDirector>(
        FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!TestNotNull(TEXT("director"), Director)) { return false; }
    Director->SetupPlayableSlice(Spawn, nullptr, nullptr);
    AActor* Water = Director->GetWaterSample();
    if (!TestNotNull(TEXT("water"), Water)) { return false; }
    UMaterialStateComponent* State = Water->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("water state"), State)) { return false; }
    TestTrue(TEXT("combo starts ready"), Director->GetCombinedExperimentText().Contains(TEXT("ready")));

    // Heat cast while liquid must not start or complete a freeze-thaw cycle.
    Director->DebugCastRequestedForTest();
    Director->DebugCastFeedbackForTest(true, ERuneId::Fehu, Water, Water->GetActorLocation());
    Director->RunObjectivePoll();
    TestTrue(TEXT("heat before freeze leaves combo ready"), Director->GetCombinedExperimentText().Contains(TEXT("ready")));

    State->Profile.Temperature_K = 260.f;
    State->Profile.SolidFraction = 0.2f;
    State->Profile.Phase = EMaterialPhase::Solid;
    Director->DebugCastRequestedForTest();
    Director->DebugCastFeedbackForTest(true, ERuneId::Isa, Water, Water->GetActorLocation());
    Director->RunObjectivePoll();
    TestTrue(TEXT("Isa-frozen water enters FROZEN combo state"), Director->GetCombinedExperimentText().Contains(TEXT("FROZEN")));

    // Real Fehu cast snapshot sees frozen water; area thermal pass thaws it
    // synchronously before feedback, so model that state change after snapshot.
    Director->DebugCastRequestedForTest();
    State->Profile.Temperature_K = 293.f;
    State->Profile.SolidFraction = 0.f;
    State->Profile.Phase = EMaterialPhase::Liquid;
    Director->DebugCastFeedbackForTest(true, ERuneId::Fehu, Water, Water->GetActorLocation());
    Director->RunObjectivePoll();
    TestTrue(TEXT("frozen->heat cycle reaches COMPLETE"), Director->GetCombinedExperimentText().Contains(TEXT("COMPLETE")));
    TestTrue(TEXT("journal records combined completion"), Director->GetJournalText().Contains(TEXT("COMBINED COMPLETE")));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
