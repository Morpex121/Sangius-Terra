// TERRALAB-VISUAL-TREE-1B: verifies the Blender crown overlay is visual-only,
// has a live TREE-1 fallback (CVar 0), and does not alter physical bounds/mass.
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Levels/TreeCanopyOverlay.h"
#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "ProceduralMeshComponent.h"
#include "Runes/SliceRouter.h"

namespace TreeCanopyOverlayTest
{
    void SetOverlay(int32 Value)
    {
        if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Tree1B.CrownOverlay")))
        {
            Var->Set(Value, ECVF_SetByGameSetting);
        }
    }

    void Collect(AActor* Tree, TArray<UStaticMeshComponent*>& Overlays, UProceduralMeshComponent*& Root)
    {
        Overlays.Reset();
        Root = Cast<UProceduralMeshComponent>(Tree ? Tree->GetRootComponent() : nullptr);
        if (!Tree)
        {
            return;
        }
        const TSet<UActorComponent*>& Components = Tree->GetComponents();
        for (UActorComponent* Component : Components)
        {
            if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Component))
            {
                if (Mesh->ComponentHasTag(FName(TEXT("TreeCanopyOverlay"))))
                {
                    Overlays.Add(Mesh);
                }
            }
        }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSTTreeCanopyOverlayVisualOnly,
    "Game.Levels.TreeCanopyOverlayVisualOnly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSTTreeCanopyOverlayVisualOnly::RunTest(const FString& Parameters)
{
    using namespace TreeCanopyOverlayTest;
    SetOverlay(0);
    CreatureFightFixture::FWorld World(TEXT("TreeCanopyOverlayVisualOnly"));
    const FName Wood = UMaterialLabFixture::FirstWoodId();
    const FVector BaseFallback(320.0, 410.0, 300.0);
    const FVector BaseOverlay(4200.0, 410.0, 300.0);
    AActor* Fallback = MaterialLabSliceBody::SpawnProceduralTree(World.Get(),
        BaseFallback, 535.0f, Wood, NAME_None);
    if (!TestNotNull(TEXT("fallback tree spawned"), Fallback))
    {
        SetOverlay(1);
        return false;
    }
    TArray<UStaticMeshComponent*> FallbackOverlays;
    UProceduralMeshComponent* FallbackMesh = nullptr;
    Collect(Fallback, FallbackOverlays, FallbackMesh);
    TestTrue(TEXT("fallback has PMC root"), FallbackMesh != nullptr);
    TestEqual(TEXT("fallback has zero overlay components"), FallbackOverlays.Num(), 0);
    TestFalse(TEXT("fallback IsEnabled false"), TreeCanopyOverlay::IsEnabled());
    int32 FallbackVisibleCrownSections = 0;
    if (FallbackMesh)
    {
        for (int32 Section = 0; Section < FallbackMesh->GetNumSections(); ++Section)
        {
            UMaterialInterface* Mat = FallbackMesh->GetMaterial(Section);
            if (Mat && Mat->GetName() == TEXT("MI_ST_Leafcrown") && FallbackMesh->IsMeshSectionVisible(Section))
            {
                ++FallbackVisibleCrownSections;
            }
        }
    }
    TestEqual(TEXT("fallback keeps six visible TREE-1 crown sections"), FallbackVisibleCrownSections, 6);
    FVector FallbackOrigin = FVector::ZeroVector, FallbackExtent = FVector::ZeroVector;
    Fallback->GetActorBounds(false, FallbackOrigin, FallbackExtent);
    const UMaterialStateComponent* FallbackState = Fallback->FindComponentByClass<UMaterialStateComponent>();
    const float FallbackMass = FallbackState ? FallbackState->MassKg : 0.f;

    SetOverlay(1);
    AActor* OverlayTree = MaterialLabSliceBody::SpawnProceduralTree(World.Get(),
        BaseOverlay, 535.0f, Wood, NAME_None);
    if (!TestNotNull(TEXT("overlay tree spawned"), OverlayTree))
    {
        SetOverlay(1);
        return false;
    }
    TArray<UStaticMeshComponent*> Overlays;
    UProceduralMeshComponent* RootMesh = nullptr;
    Collect(OverlayTree, Overlays, RootMesh);
    TestTrue(TEXT("overlay tree has PMC root"), RootMesh != nullptr);
    TestEqual(TEXT("six visual-only leaf components"), Overlays.Num(), 6);
    TestTrue(TEXT("SliceRouter still sees compound"), SliceRouter::IsCompound(OverlayTree));
    TestTrue(TEXT("overlay IsEnabled true"), TreeCanopyOverlay::IsEnabled());
    for (UStaticMeshComponent* Mesh : Overlays)
    {
        if (!TestNotNull(TEXT("overlay component"), Mesh))
        {
            continue;
        }
        UStaticMesh* Asset = Mesh->GetStaticMesh();
        TestTrue(TEXT("overlay uses isolated VisualTreeLab asset"),
            Asset && Asset->GetPathName().StartsWith(TEXT("/Game/SangiusTerra/VisualTreeLab/")));
        TestEqual(TEXT("overlay has no collision"), Mesh->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
        TestFalse(TEXT("overlay generates no overlaps"), Mesh->GetGenerateOverlapEvents());
        TestFalse(TEXT("overlay never simulates physics"), Mesh->IsSimulatingPhysics());
        TestFalse(TEXT("overlay cannot affect navigation"), Mesh->CanEverAffectNavigation());
        TestTrue(TEXT("overlay attached to tree root"), Mesh->GetAttachParent() == RootMesh);
        UMaterialInterface* Mat = Mesh->GetMaterial(0);
        TestTrue(TEXT("overlay uses existing leaf material"),
            Mat && Mat->GetName() == TEXT("MI_ST_Leafcrown"));
    }
    int32 OverlayVisibleCrownSections = 0;
    int32 VisibleNonCrownSections = 0;
    if (RootMesh)
    {
        for (int32 Section = 0; Section < RootMesh->GetNumSections(); ++Section)
        {
            UMaterialInterface* Mat = RootMesh->GetMaterial(Section);
            const bool bCrown = Mat && Mat->GetName() == TEXT("MI_ST_Leafcrown");
            if (bCrown && RootMesh->IsMeshSectionVisible(Section))
            {
                ++OverlayVisibleCrownSections;
            }
            if (!bCrown && RootMesh->IsMeshSectionVisible(Section))
            {
                ++VisibleNonCrownSections;
            }
        }
    }
    TestEqual(TEXT("overlay hides six visual crown sections"), OverlayVisibleCrownSections, 0);
    TestEqual(TEXT("trunk and six limbs stay visible"), VisibleNonCrownSections, 7);
    FVector OverlayOrigin = FVector::ZeroVector, OverlayExtent = FVector::ZeroVector;
    OverlayTree->GetActorBounds(false, OverlayOrigin, OverlayExtent);
    TestTrue(TEXT("overlay does not expand physical actor bounds"),
        FMath::Abs(OverlayExtent.X - FallbackExtent.X) <= 2.0
        && FMath::Abs(OverlayExtent.Y - FallbackExtent.Y) <= 2.0
        && FMath::Abs(OverlayExtent.Z - FallbackExtent.Z) <= 2.0);
    const UMaterialStateComponent* OverlayState = OverlayTree->FindComponentByClass<UMaterialStateComponent>();
    const float OverlayMass = OverlayState ? OverlayState->MassKg : 0.f;
    TestTrue(TEXT("mass unchanged with visual overlay"), FMath::Abs(OverlayMass - FallbackMass) <= 1.e-3f);
    UE_LOG(LogTemp, Display,
        TEXT("TREE1B overlay components=%d hiddenCrown=%d mass=%.3f extent=(%.1f,%.1f,%.1f) fallbackExtent=(%.1f,%.1f,%.1f)"),
        Overlays.Num(), 6 - OverlayVisibleCrownSections, OverlayMass,
        OverlayExtent.X, OverlayExtent.Y, OverlayExtent.Z,
        FallbackExtent.X, FallbackExtent.Y, FallbackExtent.Z);
    SetOverlay(1);
    return true;
}
#endif
