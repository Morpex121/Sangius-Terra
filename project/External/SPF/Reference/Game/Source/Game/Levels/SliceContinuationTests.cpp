#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/SliceRouter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceContinuationTest, "Game.Levels.SliceContinuation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceContinuationTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("SliceContinuation"));
    UWorld* W = Fixture.Get();
    const FVector Base(620., -290., 500.);
    AActor* Tree = MaterialLabSliceBody::SpawnProceduralTree(W, Base, 535.f, TEXT("Acacia"), NAME_None);
    if (!TestTrue(TEXT("registered tree"), SliceRouter::IsProcedural(Tree))) { return false; }
    auto* State = Tree->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Tree->FindComponentByClass<URunePhysicsComponent>();
    if (!State || !Rune) { AddError(TEXT("missing material or rune body")); return false; }
    State->ApplyHeat(40.f);
    Rune->ApplyContactChargeDelta(12.f);
    const double Mass = State->GetMassKg();
    MaterialLabSliceBody::FSliceCutLedger Ledger;
    if (!TestTrue(TEXT("cut trunk"), SliceRouter::TrySlice(Tree, Base + FVector(0,0,110),
        FVector::UpVector, 11.f, &Ledger))) { return false; }
    TestTrue(TEXT("retired"), Tree->IsHidden() && !CastChecked<UPrimitiveComponent>(
        Tree->GetRootComponent())->IsCollisionEnabled());
    TestTrue(TEXT("source matches live mass"), FMath::Abs(Ledger.MSrcKg - Mass) <= Mass * 1.e-6);
    TestTrue(TEXT("closed"), Ledger.MDustKg >= 0. && FMath::Abs(Ledger.MSumKg - Mass) <= Mass * 1.e-6);
    int32 Chips = 0, Halves = 0;
    double Born = 0.;
    AActor* Lower = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden() || !It->ActorHasTag(TEXT("MaterialLabSlicePiece"))) { continue; }
        TestTrue(TEXT("registered child"), SliceRouter::IsProcedural(*It));
        auto* ChildState = It->FindComponentByClass<UMaterialStateComponent>();
        auto* ChildRune = It->FindComponentByClass<URunePhysicsComponent>();
        if (!ChildState || !ChildRune) { AddError(TEXT("missing child state")); return false; }
        Born += ChildState->GetMassKg();
        TestTrue(TEXT("charge share"), FMath::Abs(ChildRune->GetStoredCharge() -
            Rune->GetStoredCharge() * ChildState->GetMassKg() / Mass) < .001);
        TestTrue(TEXT("thermal surface"), FMath::IsNearlyEqual(ChildState->SurfaceTemperatureK, State->SurfaceTemperatureK));
        if (It->ActorHasTag(TEXT("SliceKerfChip")))
        {
            ++Chips;
            auto* PMC = CastChecked<UProceduralMeshComponent>(It->GetRootComponent());
            const FVector Size = PMC->Bounds.BoxExtent;
            TestTrue(TEXT("elongated chip"), Size.GetMax() > 1.5 * Size.GetMin());
        }
        else
        {
            ++Halves;
            if (!Lower || It->GetActorLocation().Z < Lower->GetActorLocation().Z) { Lower = *It; }
        }
    }
    TestTrue(TEXT("chips exist"), Chips > 0 && Chips == Ledger.ChipCount);
    TestTrue(TEXT("live mass plus dust"), FMath::Abs(Born + Ledger.MDustKg - Mass) <= Mass * 1.e-6);
    if (!TestEqual(TEXT("halves"), Halves, 2)) { return false; }
    auto* HalfRune = Lower->FindComponentByClass<URunePhysicsComponent>();
    const double Before = Lower->FindComponentByClass<UMaterialStateComponent>()->GetMassKg();
    TestFalse(TEXT("below threshold"), HalfRune->ApplyFractureStress(0.f, Base, FVector::UpVector));
    TestTrue(TEXT("fracture stress"), HalfRune->ApplyFractureStress(1.e8f, Base, FVector::UpVector));
    TestTrue(TEXT("retired half"), Lower->IsHidden());
    double After = 0.;
    int32 Children = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("SliceImpactPiece"))) { continue; }
        ++Children;
        auto* Mesh = CastChecked<UProceduralMeshComponent>(It->GetRootComponent());
        const auto* Section = Mesh->GetProcMeshSection(0);
        TestTrue(TEXT("twenty-sided trunk has only two rings of corners"),
            Section && Section->ProcVertexBuffer.Num() == 40);
        TestTrue(TEXT("registered and simulating"), SliceRouter::IsProcedural(*It) &&
            CastChecked<UPrimitiveComponent>(It->GetRootComponent())->IsSimulatingPhysics());
        After += It->FindComponentByClass<UMaterialStateComponent>()->GetMassKg();
    }
    TestEqual(TEXT("impact children"), Children, 2);
    TestTrue(TEXT("impact mass"), FMath::Abs(Before - After) <= Before * 1.e-6);
    for (TActorIterator<ARuneVoxelBlock> It(W); It; ++It) { AddError(TEXT("unexpected voxel")); }
    return true;
}
#endif
