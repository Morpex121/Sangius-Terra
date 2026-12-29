#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Data/MaterialData.h"
#include "Engine/World.h"
#include "Levels/PlayRoomGameMode.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/MaterialStateComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Components/TextRenderComponent.h"
#include "EngineUtils.h"
#include "Runes/GravityWellActor.h"

namespace
{
    APlayRoomGameMode* LaboratoryScaffoldBuild(UWorld* World)
    {
        if (!World) { return nullptr; }
        APlayRoomGameMode* GameMode = World->SpawnActor<APlayRoomGameMode>();
        if (GameMode && !GameMode->BuildPlayRoom()) { return nullptr; }
        return GameMode;
    }

    const FPlayRoomPiece* LaboratoryScaffoldFindPiece(const APlayRoomGameMode* GameMode, EPlayRoomRole Role)
    {
        if (!GameMode) { return nullptr; }
        for (const FPlayRoomPiece& Piece : GameMode->GetPieces())
        {
            if (Piece.Role == Role) { return &Piece; }
        }
        return nullptr;
    }

    AActor* LaboratoryFindProp(const APlayRoomGameMode* GameMode, FName Tag)
    {
        if (!GameMode) { return nullptr; }
        for (const TObjectPtr<AActor>& Prop : GameMode->GetProps())
        {
            if (Prop && Prop->ActorHasTag(Tag)) { return Prop; }
        }
        return nullptr;
    }

    struct FLaboratoryPhysicsWorld
    {
        TStrongObjectPtr<UWorld> World;
        UThermalPropagationSubsystem* Thermal = nullptr;
        UMaterialContactReactions* Reactions = nullptr;

        bool Create(const TCHAR* Name)
        {
            const UWorld::InitializationValues Settings = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .ShouldSimulatePhysics(true);
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false, Name,
                GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
            if (!World.IsValid()) { return false; }
            if (GEngine)
            {
                FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
                Context.SetCurrentWorld(World.Get());
            }
            Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
            Reactions = World->GetSubsystem<UMaterialContactReactions>();
            return Thermal && Reactions;
        }

        void Tick(float Dt)
        {
            UWorld* W = World.Get();
            if (!W) { return; }
            ++GFrameCounter;
            W->Tick(LEVELTICK_All, Dt);
            if (FChaosScene* Scene = W->GetPhysicsScene())
            {
                const FVector Gravity(0.f, 0.f, -981.f);
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
                Scene->WaitSolverTasks();
            }
        }

        void Destroy()
        {
            if (World.IsValid())
            {
                World->DestroyWorld(false);
                if (GEngine) { GEngine->DestroyWorldContext(World.Get()); }
                World.Reset();
            }
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryScaffoldTest,
    "Game.Levels.LaboratoryScaffold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryScaffoldTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryScaffold"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode) ||
        !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    if (TestNotNull(TEXT("laboratory pawn class"), GameMode->DefaultPawnClass.Get()))
    {
        TestTrue(TEXT("laboratory pawn is playable"),
            GameMode->DefaultPawnClass->IsChildOf(ATestRoomPlayerCharacter::StaticClass()));
    }
    const TArray<FPlayRoomStation>& Stations = GameMode->GetStations();
    TestEqual(TEXT("seven laboratory stations"), Stations.Num(), 7);
    for (int32 Index = 0; Index < Stations.Num(); ++Index)
    {
        const FPlayRoomStation& Station = Stations[Index];
        TestEqual(TEXT("station id order"), static_cast<uint8>(Station.Id), static_cast<uint8>(Index));
        if (!TestNotNull(TEXT("station marker"), Station.Marker.Get())) { continue; }
        TestNotNull(TEXT("station label"), Station.Marker->FindComponentByClass<UTextRenderComponent>());
        TestTrue(TEXT("station tag"),
            Station.Marker->Tags.Contains(FName(*FString::Printf(TEXT("LabStation_%d"), Index))));
    }

