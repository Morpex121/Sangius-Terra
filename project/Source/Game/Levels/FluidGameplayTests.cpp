// Feature 17 gate (fluid gameplay layer): water INTERACTS. Buoyancy follows
// density (wood floats, stone sinks — Archimedes net force), casts hitting water
// splash/ripple, fire heats toward evaporation (steam), ice freezes through the
// enthalpy phase system (M_Snow overlay). Unity-blob: FluidGame* prefixes, no
// file-scope using-directives, qualified enums.

#include "Misc/AutomationTest.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "PolygonGameMode.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/RuneData.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "NiagaraSystem.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"

namespace
{
    void FluidGameStepPhysics(UWorld* World, float Seconds)
    {
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < Steps; ++i)
        {
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene) { Scene->WaitSolverTasks(); }
    }

    AActor* FluidGameSpawnCube(UWorld* World, const FVector& Center, const FVector& SizeUU, bool bSimulate)
    {
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!World || !Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Center, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetWorldScale3D(SizeUU / 100.f);
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Center);
        if (bSimulate)
        {
            Mesh->SetSimulatePhysics(true);
        }
        return Actor;
    }

    UMaterialStateComponent* FluidGameAddMaterial(AActor* Actor, const FMaterialProfile& Profile, float MassKg)
    {
        if (!Actor) { return nullptr; }
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = Profile;
        Material->MassKg = MassKg;
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        return Material;
    }

    // Tagged overlap water volume (the gameplay half; visual is irrelevant here).
    AActor* FluidGameSpawnWaterVolume(UWorld* World, const FVector& Center, const FVector& SizeUU)
    {
        AActor* Volume = FluidGameSpawnCube(World, Center, SizeUU, false);
        if (!Volume) { return nullptr; }
        FluidGameAddMaterial(Volume, MakeWaterProfile(), 0.f);
        Volume->Tags.Add(URuneBuoyancyComponent::WaterVolumeTag);
        if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Volume->GetRootComponent()))
        {
            Prim->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Prim->SetCollisionResponseToAllChannels(ECR_Overlap);
        }
        return Volume;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluidGameBuoyancyDensityTest,
    "Game.Levels.BuoyancyDensity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluidGameBuoyancyDensityTest::RunTest(const FString& Parameters)
{
    // --- Pure Archimedes: net direction follows density, not the mesh name. ---
    const float G = 981.f;
    TestTrue(TEXT("wood (600) fully submerged: net force UP"),
        URuneBuoyancyComponent::ComputeNetAccelZ(600.f, 1000.f, 1.f, G) > 0.f);
    TestTrue(TEXT("stone (2600) fully submerged: net force DOWN"),
        URuneBuoyancyComponent::ComputeNetAccelZ(2600.f, 1000.f, 1.f, G) < 0.f);
    TestTrue(TEXT("neutral density (1000): net force ~0"),
        FMath::IsNearlyEqual(URuneBuoyancyComponent::ComputeNetAccelZ(1000.f, 1000.f, 1.f, G), 0.f, 0.1f));
    const FBox Water(FVector(-1000, -1000, 0), FVector(1000, 1000, 400));
    TestTrue(TEXT("submerged fraction: fully under = 1"),
        FMath::IsNearlyEqual(URuneBuoyancyComponent::ComputeSubmergedFraction(
            FBox(FVector(-50, -50, 300), FVector(50, 50, 400)), Water), 1.f, 0.001f));
    TestTrue(TEXT("submerged fraction: half under = 0.5"),
        FMath::IsNearlyEqual(URuneBuoyancyComponent::ComputeSubmergedFraction(
            FBox(FVector(-50, -50, 350), FVector(50, 50, 450)), Water), 0.5f, 0.001f));
    TestTrue(TEXT("submerged fraction: above water = 0"),
        URuneBuoyancyComponent::ComputeSubmergedFraction(
            FBox(FVector(-50, -50, 500), FVector(50, 50, 600)), Water) <= 0.f);

    // --- Live bodies in a tagged water volume: wood rises, stone sinks. ---
    CreatureFightFixture::FWorld World(TEXT("BuoyancyDensity"));
    AActor* Volume = FluidGameSpawnWaterVolume(World.Get(), FVector(0, 0, 200), FVector(2000, 2000, 400));
    if (!TestNotNull(TEXT("water volume spawned"), Volume)) { return false; }

    AActor* Wood = FluidGameSpawnCube(World.Get(), FVector(0, 0, 350), FVector(100, 100, 100), true);
    AActor* Stone = FluidGameSpawnCube(World.Get(), FVector(600, 0, 350), FVector(100, 100, 100), true);
    if (!TestNotNull(TEXT("wood body"), Wood) || !TestNotNull(TEXT("stone body"), Stone)) { return false; }
    FluidGameAddMaterial(Wood, MakeWoodProfile(), 0.f);
    FluidGameAddMaterial(Stone, MakeStoneProfile(), 0.f);
    URuneBuoyancyComponent* WoodBuoy = URuneBuoyancyComponent::AddToActor(Wood);
    URuneBuoyancyComponent* StoneBuoy = URuneBuoyancyComponent::AddToActor(Stone);
    if (!TestNotNull(TEXT("wood buoyancy"), WoodBuoy) || !TestNotNull(TEXT("stone buoyancy"), StoneBuoy)) { return false; }

    // First explicit step: buoyancy acceleration direction by density.
    WoodBuoy->StepBuoyancy(1.f / 30.f);
    StoneBuoy->StepBuoyancy(1.f / 30.f);
    TestTrue(TEXT("wood starts in water"), WoodBuoy->IsInWater());
    TestTrue(TEXT("wood buoyancy exceeds gravity (floats)"), WoodBuoy->GetLastBuoyancyAccelZ() > G);
    TestTrue(TEXT("stone buoyancy below gravity (sinks)"), StoneBuoy->GetLastBuoyancyAccelZ() < G);

    const float WoodZ0 = Wood->GetActorLocation().Z;
    const float StoneZ0 = Stone->GetActorLocation().Z;
    // The fixture world does not reliably tick the component; drive buoyancy explicitly
    // each substep (same idiom as ProcessContacts in other production tests).
    {
        constexpr float Dt = 1.f / 30.f;
        FPhysScene_Chaos* Scene = World.Get()->GetPhysicsScene();
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < 45; ++i)
        {
            WoodBuoy->StepBuoyancy(Dt);
            StoneBuoy->StepBuoyancy(Dt);
            World.Get()->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene) { Scene->WaitSolverTasks(); }
    }
    TestTrue(TEXT("wood rose in water (floats by density)"), Wood->GetActorLocation().Z > WoodZ0 + 10.f);
    TestTrue(TEXT("stone fell in water (sinks by density)"), Stone->GetActorLocation().Z < StoneZ0 - 50.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluidGameCastWaterSplashTest,
    "Game.Levels.CastWaterSplash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluidGameCastWaterSplashTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("CastWaterSplash"));
    AActor* Water = FluidGameSpawnCube(World.Get(), FVector(0, 0, 50), FVector(400, 400, 100), false);
    if (!TestNotNull(TEXT("water body"), Water)) { return false; }
    FMaterialProfile WaterProfile = MakeWaterProfile();
    WaterProfile.Temperature_K = 293.f;
    WaterProfile.Phase = EMaterialPhase::Liquid;
    WaterProfile.SolidFraction = 0.f;
    UMaterialStateComponent* Material = FluidGameAddMaterial(Water, WaterProfile, 50.f);
    UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Water);
    Water->AddInstanceComponent(Presentation);
    Presentation->RegisterComponent();
    URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(Water, EMaterialType::Water, 0.5f);
    if (!TestNotNull(TEXT("material"), Material) || !TestNotNull(TEXT("rune physics"), Physics)) { return false; }
    Presentation->EnableWaterCastReaction();

    if(!TestNotNull(TEXT("water splash asset resolves"),Presentation->WaterSplashEffect.LoadSynchronous()) ||
       !TestNotNull(TEXT("water steam asset resolves"),Presentation->WaterSteamEffect.LoadSynchronous())) return false;

    // --- Fire cast: splash + steam Niagara, water heats (enthalpy path). ---
    FRune Fehu; Fehu.Id = ERuneId::Fehu; Fehu.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 0, -1); Ctx.HitPosition = FVector(0, 0, 100);
    const float T0 = Material->Profile.Temperature_K;
    URuneMatrix::CastChainAtActorDetailed(Water, {Fehu}, Ctx);
    TestTrue(TEXT("cast impact counted"), Presentation->GetWaterImpactCount() >= 1);
    TestTrue(TEXT("splash/ripple Niagara spawned on water impact"), Presentation->IsWaterSplashActive());
    TestTrue(TEXT("fire cast spawns steam (evaporation)"), Presentation->IsWaterSteamActive());
    TestTrue(TEXT("fire cast heats the water"), Material->Profile.Temperature_K > T0 + 1.f);

    // --- Ice cast: freezes through the phase system -> M_Snow frost overlay. ---
    FRune Isa; Isa.Id = ERuneId::Isa; Isa.Magnitude = 1.f;
    for (int32 i = 0; i < 4 && Material->Profile.SolidFraction < 0.6f; ++i)
    {
        URuneMatrix::CastChainAtActorDetailed(Water, {Isa}, Ctx);
    }
    TestTrue(TEXT("ice cast freezes the water (solid fraction)"), Material->Profile.SolidFraction > 0.6f);
    TestTrue(TEXT("frozen water manifests the ice effect (M_Snow path)"), Presentation->IsFrozenEffectActive());

    // --- Direct reaction API routes explicit energy through AddHeatEnergy. ---
    const float TBefore = Material->Profile.Temperature_K;
    Presentation->ReactToWaterImpact(EElement::Fire, 50.f * 2090.f * 20.f, FVector(0, 0, 100));
    TestTrue(TEXT("explicit fire energy warms the body (AddHeatEnergy bridge)"),
        Material->Profile.Temperature_K > TBefore + 5.f);
    TestTrue(TEXT("direct impact also splashes"), Presentation->GetWaterImpactCount() >= 3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluidGamePolygonWiringTest,
    "Game.Levels.FluidPolygonWiring",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluidGamePolygonWiringTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("FluidPolygonWiring"));
    APolygonGameMode* GameMode = World.Get() ? World.Get()->SpawnActor<APolygonGameMode>() : nullptr;
    if (!TestNotNull(TEXT("polygon game mode"), GameMode) || !TestTrue(TEXT("polygon built"), GameMode->BuildPolygon()))
    {
        return false;
    }
    int32 WaterVolumes = 0;
    int32 ReactiveSurfaces = 0;
    int32 BuoyantBodies = 0;
    for (const FPolygonProp& Prop : GameMode->GetProps())
    {
        AActor* Actor = Prop.Actor.Get();
        if (!Actor) { continue; }
        if (Actor->Tags.Contains(URuneBuoyancyComponent::WaterVolumeTag))
        {
            ++WaterVolumes;
            if (UMaterialStatePresentationComponent* Presentation = Actor->FindComponentByClass<UMaterialStatePresentationComponent>())
            {
                if (Presentation->bWaterCastReaction) { ++ReactiveSurfaces; }
            }
        }
        if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
        {
            if (Prim->IsSimulatingPhysics() && Actor->FindComponentByClass<URuneBuoyancyComponent>())
            {
                ++BuoyantBodies;
            }
        }
    }
    TestEqual(TEXT("river + lake are tagged water volumes"), WaterVolumes, 2);
    TestEqual(TEXT("both water surfaces react to casts"), ReactiveSurfaces, 2);
    TestTrue(TEXT("simulating polygon bodies carry buoyancy"), BuoyantBodies >= 5);
    return true;
}
