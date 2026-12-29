// Feature 14 (owner VFX improvements): persistent fire/ice VFX must follow the
// material state both ways. Cleanup: a burnt-out / hidden / destroyed body drops
// its fire/ice Niagara (DestroyComponent), nothing lingers. Spread: fire reaches
// neighbours through the EXISTING thermal physics — cast heat enters the enthalpy
// model (UMaterialStateComponent::ApplyHeat, the exact entry point ApplyCast uses
// at RunePhysicsComponent.cpp:152), ThermalPropagationSubsystem::PropagateHeat
// conducts it across real Chaos contacts, MaterialContactReactions ignites bodies
// that reach the threshold, and the per-object presentation manifests their OWN
// fire. No scripted spread radius is added here.

#include "Misc/AutomationTest.h"

#include "MaterialStatePresentationComponent.h"
#include "MaterialStateComponent.h"
#include "MaterialProfile.h"
#include "MaterialContactReactions.h"
#include "ThermalPropagationSubsystem.h"
#include "../Physics/ChemTuning.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    // Unity-blob unique prefix VfxSpread* (anonymous namespaces are NOT isolated
    // between blob files).

    struct FVfxSpreadCubeBody
    {
        AActor* Actor = nullptr;
        UMaterialStateComponent* Material = nullptr;
        UMaterialStatePresentationComponent* Presentation = nullptr;
    };

    // Cube actor with live material state + presentation (FluidBehaviorTests idiom;
    // the fixture world skips component BeginPlay so RefreshState drives it).
    FVfxSpreadCubeBody VfxSpreadSpawnCubeBody(UWorld* World, const FMaterialProfile& Profile)
    {
        FVfxSpreadCubeBody Body;
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!World || !Cube) { return Body; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Body.Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Body.Actor) { return Body; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Body.Actor);
        Body.Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetRelativeScale3D(FVector::OneVector);
        if (UMaterialInterface* Base = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr,
            TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"))))
        {
            Mesh->SetMaterial(0, Base);
        }
        Mesh->RegisterComponent();

        Body.Material = NewObject<UMaterialStateComponent>(Body.Actor);
        Body.Material->Profile = Profile;
        Body.Material->MassKg = 1.f;
        Body.Actor->AddInstanceComponent(Body.Material);
        Body.Material->RegisterComponent();

        Body.Presentation = NewObject<UMaterialStatePresentationComponent>(Body.Actor);
        Body.Actor->AddInstanceComponent(Body.Presentation);
        Body.Presentation->RegisterComponent();
        return Body;
    }

    // RAII physics-enabled test world (FieldInteractionTests idiom): real Chaos
    // resting contacts feed the thermal graph. DestroyWorld first, then context.
    struct FVfxSpreadPhysicsWorld
    {
        TStrongObjectPtr<UWorld> World;

        explicit FVfxSpreadPhysicsWorld(const TCHAR* WorldName)
        {
            const UWorld::InitializationValues Settings = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .ShouldSimulatePhysics(true);
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
                GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
            if (GEngine && World.IsValid())
            {
                FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
                Context.SetCurrentWorld(World.Get());
            }
        }

        ~FVfxSpreadPhysicsWorld()
        {
            if (World.IsValid())
            {
                World->DestroyWorld(false);
                if (GEngine)
                {
                    GEngine->DestroyWorldContext(World.Get());
                }
            }
        }

        UWorld* Get() const { return World.Get(); }
    };

    struct FVfxSpreadContactBody
    {
        AActor* Actor = nullptr;
        UBoxComponent* Shape = nullptr;
        UMaterialStateComponent* Material = nullptr;
        UMaterialStatePresentationComponent* Presentation = nullptr;
    };

    // Physics-enabled box with material state + presentation; bSimulate=false is
    // an immovable static body (FIContactSpawnBox idiom).
    FVfxSpreadContactBody VfxSpreadSpawnContactBox(UWorld* World, const FVector& Location, float HalfExtentCm, bool bSimulate)
    {
        FVfxSpreadContactBody Body;
        Body.Actor = World->SpawnActor<AActor>();
        Body.Shape = NewObject<UBoxComponent>(Body.Actor);
        Body.Actor->SetRootComponent(Body.Shape);
        Body.Shape->SetBoxExtent(FVector(HalfExtentCm));
        Body.Shape->SetMobility(EComponentMobility::Movable);
        Body.Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body.Shape->SetCollisionObjectType(ECC_PhysicsBody);
        Body.Shape->SetCollisionResponseToAllChannels(ECR_Block);
        Body.Shape->RegisterComponent();
        Body.Actor->SetActorLocation(Location);
        if (bSimulate)
        {
            Body.Shape->SetSimulatePhysics(true);
        }
        Body.Material = NewObject<UMaterialStateComponent>(Body.Actor);
        Body.Actor->AddInstanceComponent(Body.Material);
        Body.Material->RegisterComponent();
        Body.Presentation = NewObject<UMaterialStatePresentationComponent>(Body.Actor);
        Body.Actor->AddInstanceComponent(Body.Presentation);
        Body.Presentation->RegisterComponent();
        return Body;
    }

    void VfxSpreadSpawnGround(UWorld* World, const FVector& Location, const FVector& HalfExtents)
    {
        AActor* Ground = World->SpawnActor<AActor>();
        UBoxComponent* GroundShape = NewObject<UBoxComponent>(Ground);
        Ground->SetRootComponent(GroundShape);
        GroundShape->SetBoxExtent(HalfExtents);
        GroundShape->SetMobility(EComponentMobility::Movable);
        GroundShape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        GroundShape->SetCollisionObjectType(ECC_PhysicsBody);
        GroundShape->SetCollisionResponseToAllChannels(ECR_Block);
        GroundShape->RegisterComponent();
        Ground->SetActorLocation(Location);
    }

    void VfxSpreadStepPhysics(UWorld* World, float Seconds)
    {
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        FPhysScene_Chaos* Scene = World->GetPhysicsScene();
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < Steps; ++i)
        {
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                // Proven FI idiom: World->Tick alone does not advance the Chaos
                // solver in a transient test world; drive an explicit scene frame
                // so resting contacts stream every step.
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene)
        {
            Scene->WaitSolverTasks();
        }
    }
}

