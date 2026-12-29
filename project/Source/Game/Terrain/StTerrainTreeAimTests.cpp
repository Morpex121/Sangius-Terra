#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainTreeAim.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainTreeReturnTest, "Game.Terrain.TreeAimReturn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStTerrainTreeReturnTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("TreeAimReturn"));
    if (!TestNotNull(TEXT("world"), World.Get())) return false;
    auto* Terrain = World.Get()->SpawnActor<AStTerrainWorld>();
    if (!TestNotNull(TEXT("terrain"), Terrain)) return false;
    Terrain->Seed = 1337;
    Terrain->RadiusM = 512.f;
    Terrain->BuildWorld();
    Terrain->MaxChunkRebuildsPerCall = 64;
    Terrain->IsmStepBudgetMs = 1000.f;
    auto Focus = [Terrain](FVector Point)
    {
        for (int32 I = 0; I < 32; ++I)
        {
            Terrain->UpdateFocus(Point);
            if (!Terrain->NumPendingRebuilds()) break;
        }
    };
    FVector Home = FVector::ZeroVector;
    for (int32 L = 0; L < Terrain->NumIsmLayers(); ++L)
    {
        FString Pool;
        StTerrain::ELodRing Ring{};
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(L, Pool, Ring, Count) || Pool != TEXT("tree") || !Count) continue;
        FTransform X;
        if (Terrain->GetIsmComponent(L)->GetInstanceTransform(0, X, true))
        {
            Home = X.GetLocation();
            break;
        }
    }
    Focus(Home);
    FVector Start, End;
    StTerrainTreeAim::FTarget First;
    for (int32 L = 0; L < Terrain->NumIsmLayers(); ++L)
    {
        FString Pool;
        StTerrain::ELodRing Ring{};
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(L, Pool, Ring, Count) || Pool != TEXT("tree")
            || Ring != StTerrain::ELodRing::Near || !Count) continue;
        auto* Mesh = Terrain->GetIsmComponent(L);
        FTransform X;
        if (!Mesh->GetInstanceTransform(0, X, true)) continue;
        const FBox B = Mesh->GetStaticMesh()->GetBoundingBox();
        const double H = B.GetSize().Z;
        End = X.TransformPosition(FVector(0, 0, B.Min.Z + .2 * H));
        Start = End - X.TransformVector(FVector(.15 * H, 0, 0));
        if (StTerrainTreeAim::Trace(*Terrain, Start, End, First)) break;
    }
    if (!TestFalse(TEXT("near tree selected"), First.Id.IsEmpty())) return false;
    StTerrainTreeAim::FTarget Other;
    TestFalse(TEXT("ray clipped before trunk"), StTerrainTreeAim::Trace(*Terrain, Start,
        FMath::Lerp(Start, First.Point, .5), Other));
    const FVector Away = -End.GetSafeNormal2D() * 40000.;
    Focus(Away);
    TestFalse(TEXT("unloaded tree not selectable"), StTerrainTreeAim::Trace(*Terrain, Start, End, Other));
    for (int32 L = 0; L < Terrain->NumIsmLayers(); ++L)
    {
        FString Pool;
        StTerrain::ELodRing Ring{};
        int32 Count = 0;
        if (!Terrain->GetIsmLayerInfo(L, Pool, Ring, Count) || Pool != TEXT("tree")) continue;
        FTransform X;
        for (int32 I = 0; I < Count; ++I)
        {
            if (Terrain->GetIsmComponent(L)->GetInstanceTransform(I, X, true) &&
                X.GetLocation().Equals(First.Transform.GetLocation(), .01))
            {
                AddError(TEXT("original tree still resident in another ring"));
                return false;
            }
        }
    }
    Focus(Home);
    if (!TestTrue(TEXT("return hit"), StTerrainTreeAim::Trace(*Terrain, Start, End, Other))) return false;
    TestEqual(TEXT("stable key"), Other.Id, First.Id);
    TestTrue(TEXT("same trunk"), Other.Point.Equals(First.Point, .01));
    AddInfo(FString::Printf(TEXT("TreeAimReturn id=%s point=%s"), *First.Id, *Other.Point.ToString()));
    const int32 Before = Other.Component->GetInstanceCount();
    FHitResult Hit;
    TestFalse(TEXT("blocked ray cannot promote"), Terrain->ActivateTreeOnRay(Start,
        FMath::Lerp(Start, Other.Point, .5), Hit));
    TestEqual(TEXT("unchanged source on miss"), Other.Component->GetInstanceCount(), Before);
    if (!TestTrue(TEXT("physical trunk hit"), Terrain->ActivateTreeOnRay(Start, End, Hit))) return false;
    TestTrue(TEXT("tree carries ID"), Hit.GetActor() && Hit.GetActor()->ActorHasTag(FName(*First.Id)));
    TestTrue(TEXT("live collision"), Hit.GetComponent() && Hit.GetComponent()->IsSimulatingPhysics());
    TestEqual(TEXT("one source retired"), Other.Component->GetInstanceCount(), Before - 1);
    TestFalse(TEXT("no duplicate on immediate ray"), Terrain->ActivateTreeOnRay(Start, End, Hit));
    Focus(Away);
    Focus(Home);
    TestFalse(TEXT("no ISM after streaming"), StTerrainTreeAim::Trace(*Terrain, Start, End, Other));
    TestTrue(TEXT("original active body remains"), IsValid(Hit.GetActor()));
    return true;
}
#endif
