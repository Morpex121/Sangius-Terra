// D6 Variant A gate: procedural slicing ALONG the aim cut line produces N>2 real
// closed fragments (sequential plane cuts, not voxels / not GC clustering), and
// spawned fragment actors carry the target material + LIVE thermal/charge/phase
// state via URunePhysicsComponent::InheritThermalState. Source geometry is the D6
// production box region (FGridBoxMeshGenerator); arbitrary static-mesh sources are
// blocked (CPU access + seam-split open topology), documented in RuneHybridSliceCut.h.
// Unity discipline (AGENTS §3): SliceCut-prefixed helpers, unique test class names,
// no file-scope using-directives, qualified EFailure.

#include "Misc/AutomationTest.h"
#include "RuneHybridSliceCut.h"
#include "RunePhysicsComponent.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
static double SliceCutTestVolume(const UE::Geometry::FDynamicMesh3& Mesh)
{
    double Sum = 0;
    for (int32 Triangle : Mesh.TriangleIndicesItr())
    {
        FVector3d A, B, C;
        Mesh.GetTriVertices(Triangle, A, B, C);
        Sum += FVector3d::DotProduct(A, FVector3d::CrossProduct(B, C)) / 6;
    }
    return FMath::Abs(Sum);
}

static FVector3d SliceCutTestCentroid(const UE::Geometry::FDynamicMesh3& Mesh)
{
    FVector3d Sum = FVector3d::ZeroVector;
    int32 Count = 0;
    for (int32 Vertex : Mesh.VertexIndicesItr())
    {
        Sum += Mesh.GetVertex(Vertex);
        ++Count;
    }
    return Count > 0 ? Sum / Count : FVector3d::ZeroVector;
}