// Burn-out / hide / state-loss destroy the persistent fire and ice Niagara; a
// thawed body drops its ice. The effect follows the state, never outlives it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVfxCleanupOnBurnoutTest,
    "Game.Materials.VfxCleanupOnBurnout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVfxCleanupOnBurnoutTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("VfxCleanupOnBurnout"));

    // --- Burn-out: burning wood with fire VFX spends its last fuel -> flame gone. ---
    FVfxSpreadCubeBody Burnt = VfxSpreadSpawnCubeBody(World.Get(), MakeWoodProfile());
    if (!TestNotNull(TEXT("burnout body"), Burnt.Actor) || !TestNotNull(TEXT("burnout material"), Burnt.Material)
        || !TestNotNull(TEXT("burnout presentation"), Burnt.Presentation))
    {
        return false;
    }
    Burnt.Material->bIsBurning = true;
    Burnt.Presentation->RefreshState();
    TestTrue(TEXT("burning wood shows fire VFX"), Burnt.Presentation->IsBurningEffectActive());
    Burnt.Material->RemainingFuelSeconds = 0.f;
    Burnt.Material->bIsBurning = false;
    Burnt.Presentation->RefreshState();
    TestFalse(TEXT("burn-out destroys the fire component"), Burnt.Presentation->IsBurningEffectActive());
    TestTrue(TEXT("burnt-out body collapsed (hidden)"), Burnt.Actor->IsHidden());

    // --- Hidden while still burning: the flame must not hang on an invisible body. ---
    FVfxSpreadCubeBody Hidden = VfxSpreadSpawnCubeBody(World.Get(), MakeWoodProfile());
    if (!TestNotNull(TEXT("hidden body"), Hidden.Actor) || !TestNotNull(TEXT("hidden presentation"), Hidden.Presentation))
    {
        return false;
    }
    Hidden.Material->bIsBurning = true;
    Hidden.Presentation->RefreshState();
    TestTrue(TEXT("hidden-case body burns first"), Hidden.Presentation->IsBurningEffectActive());
    Hidden.Actor->SetActorHiddenInGame(true);
    Hidden.Presentation->RefreshState();
    TestFalse(TEXT("hiding the owner destroys the fire component"), Hidden.Presentation->IsBurningEffectActive());
    Hidden.Actor->SetActorHiddenInGame(false);
    Hidden.Presentation->RefreshState();
    TestTrue(TEXT("unhidden burning body regains its fire (state still burning)"),
        Hidden.Presentation->IsBurningEffectActive());

    // --- Material state destroyed while burning: no orphaned flame left behind. ---
    FVfxSpreadCubeBody Orphan = VfxSpreadSpawnCubeBody(World.Get(), MakeWoodProfile());
    if (!TestNotNull(TEXT("orphan body"), Orphan.Actor) || !TestNotNull(TEXT("orphan presentation"), Orphan.Presentation))
    {
        return false;
    }
    Orphan.Material->bIsBurning = true;
    Orphan.Presentation->RefreshState();
    TestTrue(TEXT("orphan-case body burns first"), Orphan.Presentation->IsBurningEffectActive());
    Orphan.Material->DestroyComponent();
    Orphan.Presentation->RefreshState();
    TestFalse(TEXT("destroyed material state drops the fire component"), Orphan.Presentation->IsBurningEffectActive());

    // --- Ice cleanup on thaw: frozen water shows ice, thawed water drops it. ---
    FMaterialProfile Water = MakeWaterProfile();
    Water.Temperature_K = 293.f;
    Water.Phase = EMaterialPhase::Liquid;
    Water.SolidFraction = 0.f;
    FVfxSpreadCubeBody Ice = VfxSpreadSpawnCubeBody(World.Get(), Water);
    if (!TestNotNull(TEXT("water body"), Ice.Actor) || !TestNotNull(TEXT("water material"), Ice.Material)
        || !TestNotNull(TEXT("water presentation"), Ice.Presentation))
    {
        return false;
    }
    for (int32 i = 0; i < 60 && Ice.Material->Profile.SolidFraction < 0.99f; ++i)
    {
        Ice.Material->Profile.AddHeatEnergy(-40000.f, 1.f);
    }
    Ice.Presentation->RefreshState();
    TestTrue(TEXT("frozen water shows ice VFX"), Ice.Presentation->IsFrozenEffectActive());
    for (int32 i = 0; i < 120 && (Ice.Material->Profile.SolidFraction > 0.01f
        || Ice.Material->Profile.Temperature_K <= ChemTuning::WaterFreezeTemperatureK + 0.01f); ++i)
    {
        Ice.Material->Profile.AddHeatEnergy(40000.f, 1.f);
    }
    Ice.Presentation->RefreshState();
    TestFalse(TEXT("thawed water destroys the ice component"), Ice.Presentation->IsFrozenEffectActive());
    return true;
}