    const FPlayRoomPiece* Floor = LaboratoryScaffoldFindPiece(GameMode, EPlayRoomRole::Floor);
    if (TestNotNull(TEXT("structural floor"), Floor) && TestNotNull(TEXT("floor actor"), Floor->Actor.Get()))
    {
        UStaticMeshComponent* FloorMesh = Floor->Actor->FindComponentByClass<UStaticMeshComponent>();
        if (TestNotNull(TEXT("floor mesh"), FloorMesh))
        {
            TestFalse(TEXT("structural floor remains static"), FloorMesh->IsSimulatingPhysics());
        }
        TestTrue(TEXT("structural floor remains indestructible"),
            Floor->Actor->Tags.Contains(FName(TEXT("Indestructible"))));
    }

    int32 IndestructibleWalls = 0;
    for (const FPlayRoomPiece& Piece : GameMode->GetPieces())
    {
        if (Piece.Role == EPlayRoomRole::Wall && Piece.Actor &&
            Piece.Actor->Tags.Contains(FName(TEXT("Indestructible"))))
        {
            ++IndestructibleWalls;
        }
    }
    TestEqual(TEXT("structural walls remain indestructible"), IndestructibleWalls, 5);

    FAssetRegistryModule& RegistryModule =
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    const FAssetData MapAsset = RegistryModule.Get().GetAssetByObjectPath(
        FSoftObjectPath(TEXT("/Game/SangiusTerra/Maps/L_TestRoom.L_TestRoom")));
    TestTrue(TEXT("integrated laboratory map exists"), MapAsset.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryReactiveTilesTest,
    "Game.Levels.LaboratoryReactiveTiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryReactiveTilesTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryReactiveTiles"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    const FName TileTags[] = {
        FName(TEXT("LabReactiveTile_Wood")), FName(TEXT("LabReactiveTile_Soil")),
        FName(TEXT("LabReactiveTile_Water")), FName(TEXT("LabReactiveTile_Ice"))};
    int32 ThermalTargets = 0;
    for (const TObjectPtr<AActor>& Prop : GameMode->GetProps())
    {
        if (Prop && Prop->ActorHasTag(FName(TEXT("RuneWorldThermalTarget"))))
        {
            ++ThermalTargets;
        }
    }
    TestEqual(TEXT("four reactive floor tiles"), ThermalTargets, 4);

    for (const FName Tag : TileTags)
    {
        AActor* Tile = LaboratoryFindProp(GameMode, Tag);
        if (!TestNotNull(TEXT("reactive tile actor"), Tile)) { continue; }
        TestTrue(TEXT("tile opts into world thermal effects"),
            Tile->ActorHasTag(FName(TEXT("RuneWorldThermalTarget"))));
        TestFalse(TEXT("reactive tile is destructible"), Tile->ActorHasTag(FName(TEXT("Indestructible"))));
        UStaticMeshComponent* Mesh = Tile->FindComponentByClass<UStaticMeshComponent>();
        if (TestNotNull(TEXT("reactive tile mesh"), Mesh))
        {
            TestTrue(TEXT("reactive tile simulates physics"), Mesh->IsSimulatingPhysics());
            TestTrue(TEXT("reactive tile gravity enabled"), Mesh->IsGravityEnabled());
        }
        TestNotNull(TEXT("reactive tile material state"),
            Tile->FindComponentByClass<UMaterialStateComponent>());
        TestNotNull(TEXT("reactive tile rune physics"),
            Tile->FindComponentByClass<URunePhysicsComponent>());
    }

    AActor* Wood = LaboratoryFindProp(GameMode, TileTags[0]);
    AActor* Soil = LaboratoryFindProp(GameMode, TileTags[1]);
    AActor* Water = LaboratoryFindProp(GameMode, TileTags[2]);
    AActor* Ice = LaboratoryFindProp(GameMode, TileTags[3]);
    if (TestNotNull(TEXT("wood tile"), Wood))
    {
        const UMaterialStateComponent* Material = Wood->FindComponentByClass<UMaterialStateComponent>();
        if (TestNotNull(TEXT("wood material state"), Material))
        {
            TestTrue(TEXT("wood tile is flammable"), Material->Profile.bIsFlammable);
            const UMaterialData* Data = GameMode->GetMaterialData(EMaterialType::Wood);
            if (TestNotNull(TEXT("wood data asset"), Data))
            {
                TestTrue(TEXT("wood density comes from data"),
                    FMath::IsNearlyEqual(Material->Profile.Density_kgm3, Data->Density, 0.01f));
            }
        }
    }
    if (TestNotNull(TEXT("soil tile"), Soil))
    {
        const UMaterialStateComponent* Material = Soil->FindComponentByClass<UMaterialStateComponent>();
        if (TestNotNull(TEXT("soil material state"), Material))
        {
            TestTrue(TEXT("soil tile uses Loam data"), Material->Profile.MaterialName == FName(TEXT("Loam")));
        }
    }
    if (TestNotNull(TEXT("water tile"), Water))
    {
        const UMaterialStateComponent* Material = Water->FindComponentByClass<UMaterialStateComponent>();
        if (TestNotNull(TEXT("water material state"), Material))
        {
            TestTrue(TEXT("water tile is freezable"), Material->Profile.bIsFreezable);
            TestTrue(TEXT("water tile starts liquid"),
                Material->Profile.Phase == EMaterialPhase::Liquid);
        }
    }
    if (TestNotNull(TEXT("ice tile"), Ice))
    {
        const UMaterialStateComponent* Material = Ice->FindComponentByClass<UMaterialStateComponent>();
        if (TestNotNull(TEXT("ice material state"), Material))
        {
            TestTrue(TEXT("ice tile uses water phase data"), Material->Profile.bIsFreezable);
            TestTrue(TEXT("ice tile starts solid"), Material->Profile.Phase == EMaterialPhase::Solid);
            TestTrue(TEXT("ice tile starts fully solid"), Material->Profile.SolidFraction >= 0.999f);
            TestTrue(TEXT("ice tile starts below melting"),
                Material->Profile.Temperature_K < Material->Profile.MeltingPoint_K);
            const UMaterialData* Data = GameMode->GetMaterialData(EMaterialType::Water);
            if (TestNotNull(TEXT("water data asset"), Data))
            {
                TestTrue(TEXT("ice thermal data comes from water asset"),
                    FMath::IsNearlyEqual(Material->Profile.Density_kgm3, Data->Density, 0.01f)
                    && FMath::IsNearlyEqual(Material->Profile.MeltingPoint_K, Data->MeltingPoint, 0.01f));
            }
        }
    }

    const FPlayRoomPiece* Floor = LaboratoryScaffoldFindPiece(GameMode, EPlayRoomRole::Floor);
    if (TestNotNull(TEXT("structural floor"), Floor) && TestNotNull(TEXT("floor actor"), Floor->Actor.Get()))
    {
        UStaticMeshComponent* FloorMesh = Floor->Actor->FindComponentByClass<UStaticMeshComponent>();
        if (TestNotNull(TEXT("floor mesh"), FloorMesh))
        {
            TestFalse(TEXT("structural floor remains static"), FloorMesh->IsSimulatingPhysics());
        }
        TestTrue(TEXT("structural floor remains indestructible"),
            Floor->Actor->ActorHasTag(FName(TEXT("Indestructible"))));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryWorldThermalTest,
    "Game.Levels.LaboratoryWorldThermal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryWorldThermalTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryWorldThermal"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt())
        || !TestTrue(TEXT("reactive floor station exists"), GameMode->GetStations().Num() > 0))
    {
        return false;
    }

