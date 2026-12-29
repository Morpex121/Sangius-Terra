// LOG-44 addendum: metal heated past its fusion plateau melts GRADUALLY — a lava
// skin (M_Lava_Rock) blends in past half melt and the body slumps (sags Z, spreads
// XY) proportional to the molten fraction. Liquid water must never look molten.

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
    // Unity-blob unique prefix. Builds a cube actor with live material state +
    // presentation; the fixture world skips BeginPlay so RefreshState drives it.
    AActor* MoltenTestSpawnBody(UWorld* World, const FMaterialProfile& Profile,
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

    FMaterialProfile MoltenTestMetalProfile()
    {
        FMaterialProfile P = MakeCopperProfile();
        // Give the metal a real fusion plateau so SolidFraction is gradual.
        P.SpecificHeatSolid_JkgK = 385.f;
        P.SpecificHeatLiquid_JkgK = 450.f;
        P.LatentHeatFusion_JPerKg = 270000.f;
        P.Temperature_K = 293.f;
        P.Phase = EMaterialPhase::Solid;
        return P;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoltenMetalGradualTest,
    "Game.Materials.MoltenMetalGradual",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMoltenMetalGradualTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("MoltenMetal"));
    UMaterialStateComponent* Material = nullptr;
    UMaterialStatePresentationComponent* Presentation = nullptr;
    AActor* Body = MoltenTestSpawnBody(World.Get(), MoltenTestMetalProfile(), Material, Presentation);
    if (!TestNotNull(TEXT("molten body"), Body) || !TestNotNull(TEXT("material"), Material)
        || !TestNotNull(TEXT("presentation"), Presentation))
    {
        return false;
    }
    UStaticMeshComponent* Mesh = Body->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("mesh"), Mesh)) { return false; }

    Presentation->RefreshState();
    TestTrue(TEXT("cold metal is not molten"), !Presentation->IsMoltenEffectActive());
    TestTrue(TEXT("cold metal keeps its height"), FMath::IsNearlyEqual(Mesh->GetRelativeScale3D().Z, 1.f, 0.001f));

    // Heat through the fusion plateau; the body must sag gradually before the lava
    // skin fully takes over (partial melt), not jump straight to a molten blob.
    bool bSawPartialSag = false;
    for (int32 i = 0; i < 60 && Material->Profile.SolidFraction > 0.01f; ++i)
    {
        Material->Profile.AddHeatEnergy(40000.f, 1.f);
        Presentation->RefreshState();
        const float MeltFraction = 1.f - Material->Profile.SolidFraction;
        if (MeltFraction > 0.02f && MeltFraction < 0.98f && Mesh->GetRelativeScale3D().Z < 0.999f)
        {
            bSawPartialSag = true;
        }
    }
    TestTrue(TEXT("melting passes through a partial slump"), bSawPartialSag);
    TestTrue(TEXT("fully heated metal is molten"), Presentation->IsMoltenEffectActive());
    TestTrue(TEXT("fully molten metal slumps (Z reduced)"), Mesh->GetRelativeScale3D().Z < 0.8f);
    UMaterialInterface* MoltenMat = Mesh->GetMaterial(0);
    TestTrue(TEXT("molten metal shows the lava skin (M_Lava_Rock)"),
        MoltenMat && MoltenMat->GetName().Contains(TEXT("Lava")));

    // Cool back below the plateau: the base material and shape are restored.
    for (int32 i = 0; i < 80 && Material->Profile.SolidFraction < 0.99f; ++i)
    {
        Material->Profile.AddHeatEnergy(-40000.f, 1.f);
        Presentation->RefreshState();
    }
    TestTrue(TEXT("cooled metal re-solidifies"), Material->Profile.SolidFraction > 0.99f);
    TestTrue(TEXT("cooled metal drops the molten state"), !Presentation->IsMoltenEffectActive());
    UMaterialInterface* RestoredMat = Mesh->GetMaterial(0);
    TestTrue(TEXT("cooled metal restores its base material"),
        RestoredMat && !RestoredMat->GetName().Contains(TEXT("Lava")));
    TestTrue(TEXT("cooled metal restores its height"), FMath::IsNearlyEqual(Mesh->GetRelativeScale3D().Z, 1.f, 0.01f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterNotMoltenTest,
    "Game.Materials.WaterNotMolten",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterNotMoltenTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterNotMolten"));
    FMaterialProfile Water = MakeWaterProfile();
    Water.Temperature_K = 293.f;
    Water.Phase = EMaterialPhase::Liquid;
    UMaterialStateComponent* Material = nullptr;
    UMaterialStatePresentationComponent* Presentation = nullptr;
    AActor* Body = MoltenTestSpawnBody(World.Get(), Water, Material, Presentation);
    if (!TestNotNull(TEXT("water body"), Body) || !TestNotNull(TEXT("presentation"), Presentation))
    {
        return false;
    }
    Presentation->RefreshState();
    TestTrue(TEXT("liquid water is never molten"), !Presentation->IsMoltenEffectActive());
    UStaticMeshComponent* Mesh = Body->FindComponentByClass<UStaticMeshComponent>();
    UMaterialInterface* Mat = Mesh ? Mesh->GetMaterial(0) : nullptr;
    TestTrue(TEXT("liquid water does not glow like lava"),
        Mat && !Mat->GetName().Contains(TEXT("Lava")));
    return true;
}

// LOG-44 addendum: incandescence is f(T) and SEPARATE from the phase-driven flow.
// Hot solid metal glows but holds its shape; only past the fusion plateau does it
// slump and flow. Both must be visible independently.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetalIncandescenceTest,
    "Game.Materials.MetalIncandescence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMetalIncandescenceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("MetalIncandescence"));
    UMaterialStateComponent* Material = nullptr;
    UMaterialStatePresentationComponent* Presentation = nullptr;
    AActor* Body = MoltenTestSpawnBody(World.Get(), MoltenTestMetalProfile(), Material, Presentation);
    if (!TestNotNull(TEXT("body"), Body) || !TestNotNull(TEXT("material"), Material)
        || !TestNotNull(TEXT("presentation"), Presentation))
    {
        return false;
    }
    UStaticMeshComponent* Mesh = Body->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("mesh"), Mesh)) { return false; }

    Presentation->RefreshState();
    TestTrue(TEXT("cold metal does not glow"), !Presentation->IsIncandescentActive());

    // Heat to a hot SOLID (~1000 K, below the 1357 K melt): glow, but shape holds.
    for (int32 i = 0; i < 30 && Material->Profile.Temperature_K < 1000.f; ++i)
    {
        Material->Profile.AddHeatEnergy(40000.f, 1.f);
        Presentation->RefreshState();
    }
    TestTrue(TEXT("hot solid reached below melt"), Material->Profile.Temperature_K >= 1000.f
        && Material->Profile.Phase == EMaterialPhase::Solid);
    TestTrue(TEXT("hot solid incandesces (glow by temperature)"), Presentation->IsIncandescentActive());
    TestTrue(TEXT("hot solid is NOT yet flowing"), !Presentation->IsMoltenEffectActive());
    TestTrue(TEXT("hot solid holds its shape"), FMath::IsNearlyEqual(Mesh->GetRelativeScale3D().Z, 1.f, 0.01f));
    UMaterialInterface* HotMat = Mesh->GetMaterial(0);
    TestTrue(TEXT("hot solid glow is not the lava flow material"),
        HotMat && !HotMat->GetName().Contains(TEXT("Lava")));

    // Continue past the fusion plateau: now it flows (slumps), independent of glow.
    for (int32 i = 0; i < 60 && Material->Profile.SolidFraction > 0.01f; ++i)
    {
        Material->Profile.AddHeatEnergy(40000.f, 1.f);
        Presentation->RefreshState();
    }
    TestTrue(TEXT("past the plateau the melt flows"), Presentation->IsMoltenEffectActive());
    TestTrue(TEXT("flowing melt slumps (Z reduced)"), Mesh->GetRelativeScale3D().Z < 0.8f);
    return true;
}