// Emergent spread through the existing thermal chain: cast-equivalent heat enters
// the enthalpy model of body A (ApplyHeat — the ApplyCast entry point), contact
// conduction (PropagateHeat/ApplyPair) carries it into resting neighbour B before
// any ignition, the contact ignition authority (ProcessContacts) sets B burning,
// and B's OWN presentation manifests its fire. Burn-out then clears both flames.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVfxThermalSpreadIgnitesNeighborTest,
    "Game.Materials.ThermalSpreadIgnitesNeighbor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVfxThermalSpreadIgnitesNeighborTest::RunTest(const FString& Parameters)
{
    FVfxSpreadPhysicsWorld Fixture(TEXT("VfxThermalSpread"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Test world created"), World)) { return false; }

    // Material-less static ground; contacts with it never become graph edges.
    VfxSpreadSpawnGround(World, FVector(0.f, 0.f, -21.f), FVector(300.f, 300.f, 20.f));

    // Two dry-wood boxes in real face contact (FireSpreads geometry): B rests on A.
    FVfxSpreadContactBody A = VfxSpreadSpawnContactBox(World, FVector(0.f, 0.f, 18.f), 20.f, true);
    FVfxSpreadContactBody B = VfxSpreadSpawnContactBox(World, FVector(2.f, 1.f, 57.f), 20.f, true);
    if (!TestNotNull(TEXT("body A"), A.Actor) || !TestNotNull(TEXT("body B"), B.Actor)
        || !TestNotNull(TEXT("material A"), A.Material) || !TestNotNull(TEXT("material B"), B.Material)
        || !TestNotNull(TEXT("presentation A"), A.Presentation) || !TestNotNull(TEXT("presentation B"), B.Presentation))
    {
        return false;
    }
    A.Material->Profile = MakeWoodProfile();
    B.Material->Profile = MakeWoodProfile();
    A.Material->RemainingFuelSeconds = 2.f;
    B.Material->RemainingFuelSeconds = 2.f;
    const float AmbientB = B.Material->AmbientTemperatureK;

    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    UMaterialContactReactions* Reactions = World->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)
        || !TestNotNull(TEXT("Contact reactions subsystem exists"), Reactions))
    {
        return false;
    }

    // Cast-equivalent heat injection: ApplyHeat is exactly what ApplyCast calls
    // (RunePhysicsComponent.cpp:152); it lands in the enthalpy model that
    // PropagateHeat reads, so cast heat participates in propagation by construction.
    for (int32 Hit = 0; Hit < 40
        && A.Material->Profile.Temperature_K < ChemTuning::WoodIgnitionTemperatureK + 50.f; ++Hit)
    {
        A.Material->ApplyHeat(25.f);
    }
    TestTrue(TEXT("cast heat reaches ignition temperature in the enthalpy model"),
        A.Material->Profile.Temperature_K >= ChemTuning::WoodIgnitionTemperatureK);

    Thermal->PropagateHeat(); // registers the Chaos sim callback before stepping
    VfxSpreadStepPhysics(World, 0.5f); // settle the resting contact

    // One conduction tick BEFORE any ignition: the contact graph carries cast heat
    // from A into B purely through PropagateHeat/ApplyPair (no burning body yet,
    // so the fire-spread assist in ProcessContacts cannot be the cause).
    VfxSpreadStepPhysics(World, 0.25f);
    Thermal->PropagateHeat();
    TestTrue(TEXT("contact conduction pre-heats the neighbour before ignition"),
        B.Material->Profile.Temperature_K > AmbientB + 0.01f);
    TestFalse(TEXT("no ignition before the reaction authority runs (A)"), A.Material->bIsBurning);
    TestFalse(TEXT("no ignition before the reaction authority runs (B)"), B.Material->bIsBurning);

    // Ignition authority: A ignites from its own temperature, B from the hot
    // contact edge — emergent spread, no new radius.
    Reactions->ProcessContacts();
    TestTrue(TEXT("heated wood A ignites"), A.Material->bIsBurning);
    TestTrue(TEXT("neighbour B ignites from thermal contact (emergent spread)"), B.Material->bIsBurning);

    // VFX follows state: each burning body manifests its OWN fire.
    A.Presentation->RefreshState();
    B.Presentation->RefreshState();
    TestTrue(TEXT("ignited A shows its own fire VFX"), A.Presentation->IsBurningEffectActive());
    TestTrue(TEXT("spread-ignited B shows its own fire VFX"), B.Presentation->IsBurningEffectActive());

    // Burn-out clears the spread fire: spend both fuel budgets, then the flames
    // must be destroyed, not left hanging on the charred bodies.
    for (int32 Tick = 0; Tick < 40
        && (A.Material->RemainingFuelSeconds > 0.f || B.Material->RemainingFuelSeconds > 0.f); ++Tick)
    {
        VfxSpreadStepPhysics(World, 0.25f);
        Thermal->PropagateHeat();
        Reactions->ProcessContacts();
    }
    TestFalse(TEXT("A burnt out"), A.Material->bIsBurning);
    TestFalse(TEXT("B burnt out"), B.Material->bIsBurning);
    A.Presentation->RefreshState();
    B.Presentation->RefreshState();
    TestFalse(TEXT("burn-out destroys A's fire component"), A.Presentation->IsBurningEffectActive());
    TestFalse(TEXT("burn-out destroys B's fire component"), B.Presentation->IsBurningEffectActive());
    return true;
}
#endif