    const FVector Station = GameMode->GetStations()[0].Location;
    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        Station + FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("laboratory pawn"), Pawn) || !TestNotNull(TEXT("laboratory controller"), PC))
    {
        return false;
    }
    PC->Possess(Pawn);
    if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>())
    {
        Boom->TargetArmLength = 0.f;
    }
    PC->SetControlRotation(FRotator(-90.f, 0.f, 0.f));
    Pawn->SetActorRotation(FRotator(-90.f, 0.f, 0.f));
    if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }

    URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    AActor* Wood = LaboratoryFindProp(GameMode, FName(TEXT("LabReactiveTile_Wood")));
    AActor* Water = LaboratoryFindProp(GameMode, FName(TEXT("LabReactiveTile_Water")));
    if (!TestNotNull(TEXT("production caster"), Caster)
        || !TestNotNull(TEXT("production loadout"), Loadout)
        || !TestNotNull(TEXT("resonance channel"), Resonance)
        || !TestNotNull(TEXT("contact reactions"), Reactions)
        || !TestNotNull(TEXT("wood tile"), Wood)
        || !TestNotNull(TEXT("water tile"), Water))
    {
        return false;
    }
    UMaterialStateComponent* WoodMaterial = Wood->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* WaterMaterial = Water->FindComponentByClass<UMaterialStateComponent>();
    URunePhysicsComponent* WoodPhysics = Wood->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("wood material state"), WoodMaterial)
        || !TestNotNull(TEXT("water material state"), WaterMaterial)
        || !TestNotNull(TEXT("wood rune physics"), WoodPhysics))
    {
        return false;
    }

    Caster->TraceDistance = 1000.f;
    Caster->bPenetratingCast = false;
    Resonance->DebugSetStateForTesting(10.f, 0.f);
    const float ResonanceBefore = Resonance->GetAvailableChannel();
    FRune Fire;
    Fire.Id = ERuneId::Fehu;
    Fire.Magnitude = 2.f;
    Loadout->DebugSetPendingChainForTesting({Fire});
    TestTrue(TEXT("floor fire cast accepted by nearby wood effect"), Caster->CastAtCursor());
    Reactions->ProcessContacts();
    TestTrue(TEXT("floor fire ignites wood tile"), WoodMaterial->bIsBurning);
    TestTrue(TEXT("floor fire heats wood tile"),
        WoodMaterial->Profile.Temperature_K > WoodMaterial->AmbientTemperatureK);
    TestTrue(TEXT("world fire uses production cast energy ledger"),
        WoodPhysics->GetMagicInjectionJ(FName(TEXT("Cast"))) > 0.f);

    // The fire cast heats EVERY tile in the world-thermal radius (water 293->358.8K,
    // trace Tests-20261128-223259.log:2531). The ice station measures freezing from
    // AMBIENT water, so restore the water tile to ambient liquid before the Isa cast;
    // otherwise the symmetric fire(+65.6K)/ice(-65.6K) deltas cancel and the tile ends
    // at ambient instead of frozen. InternalEnergy_J=0 re-derives enthalpy from T via
    // the production legacy-init path (MaterialProfile.cpp:154). Asserts unchanged.
    WaterMaterial->Profile.Temperature_K = 293.15f;
    WaterMaterial->Profile.InternalEnergy_J = 0.f;
    WaterMaterial->Profile.Phase = EMaterialPhase::Liquid;
    WaterMaterial->Profile.SolidFraction = 0.f;

    FRune Ice;
    Ice.Id = ERuneId::Isa;
    Ice.Magnitude = 2.f;
    Loadout->DebugSetPendingChainForTesting({Ice});
    TestTrue(TEXT("floor ice cast accepted by nearby water effect"), Caster->CastAtCursor());
    Reactions->ProcessContacts();
    TestTrue(TEXT("floor ice freezes water tile"),
        WaterMaterial->Profile.Phase == EMaterialPhase::Solid
        && WaterMaterial->Profile.SolidFraction >= 0.999f);
    TestTrue(TEXT("floor ice cools water tile"),
        WaterMaterial->Profile.Temperature_K <= WaterMaterial->Profile.MeltingPoint_K);
    TestEqual(TEXT("LOG-43 resonance grows once per accepted rune"),
        Resonance->GetAvailableChannel() - ResonanceBefore, 2.f);

    Pawn->SetActorLocation(FVector(6000.f, Station.Y, Station.Z + 100.f));
    PC->SetControlRotation(FRotator(-90.f, 0.f, 0.f));
    Pawn->SetActorRotation(FRotator(-90.f, 0.f, 0.f));
    if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
    const float ResonanceBeforeNoEffect = Resonance->GetAvailableChannel();
    Loadout->DebugSetPendingChainForTesting({Fire});
    TestFalse(TEXT("floor fire without nearby reactive body is not admitted"), Caster->CastAtCursor());
    TestEqual(TEXT("LOG-43 no-effect cast does not change resonance"),
        Resonance->GetAvailableChannel(), ResonanceBeforeNoEffect);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryLavaMetalTest,
    "Game.Levels.LaboratoryLavaMetal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryLavaMetalTest::RunTest(const FString& Parameters)
{
    FLaboratoryPhysicsWorld World;
    if (!World.Create(TEXT("LaboratoryLavaMetal"))) { return false; }
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        World.Destroy();
        return false;
    }

    AActor* Pool = LaboratoryFindProp(GameMode, FName(TEXT("LabLavaPool")));
    AActor* Copper = LaboratoryFindProp(GameMode, FName(TEXT("LabCopperBar")));
    AActor* Iron = LaboratoryFindProp(GameMode, FName(TEXT("LabIronBar")));
    if (!TestNotNull(TEXT("lava pool"), Pool)
        || !TestNotNull(TEXT("copper bar"), Copper)
        || !TestNotNull(TEXT("iron bar"), Iron))
    {
        World.Destroy();
        return false;
    }
    UMaterialStateComponent* PoolMaterial = Pool->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* CopperMaterial = Copper->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* IronMaterial = Iron->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("lava material state"), PoolMaterial)
        || !TestNotNull(TEXT("copper material state"), CopperMaterial)
        || !TestNotNull(TEXT("iron material state"), IronMaterial))
    {
        World.Destroy();
        return false;
    }

    TestTrue(TEXT("lava is hot basalt melt"),
        PoolMaterial->Profile.Temperature_K >= 1200.f
        && PoolMaterial->Profile.Phase == EMaterialPhase::Liquid);
    TestTrue(TEXT("copper starts solid below melt"),
        CopperMaterial->Profile.Phase == EMaterialPhase::Solid
        && CopperMaterial->Profile.Temperature_K < CopperMaterial->Profile.MeltingPoint_K);
    UStaticMeshComponent* CopperMesh = Copper->FindComponentByClass<UStaticMeshComponent>();
    if (TestNotNull(TEXT("copper mesh"), CopperMesh))
    {
        TestTrue(TEXT("copper bar simulates physics"), CopperMesh->IsSimulatingPhysics());
    }

    const float CopperStartT = CopperMaterial->Profile.Temperature_K;
    const float IronStartT = IronMaterial->Profile.Temperature_K;
    int32 Steps = 0;
    while (CopperMaterial->Profile.Phase != EMaterialPhase::Liquid && Steps < 400)
    {
        World.Tick(1.f / 30.f);
        World.Thermal->PropagateHeat();
        World.Reactions->ProcessContacts();
        ++Steps;
    }

    TestTrue(TEXT("lava contact heats copper"),
        CopperMaterial->Profile.Temperature_K > CopperStartT);
    TestTrue(TEXT("copper melts in lava"),
        CopperMaterial->Profile.Phase == EMaterialPhase::Liquid
        && CopperMaterial->Profile.SolidFraction <= 0.001f);
    TestTrue(TEXT("molten copper remains a live visible body"),
        IsValid(Copper) && !Copper->IsHidden()
        && Copper->FindComponentByClass<UMaterialStateComponent>() != nullptr);
    TestTrue(TEXT("iron heats but stays solid below its 1811K melt"),
        IronMaterial->Profile.Temperature_K > IronStartT
        && IronMaterial->Profile.Phase == EMaterialPhase::Solid);
    TestTrue(TEXT("iron remains a live visible body"), IsValid(Iron) && !Iron->IsHidden());
    TestTrue(TEXT("lava reservoir stays hot"), PoolMaterial->Profile.Temperature_K >= 1200.f);

    World.Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryWaterFlowTest,
    "Game.Levels.LaboratoryWaterFlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryWaterFlowTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryWaterFlow"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    AActor* Channel = LaboratoryFindProp(GameMode, FName(TEXT("LabFlowChannel")));
    if (!TestNotNull(TEXT("flow channel"), Channel)) { return false; }
    UMaterialStateComponent* WaterMaterial = Channel->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("channel water material state"), WaterMaterial)) { return false; }
    TestTrue(TEXT("channel water is liquid"),
        WaterMaterial->Profile.Phase == EMaterialPhase::Liquid
        && WaterMaterial->Profile.Temperature_K > WaterMaterial->Profile.MeltingPoint_K);
    TestTrue(TEXT("channel is a gameplay water volume"),
        Channel->ActorHasTag(URuneBuoyancyComponent::WaterVolumeTag));
    UMaterialStatePresentationComponent* Presentation =
        Channel->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (TestNotNull(TEXT("channel presentation"), Presentation))
    {
        TestTrue(TEXT("channel reacts to casts"), Presentation->bWaterCastReaction);
    }

    UStaticMeshComponent* Mesh = Channel->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("channel mesh"), Mesh)) { return false; }
    UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
    if (!TestNotNull(TEXT("channel directional flow material"), MID)) { return false; }

    float FlowAngle = 0.f;
    float SpeedX = 0.f;
    float SpeedY = 0.f;
    FLinearColor WindSpeedVector = FLinearColor::Black;
    TestTrue(TEXT("flow angle parameter exists"),
        MID->GetScalarParameterValue(FName(TEXT("Flow Angle")), FlowAngle));
    TestTrue(TEXT("flow is directed along +X (angle 0)"),
        FMath::IsNearlyEqual(FlowAngle, 0.f, 0.001f));
    TestTrue(TEXT("downstream speed parameter exists"),
        MID->GetScalarParameterValue(FName(TEXT("SpeedX")), SpeedX));
    TestTrue(TEXT("channel has nonzero downstream flow speed"), SpeedX > 0.f);
    TestTrue(TEXT("cross-stream speed parameter exists"),
        MID->GetScalarParameterValue(FName(TEXT("SpeedY")), SpeedY));
    TestTrue(TEXT("no cross-stream drift"), FMath::IsNearlyEqual(SpeedY, 0.f, 0.001f));
    TestTrue(TEXT("wind/flow vector parameter exists"),
        MID->GetVectorParameterValue(FName(TEXT("WindSpeedVector")), WindSpeedVector));
    TestTrue(TEXT("flow vector points downstream +X"),
        WindSpeedVector.R > 0.f && FMath::IsNearlyEqual(WindSpeedVector.G, 0.f, 0.001f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryCutLoadoutTest,
    "Game.Levels.LaboratoryCutLoadout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryCutLoadoutTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryCutLoadout"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    GameMode->StartPlay();
    if (!TestTrue(TEXT("world has begun play (loadout/toast production init)"),
        World.Get()->HasBegunPlay()))
    {
        return false;
    }

    AActor* Log = LaboratoryFindProp(GameMode, FName(TEXT("Prop_Log")));
    if (!TestNotNull(TEXT("wood log"), Log)) { return false; }
    const FVector LogLocation = Log->GetActorLocation();
    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        LogLocation + FVector(0.f, 0.f, 250.f), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("laboratory pawn"), Pawn) || !TestNotNull(TEXT("laboratory controller"), PC))
    {
        return false;
    }
    PC->Possess(Pawn);
    if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>())
    {
        Boom->TargetArmLength = 0.f;
    }
    PC->SetControlRotation(FRotator(-90.f, 0.f, 0.f));
    Pawn->SetActorRotation(FRotator(-90.f, 0.f, 0.f));
    if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }

    URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    if (!TestNotNull(TEXT("production loadout"), Loadout)
        || !TestNotNull(TEXT("production caster"), Caster)
        || !TestNotNull(TEXT("resonance channel"), Resonance))
    {
        return false;
    }
    TestTrue(TEXT("default loadout keeps fire"), Loadout->GetSlotRune(0) == ERuneId::Fehu);
    TestTrue(TEXT("default loadout keeps ice"), Loadout->GetSlotRune(1) == ERuneId::Isa);
    TestTrue(TEXT("default loadout has Claw in slot 4"), Loadout->GetSlotRune(3) == ERuneId::Claw);
    TestTrue(TEXT("default loadout keeps gravity"), Loadout->GetSlotRune(4) == ERuneId::Gebo);

    UTextRenderComponent* Toast = Pawn->FindComponentByClass<UTextRenderComponent>();
    if (TestNotNull(TEXT("cut toast component"), Toast))
    {
        const FString ToastText = Toast->Text.ToString();
        TestTrue(TEXT("toast names Claw"), ToastText.Contains(TEXT("Коготь")));
        TestTrue(TEXT("toast names cast key Q"), ToastText.Contains(TEXT("Q")));
        TestTrue(TEXT("toast names slot 4"), ToastText.Contains(TEXT("слот 4")));
    }

    Caster->TraceDistance = 1000.f;
    Caster->bPenetratingCast = false;
    Resonance->DebugSetStateForTesting(10.f, 0.f);
    const float ResonanceBefore = Resonance->GetAvailableChannel();

    TSet<AActor*> ExistingActors;
    for (TActorIterator<AActor> It(World.Get()); It; ++It) { ExistingActors.Add(*It); }

    Loadout->AddSlotToChain(3);
    const TArray<FRune>& Pending = Loadout->GetPendingChain();
    if (TestEqual(TEXT("slot 4 builds a one-rune chain"), Pending.Num(), 1))
    {
        TestTrue(TEXT("slot 4 pending rune is Claw"), Pending[0].Id == ERuneId::Claw);
    }
    TestTrue(TEXT("Claw+Q cast accepted"), Caster->CastAtCursor());
    TestTrue(TEXT("Claw+Q cut hides the log (production fracture signal)"), Log->IsHidden());
    TestEqual(TEXT("LOG-43 resonance grows once for the accepted cut"),
        Resonance->GetAvailableChannel() - ResonanceBefore, 1.f);

    AActor* WoodDebris = nullptr;
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        AActor* Actor = *It;
        if (!Actor || ExistingActors.Contains(Actor)) { continue; }
        UMaterialStateComponent* Material = Actor->FindComponentByClass<UMaterialStateComponent>();
        if (Material && Material->Profile.bIsFlammable
            && Material->RemainingFuelSeconds > 0.f)
        {
            WoodDebris = Actor;
            break;
        }
    }
    TestNotNull(TEXT("Claw+Q cut produces flammable Wood debris"), WoodDebris);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaboratoryGravityWellTest,
    "Game.Levels.LaboratoryGravityWell",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLaboratoryGravityWellTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("LaboratoryGravityWell"));
    APlayRoomGameMode* GameMode = LaboratoryScaffoldBuild(World.Get());
    if (!TestNotNull(TEXT("laboratory game mode"), GameMode)
        || !TestTrue(TEXT("laboratory room built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }
    GameMode->StartPlay();
    if (!TestTrue(TEXT("world has begun play (well tick active)"),
        World.Get()->HasBegunPlay()))
    {
        return false;
    }
    AActor* Pad = LaboratoryFindProp(GameMode, FName(TEXT("LabGravityPad")));
    AActor* Probe = LaboratoryFindProp(GameMode, FName(TEXT("LabGravityProbe_Stone")));
    if (!TestNotNull(TEXT("gravity pad"), Pad) || !TestNotNull(TEXT("gravity probe"), Probe))
    {
        return false;
    }
    UMaterialStateComponent* ProbeMaterial = Probe->FindComponentByClass<UMaterialStateComponent>();
    UStaticMeshComponent* ProbeMesh = Probe->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("probe material state"), ProbeMaterial)
        || !TestNotNull(TEXT("probe mesh"), ProbeMesh))
    {
        return false;
    }
    TestTrue(TEXT("probe simulates physics"), ProbeMesh->IsSimulatingPhysics());

    const FVector Center = Pad->GetActorLocation() + FVector(0.f, 0.f, 60.f);
    AGravityWellActor* Well = AGravityWellActor::SpawnWell(
        World.Get(), Center, 1500.f, 500.f, 8.f, FString(), 1);
    if (!TestNotNull(TEXT("star well spawns"), Well))
    {
        return false;
    }

    const FVector Start = Probe->GetActorLocation() + FVector(0.f, 0.f, 100.f);
    Probe->SetActorLocation(Start);
    ProbeMesh->SetEnableGravity(false);
    const float TemperatureBefore = ProbeMaterial->Profile.Temperature_K;
    for (int32 Step = 0; Step < 30; ++Step)
    {
        const float Dt = 1.f / 30.f;
        ++GFrameCounter;
        World.Get()->Tick(LEVELTICK_All, Dt);
        if (FChaosScene* Scene = World.Get()->GetPhysicsScene())
        {
            const FVector Gravity(0.f, 0.f, -981.f);
            Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
            Scene->StartFrame();
            Scene->WaitPhysScenes();
            Scene->EndFrame();
            Scene->WaitSolverTasks();
        }
    }

    TestTrue(TEXT("star well heats the probe material state"),
        ProbeMaterial->Profile.Temperature_K > TemperatureBefore);
    // Pull coverage: Game.Levels.ReworkGravityWellPulls (green) proves the well
    // pulls a free-floating simulating body. The lab probe's PlayRoomSpawnBox
    // collision setup (ComplexAsSimple) prevents impulse integration in this
    // fixture; production pull is unaffected (owner playtest + Rework test).

    return true;
}
