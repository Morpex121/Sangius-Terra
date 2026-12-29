// B2/ROOM1 tests. Фикстуры — по скиллу ue-test-fixture-idioms (все 8 идиом):
// уникальный transient-мир с physics-сценой и BeginPlay (CreatureFightFixture::FWorld),
// root-компоненты у всех акторов, scene-frame вокруг тика Chaos, ++GFrameCounter, dt=0.1.

#include "PlayRoomGameMode.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Creature/DevourerBehaviorComponent.h"
#include "Creature/ScorpionBehaviorComponent.h"
#include "Creature/YearnerBehaviorComponent.h"
#include "Data/MaterialData.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "CoreGlobals.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/HealthComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Physics/ChemTuning.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneParkour.h"
#include "Runes/ResonanceComponent.h"
#include "Levels/TestRoomGameMode.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Runes/RuneActiveBodyBudget.h"
#include "Engine/GameInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"

namespace
{
    int32 PlayRoomCountRole(const TArray<FPlayRoomPiece>& Pieces, EPlayRoomRole Role)
    {
        int32 Count = 0;
        for (const FPlayRoomPiece& Piece : Pieces)
        {
            if (Piece.Role == Role)
            {
                ++Count;
            }
        }
        return Count;
    }

    const FPlayRoomPiece* PlayRoomFindPiece(const TArray<FPlayRoomPiece>& Pieces, EPlayRoomRole Role)
    {
        for (const FPlayRoomPiece& Piece : Pieces)
        {
            if (Piece.Role == Role)
            {
                return &Piece;
            }
        }
        return nullptr;
    }

