#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Levels/MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/SliceRouter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainMineralFacetTest, "Game.Terrain.LabMineralFacets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainMineralFacetTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraMineralFacets"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("mode"), Mode)) { return false; }
    Mode->StartPlay();
    Mode->Tick(.26f);
    Mode->Tick(.26f);
    struct FTargetSpec { FName Id; double X, Y; float Height, Radius; };
    const FTargetSpec Targets[] = {
        {TEXT("Granite"), 485, 175, 95, 78}, {TEXT("Basalt"), 590, 295, 55, 53},
        {TEXT("Copper"), 365, -45, 50, 37}
    };
    TSet<int32> Footprints;
    for (const FTargetSpec& Spec : Targets)
    {
        AActor* A = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(Spec.Id)) { A = *It; break; }
        }
        if (!TestNotNull(TEXT("target"), A)) { return false; }
        auto* Mesh = Cast<UProceduralMeshComponent>(A->GetRootComponent());
        auto* State = A->FindComponentByClass<UMaterialStateComponent>();
        auto* Data = UMaterialLabFixture::FindDataById(Spec.Id);
        if (!Mesh || !State || !Data || !Mesh->GetBodySetup() || !Mesh->GetProcMeshSection(0))
        {
            AddError(TEXT("Missing mineral components")); return false;
        }
        TestTrue(TEXT("rune target"), SliceRouter::IsProcedural(A) && Mesh->IsSimulatingPhysics()
            && Mesh->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);
        TestEqual(TEXT("one render section"), Mesh->GetNumSections(), 1);
        const auto& Hulls = Mesh->GetBodySetup()->AggGeom.ConvexElems;
        if (!TestEqual(TEXT("one convex hull"), Hulls.Num(), 1)) { return false; }
        TestTrue(TEXT("no box fallback"), Hulls[0].VertexData.Num() > 8 && Hulls[0].VertexData.Num() <= 64);

        // Weld the duplicated hard-normal render corners and undo UE winding.
        const auto& Section = *Mesh->GetProcMeshSection(0);
        SliceGeometry::FConvexPoly Shape;
        TMap<FIntPoint, int32> Edges;
        for (int32 I = 0; I + 2 < Section.ProcIndexBuffer.Num(); I += 3)
        {
            int32 V[3];
            for (int32 K = 0; K < 3; ++K)
            {
                const auto& Corner = Section.ProcVertexBuffer[Section.ProcIndexBuffer[I + (3 - K) % 3]];
                V[K] = Shape.V.AddUnique(Corner.Position);
                Shape.I.Add(V[K]);
            }
            const FVector N = FVector::CrossProduct(Shape.V[V[1]] - Shape.V[V[0]],
                Shape.V[V[2]] - Shape.V[V[0]]).GetSafeNormal();
            for (int32 K = 0; K < 3; ++K)
            {
                ++Edges.FindOrAdd(FIntPoint(V[K], V[(K+1)%3]));
                const auto& Corner = Section.ProcVertexBuffer[Section.ProcIndexBuffer[I+K]];
                if ((N | Corner.Normal) < .9999) { AddError(TEXT("incorrect facet normal")); return false; }
            }
        }
        for (const auto& Edge : Edges)
        {
            if (Edge.Value != 1 || Edges.FindRef(FIntPoint(Edge.Key.Y, Edge.Key.X)) != 1)
            {
                AddError(TEXT("unpaired or repeated oriented edge")); return false;
            }
        }
        for (int32 I = 0; I < Shape.I.Num(); I += 3)
        {
            const FVector O = Shape.V[Shape.I[I]];
            const FVector N = FVector::CrossProduct(Shape.V[Shape.I[I+1]]-O, Shape.V[Shape.I[I+2]]-O).GetSafeNormal();
            if (N.IsZero()) { AddError(TEXT("degenerate face")); return false; }
            for (const FVector& P : Shape.V)
            {
                if (((P-O) | N) > 1.e-5) { AddError(TEXT("nonconvex facet")); return false; }
            }
        }

        const auto Reference = CompoundGeometry::MakeFrustum(FVector::ZeroVector, FVector::UpVector,
            Spec.Radius, Spec.Radius * .64f, Spec.Height, 7);
        const double Volume = .78 * SliceGeometry::Volume(Reference);
        const double Mass = Volume * 1.e-6 * Data->ToProfile().Density_kgm3;
        const FVector C = SliceGeometry::Centroid(Reference);
        const FVector Origin = A->GetActorLocation();
        TestTrue(TEXT("preserved horizontal anchor"), FMath::Abs(Origin.X - (Spec.X + C.X + .24*C.Z)) < .01
            && FMath::Abs(Origin.Y - (Spec.Y + .78*C.Y)) < .01);
        TestTrue(TEXT("original volume"), FMath::Abs(SliceGeometry::Volume(Shape) - Volume) <= Volume*1.e-6);
        TestTrue(TEXT("catalog mass"), FMath::Abs(State->GetMassKg() - Mass) <= Mass*1.e-6);
        const FBox Bounds(Shape.V);
        TestTrue(TEXT("original height and base"), FMath::Abs(Bounds.GetSize().Z - Spec.Height) < .001
            && FMath::Abs(Origin.Z + Bounds.Min.Z) < .001);
        int32 Foot = 0;
        TSet<int32> Levels;
        for (const FVector& P : Shape.V)
        {
            Levels.Add(FMath::RoundToInt(P.Z * 10.));
            if (FMath::Abs(P.Z - Bounds.Min.Z) < .001) { ++Foot; }
        }
        TestTrue(TEXT("flat support with uneven bevels"), Foot >= 3 && Levels.Num() > 5);
        Footprints.Add(Foot);
        AddInfo(FString::Printf(TEXT("%s corners=%d foot=%d mass=%.6f"), *Spec.Id.ToString(),
            Shape.V.Num(), Foot, State->GetMassKg()));
    }
    TestEqual(TEXT("three distinct base polygons"), Footprints.Num(), 3);
    return true;
}
#endif
