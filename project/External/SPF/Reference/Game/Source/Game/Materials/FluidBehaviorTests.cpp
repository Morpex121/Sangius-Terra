// LOG-44 feature 9: universal fluid behavior. Any material in its Liquid phase flows
// (spreads + sags + flow Niagara) — water and cool/low-melt liquids included, not just
// hot metal/stone melt. Freezing restores the shape; hot metal still uses the molten
// path (regression), so fluid and molten never double-apply on the same body.

#include "Misc/AutomationTest.h"

#include "MaterialStatePresentationComponent.h"
#include "MaterialStateComponent.h"
#include "MaterialProfile.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"

namespace
{
    // Unity-blob unique prefix. Builds a cube actor (relative scale 1) with live
    // material state + presentation; the fixture world skips BeginPlay so RefreshState
    // drives it (the component lazily finds Material/Mesh).
    AActor* FluidBehSpawnBody(UWorld* World, const FMaterialProfile& Profile,
        UMaterialStateComponent*& OutMaterial, UMaterialStatePresentationComponent*& OutPresentation)
    {
        OutMaterial = nullptr;
        OutPresentation = nullptr;
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!World || !Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetRelativeScale3D(FVector::OneVector);
        if (UMaterialInterface* Base = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr,
            TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"))))
        {
            Mesh->SetMaterial(0, Base);
        }
        Mesh->RegisterComponent();

        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = Profile;
        Material->MassKg = 1.f;
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();

        UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
        Actor->AddInstanceComponent(Presentation);
        Presentation->RegisterComponent();

        OutMaterial = Material;
        OutPresentation = Presentation;
        return Actor;
    }

    FMaterialProfile FluidBehMetalProfile()
    {
        FMaterialProfile P = MakeCopperProfile();
        // Real fusion plateau so the hot-melt path produces a gradual SolidFraction.
        P.SpecificHeatSolid_JkgK = 385.f;
        P.SpecificHeatLiquid_JkgK = 450.f;
        P.LatentHeatFusion_JPerKg = 270000.f;
        P.Temperature_K = 293.f;
        P.Phase = EMaterialPhase::Solid;
        return P;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluidBehaviorAllLiquidsTest,
    "Game.Materials.FluidBehaviorAllLiquids",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluidBehaviorAllLiquidsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("FluidBehavior"));

    // --- Water at room temperature: Phase==Liquid, SolidFraction==0 -> flows fully. ---
    FMaterialProfile Water = MakeWaterProfile();
    Water.Temperature_K = 293.f;
    Water.Phase = EMaterialPhase::Liquid;
    Water.SolidFraction = 0.f;
    UMaterialStateComponent* Material = nullptr;
    UMaterialStatePresentationComponent* Presentation = nullptr;
    AActor* Body = FluidBehSpawnBody(World.Get(), Water, Material, Presentation);
    if (!TestNotNull(TEXT("water body"), Body) || !TestNotNull(TEXT("material"), Material)
        || !TestNotNull(TEXT("presentation"), Presentation))
    {
        return false;
    }
    UStaticMeshComponent* Mesh = Body->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("mesh"), Mesh)) { return false; }

    Presentation->RefreshState();
    TestTrue(TEXT("liquid water flows (fluid active)"), Presentation->IsFluidActive());
    TestTrue(TEXT("liquid water is NOT molten (fluid is separate from the hot path)"),
        !Presentation->IsMoltenEffectActive());
    const FVector FluidScale = Mesh->GetRelativeScale3D();
    TestTrue(TEXT("liquid water spreads (XY > 1)"), FluidScale.X > 1.01f && FluidScale.Y > 1.01f);
    TestTrue(TEXT("liquid water sags (Z < 1)"), FluidScale.Z < 0.99f);

    // --- Freeze the water: solid fraction -> 1, fluid stops, shape restored. ---
    for (int32 i = 0; i < 60 && Material->Profile.SolidFraction < 0.99f; ++i)
    {
        Material->Profile.AddHeatEnergy(-40000.f, 1.f);
        Presentation->RefreshState();
    }
    TestTrue(TEXT("water fully freezes"), Material->Profile.SolidFraction > 0.99f
        && Material->Profile.Phase == EMaterialPhase::Solid);
    TestTrue(TEXT("frozen water stops flowing"), !Presentation->IsFluidActive());
    const FVector FrozenScale = Mesh->GetRelativeScale3D();
    TestTrue(TEXT("frozen water restores its shape (~1)"),
        FMath::IsNearlyEqual(FrozenScale.X, 1.f, 0.01f)
        && FMath::IsNearlyEqual(FrozenScale.Y, 1.f, 0.01f)
        && FMath::IsNearlyEqual(FrozenScale.Z, 1.f, 0.01f));

    // --- Regression: hot metal melt still flows via the molten path, NOT fluid. ---
    UMaterialStateComponent* MetalMaterial = nullptr;
    UMaterialStatePresentationComponent* MetalPresentation = nullptr;
    AActor* MetalBody = FluidBehSpawnBody(World.Get(), FluidBehMetalProfile(), MetalMaterial, MetalPresentation);
    if (!TestNotNull(TEXT("metal body"), MetalBody) || !TestNotNull(TEXT("metal material"), MetalMaterial)
        || !TestNotNull(TEXT("metal presentation"), MetalPresentation))
    {
        return false;
    }
    UStaticMeshComponent* MetalMesh = MetalBody->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("metal mesh"), MetalMesh)) { return false; }

    for (int32 i = 0; i < 60 && MetalMaterial->Profile.SolidFraction > 0.01f; ++i)
    {
        MetalMaterial->Profile.AddHeatEnergy(40000.f, 1.f);
        MetalPresentation->RefreshState();
    }
    TestTrue(TEXT("metal heated past its plateau is liquid"),
        MetalMaterial->Profile.Phase == EMaterialPhase::Liquid);
    TestTrue(TEXT("hot metal melt flows via the molten path"), MetalPresentation->IsMoltenEffectActive());
    TestTrue(TEXT("hot metal does NOT use the fluid path"), !MetalPresentation->IsFluidActive());
    TestTrue(TEXT("hot metal melt still slumps (Z < 1)"), MetalMesh->GetRelativeScale3D().Z < 0.99f);
    return true;
}