static UE::Geometry::FDynamicMesh3 SliceCutTestBox()
{
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(50, 50, 50));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    return UE::Geometry::FDynamicMesh3(&Generator);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSliceCutAlongLineTest, "Game.Runes.SliceCutAlongLine",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneSliceCutAlongLineTest::RunTest(const FString&)
{
    const UE::Geometry::FDynamicMesh3 Source = SliceCutTestBox();
    const FVector3d Origin = FVector3d::ZeroVector;
    const FVector3d AimNormal(0, 0, 1);
    const FVector3d LineDir(1, 0, 0);
    TArray<UE::Geometry::FDynamicMesh3> Fragments;
    RuneHybridSliceCut::EFailure Failure = RuneHybridSliceCut::EFailure::None;
    const bool Sliced = RuneHybridSliceCut::SliceAlongLine(Source, Origin, AimNormal, LineDir,
        4, 1.e-5, Fragments, Failure);
    if (!TestTrue(TEXT("box sliced along cut line"), Sliced)) { return false; }
    if (!TestTrue(TEXT("more than two fragments"), Fragments.Num() > 2)) { return false; }
    TestEqual(TEXT("requested fragment count"), Fragments.Num(), 4);
    double VolumeSum = 0;
    double FirstAlong = 0;
    double PreviousAlong = -TNumericLimits<double>::Max();
    for (int32 I = 0; I < Fragments.Num(); ++I)
    {
        const UE::Geometry::FDynamicMesh3& Fragment = Fragments[I];
        if (!TestTrue(TEXT("fragment closed"), Fragment.IsClosed())) { return false; }
        if (!TestTrue(TEXT("fragment has triangles"), Fragment.TriangleCount() > 0)) { return false; }
        VolumeSum += SliceCutTestVolume(Fragment);
        // Strip I owns [Min + Span*I/N, Min + Span*(I+1)/N] along the cut line.
        const double Low = -50 + 100.0 * I / 4;
        const double High = -50 + 100.0 * (I + 1) / 4;
        for (int32 Vertex : Fragment.VertexIndicesItr())
        {
            const double Along = FVector3d::DotProduct(Fragment.GetVertex(Vertex) - Origin, LineDir);
            if (!TestTrue(TEXT("fragment stays inside its strip along the line"),
                Along >= Low - 1.e-3 && Along <= High + 1.e-3)) { return false; }
        }
        const double CentroidAlong = FVector3d::DotProduct(SliceCutTestCentroid(Fragment) - Origin, LineDir);
        TestTrue(TEXT("centroids advance along the cut line"), CentroidAlong > PreviousAlong + 1.0);
        if (I == 0) { FirstAlong = CentroidAlong; }
        PreviousAlong = CentroidAlong;
    }
    TestTrue(TEXT("centroids span the cut line"), PreviousAlong - FirstAlong > 50.0);
    // Vertex-average centroids depend on cut-cap triangulation, so assert the first
    // fragment sits in the first strip and the last in the final strip (robust range,
    // not a fragile exact midpoint). The per-vertex strip bounds above already pin geometry.
    TestTrue(TEXT("first centroid in the first strip"), FirstAlong >= -50.0 - 1.e-3 && FirstAlong <= -25.0 + 1.e-3);
    TestTrue(TEXT("last centroid in the final strip"), PreviousAlong >= 25.0 - 1.e-3 && PreviousAlong <= 50.0 + 1.e-3);
    TestTrue(TEXT("partition volume conserved"), FMath::Abs(VolumeSum - 1000000) < 0.01);
    TestTrue(TEXT("source unchanged"), Source.IsClosed() && Source.TriangleCount() == 12);

    // Oblique cut line inside the aim plane: same guarantees.
    const FVector3d ObliqueDir = FVector3d(1, 1, 0).GetSafeNormal();
    TArray<UE::Geometry::FDynamicMesh3> Oblique;
    TestTrue(TEXT("oblique line slice"), RuneHybridSliceCut::SliceAlongLine(Source, Origin, AimNormal,
        ObliqueDir, 3, 1.e-5, Oblique, Failure));
    TestEqual(TEXT("oblique fragment count"), Oblique.Num(), 3);
    double ObliqueVolume = 0;
    double ObliquePrevious = -TNumericLimits<double>::Max();
    for (const UE::Geometry::FDynamicMesh3& Fragment : Oblique)
    {
        TestTrue(TEXT("oblique fragment closed"), Fragment.IsClosed() && Fragment.TriangleCount() > 0);
        ObliqueVolume += SliceCutTestVolume(Fragment);
        const double Along = FVector3d::DotProduct(SliceCutTestCentroid(Fragment), ObliqueDir);
        TestTrue(TEXT("oblique centroids advance"), Along > ObliquePrevious + 1.0);
        ObliquePrevious = Along;
    }
    TestTrue(TEXT("oblique volume conserved"), FMath::Abs(ObliqueVolume - 1000000) < 0.01);

    // Typed guards; a refusal must preserve the prior result.
    const int32 KeepCount = Fragments.Num();
    TestFalse(TEXT("single fragment refused"), RuneHybridSliceCut::SliceAlongLine(Source, Origin,
        AimNormal, LineDir, 1, 1.e-5, Fragments, Failure));
    TestEqual(TEXT("refusal preserves fragments"), Fragments.Num(), KeepCount);
    TestTrue(TEXT("single fragment typed"), Failure == RuneHybridSliceCut::EFailure::InvalidInput);
    TestFalse(TEXT("line outside aim plane refused"), RuneHybridSliceCut::SliceAlongLine(Source, Origin,
        AimNormal, FVector3d(1, 0, 1).GetSafeNormal(), 4, 1.e-5, Fragments, Failure));
    TestTrue(TEXT("nonperpendicular typed"), Failure == RuneHybridSliceCut::EFailure::InvalidInput);
    TestFalse(TEXT("sliver tolerance refused"), RuneHybridSliceCut::SliceAlongLine(Source, Origin,
        AimNormal, LineDir, 32, 10.0, Fragments, Failure));
    TestTrue(TEXT("sliver typed NoSplit"), Failure == RuneHybridSliceCut::EFailure::NoSplit);
    const UE::Geometry::FDynamicMesh3 Empty;
    TestFalse(TEXT("open/empty source refused"), RuneHybridSliceCut::SliceAlongLine(Empty, Origin,
        AimNormal, LineDir, 4, 1.e-5, Fragments, Failure));
    TestTrue(TEXT("empty typed OpenInput"), Failure == RuneHybridSliceCut::EFailure::OpenInput);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSliceCutFragmentActorsTest, "Game.Runes.SliceCutFragmentActors",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneSliceCutFragmentActorsTest::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("SliceCutFragments"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid())
    {
        AddError(TEXT("isolated physics world unavailable"));
        return false;
    }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };

    // Heated source: live temperature/charge/phase that fragments must inherit.
    AActor* SourceActor = World->SpawnActor<AActor>();
    URunePhysicsComponent* SourcePhys = SourceActor
        ? URunePhysicsComponent::AddToActor(SourceActor, EMaterialType::Stone, 0.f) : nullptr;
    if (!TestNotNull(TEXT("source physics"), SourcePhys)) { return false; }
    SourcePhys->ApplyContactHeatDelta(100.f);
    SourcePhys->AmbientTemperature = SourcePhys->GetTemperature();
    SourcePhys->ApplyContactChargeDelta(5.f);
    SourcePhys->GetMaterialProfile().Temperature_K = SourcePhys->GetTemperature();
    SourcePhys->GetMaterialProfile().Phase = EMaterialPhase::Liquid;
    const float SourceTemp = SourcePhys->GetTemperature();
    if (!TestTrue(TEXT("source heated above ambient"), SourceTemp > 390.f)) { return false; }

    UMaterialInterface* Material = NewObject<UMaterial>(GetTransientPackage());
    const UE::Geometry::FDynamicMesh3 Source = SliceCutTestBox();
    TArray<UE::Geometry::FDynamicMesh3> Fragments;
    RuneHybridSliceCut::EFailure Failure = RuneHybridSliceCut::EFailure::None;
    if (!TestTrue(TEXT("production box sliced"), RuneHybridSliceCut::SliceAlongLine(Source,
        FVector3d::ZeroVector, FVector3d(0, 0, 1), FVector3d(1, 0, 0), 4, 1.e-5, Fragments, Failure)))
    {
        return false;
    }
    for (int32 I = 0; I < Fragments.Num(); ++I)
    {
        RuneHybridSliceCut::FFragment Spawned;
        const FTransform Transform(FRotator::ZeroRotator, FVector(0, 0, 200 + I * 120));
        if (!TestTrue(TEXT("fragment actor spawned"), RuneHybridSliceCut::SpawnFragment(World.Get(),
            Fragments[I], Transform, Material, 2.5, SourcePhys, Spawned, Failure))) { return false; }
        if (!TestNotNull(TEXT("fragment body"), Spawned.Body)
            || !TestNotNull(TEXT("fragment physics"), Spawned.Physics)) { return false; }
        TestTrue(TEXT("fragment simulates native physics"), Spawned.Body->IsSimulatingPhysics());
        TestEqual(TEXT("fragment carries target material"), Spawned.Body->GetMaterial(0), Material);
        TestTrue(TEXT("fragment inherits live temperature"),
            FMath::IsNearlyEqual(Spawned.Physics->GetTemperature(), SourceTemp, 0.01f));
        TestTrue(TEXT("fragment temperature is hot, not nominal"), Spawned.Physics->GetTemperature() > 390.f);
        TestEqual(TEXT("fragment inherits material profile"), Spawned.Physics->GetProfile().Material,
            SourcePhys->GetProfile().Material);
        TestTrue(TEXT("fragment inherits stored charge"),
            FMath::IsNearlyEqual(Spawned.Physics->GetStoredCharge(), SourcePhys->GetStoredCharge(), 0.01f));
        TestTrue(TEXT("fragment inherits material phase"),
            Spawned.Physics->GetMaterialProfile().Phase == SourcePhys->GetMaterialProfile().Phase);
        TestTrue(TEXT("fragment inherits material temperature"),
            FMath::IsNearlyEqual(Spawned.Physics->GetMaterialProfile().Temperature_K,
                SourcePhys->GetMaterialProfile().Temperature_K, 0.01f));
    }
    // Null thermal source: nominal profile, no inheritance, still a valid body.
    RuneHybridSliceCut::FFragment Nominal;
    TestTrue(TEXT("nominal fragment spawns"), RuneHybridSliceCut::SpawnFragment(World.Get(), Fragments[0],
        FTransform(FRotator::ZeroRotator, FVector(500, 0, 200)), Material, 2.5, nullptr, Nominal, Failure));
    if (TestNotNull(TEXT("nominal physics"), Nominal.Physics))
    {
        TestTrue(TEXT("nominal temperature stays ambient"),
            FMath::IsNearlyEqual(Nominal.Physics->GetTemperature(), RunePhysicsTuning::DefaultAmbientTemperatureK, 0.01f));
    }
    return true;
}
#endif