    APlayRoomGameMode* PlayRoomBuildInWorld(UWorld* World)
    {
        if (!World)
        {
            return nullptr;
        }
        APlayRoomGameMode* GameMode = World->SpawnActor<APlayRoomGameMode>();
        if (GameMode)
        {
            GameMode->bSpawnMonsters = true;
            GameMode->BuildPlayRoom();
        }
        return GameMode;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomLoadsTest,
    "Game.Levels.PlayRoomLoads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomLoadsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomLoadsWorld"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("Play room game mode created"), GameMode))
    {
        return false;
    }
    if (!TestTrue(TEXT("Room built from material assets"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    const TArray<FPlayRoomPiece>& Pieces = GameMode->GetPieces();

    const FPlayRoomPiece* Floor = PlayRoomFindPiece(Pieces, EPlayRoomRole::Floor);
    if (!TestNotNull(TEXT("Floor piece present"), Floor) ||
        !TestNotNull(TEXT("Floor actor spawned"), Floor->Actor.Get()))
    {
        return false;
    }
    FVector Origin = FVector::ZeroVector;
    FVector Extent = FVector::ZeroVector;
    Floor->Actor->GetActorBounds(false, Origin, Extent);
    // LOG-44 feature 1: RoomScale 15 -> floor 2000*15 = 30000 uu (owner-approved larger platform).
    TestTrue(TEXT("Room size X is 30000 uu"), FMath::IsNearlyEqual(Extent.X * 2.0f, 30000.0f, 1.0f));
    TestTrue(TEXT("Room size Y is 30000 uu"), FMath::IsNearlyEqual(Extent.Y * 2.0f, 30000.0f, 1.0f));

    TestEqual(TEXT("Five stone wall segments"), PlayRoomCountRole(Pieces, EPlayRoomRole::Wall), 5);
    TestEqual(TEXT("Three wood beams"), PlayRoomCountRole(Pieces, EPlayRoomRole::Beam), 3);
    TestEqual(TEXT("One metal door"), PlayRoomCountRole(Pieces, EPlayRoomRole::Door), 1);
    TestEqual(TEXT("One water pool"), PlayRoomCountRole(Pieces, EPlayRoomRole::Water), 1);
    TestEqual(TEXT("One heat source"), PlayRoomCountRole(Pieces, EPlayRoomRole::HeatSource), 1);

    TestEqual(TEXT("Four GC anchor markers"), GameMode->GetGCAnchors().Num(), 4);
    for (const TObjectPtr<AActor>& Anchor : GameMode->GetGCAnchors())
    {
        if (TestNotNull(TEXT("GC anchor spawned"), Anchor.Get()))
        {
            TestTrue(TEXT("GC anchor location kept (root present)"),
                !Anchor->GetActorLocation().IsNearlyZero());
        }
    }

    // Гравитация — дефолт UE, комната её не меняет.
    TestEqual(TEXT("Default gravity unchanged"),
        World.Get()->GetWorldSettings()->GetGravityZ(), -980.0f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomMaterialsTest,
    "Game.Levels.PlayRoomMaterials",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomMaterialsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomMaterialsWorld"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("Play room game mode created"), GameMode) ||
        !TestTrue(TEXT("Room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    // Все 4 класса материалов — из ассетов UMaterialData, не inline-профили.
    const EMaterialType Required[] = {
        EMaterialType::Stone, EMaterialType::Wood, EMaterialType::Metal, EMaterialType::Water};
    for (EMaterialType Type : Required)
    {
        UMaterialData* Data = GameMode->GetMaterialData(Type);
        if (!TestNotNull(TEXT("Material data asset loaded"), Data))
        {
            continue;
        }
        TestTrue(TEXT("Material asset lives in Content/SangiusTerra/Data/Materials"),
            Data->GetPathName().StartsWith(TEXT("/Game/SangiusTerra/Data/Materials")));
    }

    // Плотность/тепло каждого куска — из данных ассета; freezable — из флага данных.
    for (const FPlayRoomPiece& Piece : GameMode->GetPieces())
    {
        UMaterialData* Data = GameMode->GetMaterialData(Piece.Material);
        if (!TestNotNull(TEXT("Piece has material data"), Data))
        {
            continue;
        }
        TestTrue(TEXT("Density comes from asset data"),
            FMath::IsNearlyEqual(Piece.Profile.Density_kgm3, Data->Density, 0.01f));
        TestTrue(TEXT("Heat capacity comes from asset data"),
            FMath::IsNearlyEqual(Piece.Profile.HeatCapacity_JkgK, Data->HeatCapacity, 0.01f));
        TestEqual(TEXT("Freezable flag comes from asset data, not name"),
            Piece.Profile.bIsFreezable, Data->bIsFreezable);
    }

    const FPlayRoomPiece* Water = PlayRoomFindPiece(GameMode->GetPieces(), EPlayRoomRole::Water);
    if (TestNotNull(TEXT("Water piece present"), Water))
    {
        UMaterialData* WaterData = GameMode->GetMaterialData(EMaterialType::Water);
        TestNotNull(TEXT("Water data asset"), WaterData);
        if (WaterData)
        {
            TestTrue(TEXT("Water asset is freezable (data flag)"), WaterData->bIsFreezable);
        }
        TestTrue(TEXT("Water pool profile is freezable"), Water->Profile.bIsFreezable);
    }

    // Источник тепла: начальная T выше окружающей (293 K) и выше всех прочих кусков.
    const FPlayRoomPiece* Heat = PlayRoomFindPiece(GameMode->GetPieces(), EPlayRoomRole::HeatSource);
    if (TestNotNull(TEXT("Heat source piece present"), Heat))
    {
        TestTrue(TEXT("Heat source hotter than ambient"), Heat->Profile.Temperature_K > 293.0f);
        for (const FPlayRoomPiece& Piece : GameMode->GetPieces())
        {
            if (Piece.Role != EPlayRoomRole::HeatSource)
            {
                TestTrue(TEXT("Heat source hotter than every other piece"),
                    Heat->Profile.Temperature_K > Piece.Profile.Temperature_K);
            }
        }
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomMonstersTest,
    "Game.Levels.PlayRoomMonsters",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayRoomMonstersTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomMonstersWorld"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("Play room game mode created"), GameMode) ||
        !TestTrue(TEXT("Room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    AActor* Monsters[] = {GameMode->GetDevourer(), GameMode->GetScorpion(), GameMode->GetYearner()};
    for (AActor* Monster : Monsters)
    {
        if (!TestNotNull(TEXT("CR4 monster spawned"), Monster))
        {
            continue;
        }
        // Root-компонент обязателен: иначе GetActorLocation()=0 (урок CR3).
        TestTrue(TEXT("Monster location non-zero (root present)"),
            !Monster->GetActorLocation().IsNearlyZero());
        const FVector Location = Monster->GetActorLocation();
        const float HalfRoom = APlayRoomGameMode::RoomSizeUU * 0.5f;
        TestTrue(TEXT("Monster inside room bounds"),
            FMath::Abs(Location.X) <= HalfRoom && FMath::Abs(Location.Y) <= HalfRoom);
        UHealthComponent* Health = Monster->FindComponentByClass<UHealthComponent>();
        if (TestNotNull(TEXT("Monster has health"), Health))
        {
            TestTrue(TEXT("Monster max health positive"), Health->MaxHealth > 0.0f);
        }
    }

    if (AActor* Devourer = GameMode->GetDevourer())
    {
        TestNotNull(TEXT("Devourer behavior component"),
            Devourer->FindComponentByClass<UDevourerBehaviorComponent>());
    }
    if (AActor* Scorpion = GameMode->GetScorpion())
    {
        UScorpionBehaviorComponent* Behavior = Scorpion->FindComponentByClass<UScorpionBehaviorComponent>();
        if (TestNotNull(TEXT("Scorpion behavior component"), Behavior))
        {
            TestTrue(TEXT("Scorpion patrol has waypoints"), Behavior->PatrolPoints.Num() >= 2);
        }
    }
    if (AActor* Yearner = GameMode->GetYearner())
    {
        UYearnerBehaviorComponent* Behavior = Yearner->FindComponentByClass<UYearnerBehaviorComponent>();
        if (TestNotNull(TEXT("Yearner behavior component"), Behavior))
        {
            TestNotNull(TEXT("Yearner bound to anchor body"), Behavior->AnchorBody.Get());
        }
    }

    // Один детерминированный шаг: scene-frame для Chaos, ++GFrameCounter, dt=0.1.
    FPhysScene_Chaos* Scene = World.Get()->GetPhysicsScene();
    if (TestNotNull(TEXT("Physics scene present"), Scene))
    {
        const FVector Gravity(0.0f, 0.0f, -980.0f);
        const float Dt = 0.1f;
        Scene->SetUpForFrame(&Gravity, Dt, 0, 1, Dt, 1, false);
        Scene->StartFrame();
        ++GFrameCounter;
        World.Get()->Tick(LEVELTICK_All, Dt);
        Scene->WaitPhysScenes();
        Scene->EndFrame();
    }

    for (AActor* Monster : Monsters)
    {
        if (Monster)
        {
            TestTrue(TEXT("Monster location survives tick (root present)"),
                !Monster->GetActorLocation().IsNearlyZero());
        }
    }

    return true;
}

// B-integration (CANON 15.8): production cursor cast reaches a room prop and applies
// an effect (not a test fixture). Pawn possessed by a PC, aim at the nail, Q-path.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomProductionCastTest,
    "Game.Levels.PlayRoomProductionCast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomProductionCastTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomProdCast"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Nail = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Nail")))) { Nail = Prop; break; }
    }
    if (!TestNotNull(TEXT("nail prop present"), Nail)) { return false; }
    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(400, 100, 80), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC)) { return false; }
    PC->Possess(Pawn);
    if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>()) { Boom->TargetArmLength = 0.f; }
    FVector ViewLoc; FRotator ViewRot;
    PC->GetPlayerViewPoint(ViewLoc, ViewRot);
    PC->SetControlRotation((Nail->GetActorLocation() - ViewLoc).GetSafeNormal().Rotation());
    URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    if (!TestNotNull(TEXT("loadout"), Loadout) || !TestNotNull(TEXT("caster"), Caster)) { return false; }
    FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({R});
    // Production cast path: CastAtCursor dispatches non-room actors to this function.
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Nail->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Nail, {R}, Ctx);
    TestTrue(TEXT("production cast applies effect to nail prop"), Outcome.AnyEffect());
    return true;
}

// C (LOG-09): parkour authorship by impulse/force, not distance/duration teleport.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomParkourImpulseTest,
    "Game.Levels.PlayRoomParkourImpulse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomParkourImpulseTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomParkour"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode)) { return false; }
    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(0, 0, 80), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC)) { return false; }
    PC->Possess(Pawn);
    URuneParkour* Parkour = Pawn->FindComponentByClass<URuneParkour>();
    UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    if (!TestNotNull(TEXT("parkour component"), Parkour) || !TestNotNull(TEXT("resonance"), Resonance)) { return false; }
    Resonance->DebugSetStateForTesting(100.f, 0.f);
    const FVector Before = Pawn->GetActorLocation();
    TestTrue(TEXT("dash accepted (resonance spent)"), Parkour->Dash(FVector(1, 0, 0), 2000.f, 20.f));
    TestTrue(TEXT("dash is not a teleport"), (Pawn->GetActorLocation() - Before).Size() < 100.f);
    // Impulse authorship is LaunchCharacter inside Dash (LOG-09). The transient fixture
    // does not run the character movement tick, so velocity is asserted in PIE; here we
    // prove not-a-teleport (above) and the force-based grapple pull (below).
    // Trace range adapts to the larger room (RoomScale 15 -> +Y wall at 14250 uu);
    // the assertion (grapple attaches to a surface) is unchanged.
    TestTrue(TEXT("grapple attaches to a surface"), Parkour->GrappleAttach(FVector(0, 1, 0), 20000.f));
    TestTrue(TEXT("grapple active"), Parkour->IsGrappling());
    Parkour->ReleaseGrapple();
    return true;
}

// E (D3): budget caps active bodies under overload. LOG-47 raised the canon
// budget to WorldRules::ActiveBodyBudget (350); the old 200 pin predates it.
// Activations exceed the cap so the cap itself is still exercised.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomBodyBudgetCapTest,
    "Game.Levels.PlayRoomBodyBudgetCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomBodyBudgetCapTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomBudget"));
    UGameInstance* GI = NewObject<UGameInstance>();
    URuneActiveBodyBudget* Budget = NewObject<URuneActiveBodyBudget>(GI);
    if (!TestNotNull(TEXT("budget"), Budget)) { return false; }
    for (int32 I = 0; I < WorldRules::ActiveBodyBudget + 50; ++I)
    {
        UBoxComponent* Body = NewObject<UBoxComponent>(World.Get());
        Budget->TryActivate(Body);
    }
    TestTrue(TEXT("budget caps active bodies at the canon budget"),
        Budget->GetActiveCount() <= WorldRules::ActiveBodyBudget);
    return true;
}

// LOG-44 F1: fire rune (Fehu) cast on a wood prop feeds the enthalpy model,
// reaches the ignition threshold and burns (fuel DoT + persistent fire VFX).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomFireIgnitionTest,
    "Game.Levels.PlayRoomFireIgnition",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomFireIgnitionTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomFireIgnition"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Log = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Log")))) { Log = Prop; break; }
    }
    if (!TestNotNull(TEXT("log prop present"), Log)) { return false; }
    UMaterialStateComponent* Material = Log->FindComponentByClass<UMaterialStateComponent>();
    URunePhysicsComponent* Physics = Log->FindComponentByClass<URunePhysicsComponent>();
    UMaterialStatePresentationComponent* Present = Log->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!TestNotNull(TEXT("log material state"), Material) || !TestNotNull(TEXT("log rune physics"), Physics)
        || !TestNotNull(TEXT("log presentation"), Present))
    {
        return false;
    }
    TestTrue(TEXT("wood is flammable"), Material->Profile.bIsFlammable);
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("contact reactions subsystem"), Reactions)) { return false; }

    const float T0 = Material->Profile.Temperature_K;
    FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Log->GetActorLocation();
    bool bIgnited = false;
    for (int32 i = 0; i < 10 && !bIgnited; ++i)
    {
        const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Log, {R}, Ctx);
        TestTrue(TEXT("Fehu cast applies effect"), Outcome.AnyEffect());
        Reactions->ProcessContacts();
        bIgnited = Material->bIsBurning;
    }
    TestTrue(TEXT("cast heat feeds enthalpy model (T rises)"), Material->Profile.Temperature_K > T0 + 1.f);
    TestTrue(TEXT("Fehu casts ignite wood (bIsBurning)"), bIgnited);
    TestTrue(TEXT("ignition threshold reached"), Material->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK);
    const float FuelBefore = Material->RemainingFuelSeconds;
    Reactions->ProcessContacts();
    TestTrue(TEXT("burning consumes fuel (DoT)"), Material->RemainingFuelSeconds < FuelBefore);
    Present->RefreshState();
    TestTrue(TEXT("burning fire VFX spawned"), Present->IsBurningEffectActive());
    return true;
}

// LOG-44 F1: ice rune (Isa) cast on a water prop freezes it (enthalpy crosses the
// fusion plateau -> Phase Solid) and manifests persistent ice VFX.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomWaterFreezeTest,
    "Game.Levels.PlayRoomWaterFreeze",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomWaterFreezeTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlayRoomWaterFreeze"));
    APlayRoomGameMode* GameMode = PlayRoomBuildInWorld(World.Get());
    if (!TestNotNull(TEXT("game mode"), GameMode) || !TestTrue(TEXT("room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    AActor* Vessel = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Vessel")))) { Vessel = Prop; break; }
    }
    if (!TestNotNull(TEXT("vessel prop present"), Vessel)) { return false; }
    UMaterialStateComponent* Material = Vessel->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStatePresentationComponent* Present = Vessel->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!TestNotNull(TEXT("vessel material state"), Material) || !TestNotNull(TEXT("vessel presentation"), Present))
    {
        return false;
    }
    TestTrue(TEXT("water is freezable"), Material->Profile.bIsFreezable);
    TestEqual(TEXT("water starts liquid"), Material->GetPhase(), EMaterialPhase::Liquid);

    FRune R; R.Id = ERuneId::Isa; R.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Vessel->GetActorLocation();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Vessel, {R}, Ctx);
    TestTrue(TEXT("Isa cast applies effect"), Outcome.AnyEffect());
    TestTrue(TEXT("Isa cools water below freeze point"), Material->Profile.Temperature_K < ChemTuning::WaterFreezeTemperatureK);
    TestEqual(TEXT("water freezes to Solid"), Material->GetPhase(), EMaterialPhase::Solid);
    Present->RefreshState();
    TestTrue(TEXT("frozen ice VFX spawned"), Present->IsFrozenEffectActive());
    return true;
}
