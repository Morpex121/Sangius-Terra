#include "RuneHybridPlaneCut.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
double PlaneCutVolume(const UE::Geometry::FDynamicMesh3& Mesh)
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
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridCutGeometry, "Game.Runes.Physics.Hybrid.PlaneCutGeometry",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridCutGeometry::RunTest(const FString&)
{
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(50, 50, 50));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    const UE::Geometry::FDynamicMesh3 Source(&Generator);
    RuneHybridPlaneCut::FResult Result;
    RuneHybridPlaneCut::EFailure Failure;
    const bool Cut = RuneHybridPlaneCut::Stage(Source, FVector3d::ZeroVector, FVector3d(1, 0, 0), 1.e-5, Result, Failure);
    TestTrue(TEXT("generated closed cube cut"), Cut);
    if (Cut)
    {
        TestTrue(TEXT("both surfaces closed"), Result.Negative.IsClosed() && Result.Positive.IsClosed());
        TestTrue(TEXT("half volume"), FMath::Abs(PlaneCutVolume(Result.Negative) - 500000) < .01);
        TestTrue(TEXT("complete partition volume"), FMath::Abs(PlaneCutVolume(Result.Negative) + PlaneCutVolume(Result.Positive) - PlaneCutVolume(Source)) < .01);
        const int32 PreviousTriangles = Result.Negative.TriangleCount();
        TestFalse(TEXT("outside cut rejected"), RuneHybridPlaneCut::Stage(Source, FVector3d(100, 0, 0), FVector3d(1, 0, 0), 1.e-5, Result, Failure));
        TestEqual(TEXT("failure preserves prior result"), Result.Negative.TriangleCount(), PreviousTriangles);
        RuneHybridPlaneCut::FResult Repeated;
        TestTrue(TEXT("repeat cut on child"), RuneHybridPlaneCut::Stage(Result.Negative, FVector3d::ZeroVector, FVector3d(0, 1, 0), 1.e-5, Repeated, Failure));
    }
    const FVector3d Normals[] = {FVector3d(1, 1, 1).GetSafeNormal(), FVector3d(1, 2, -1).GetSafeNormal()};
    for (const FVector3d& Normal : Normals)
    {
        RuneHybridPlaneCut::FResult Oblique;
        TestTrue(TEXT("offset oblique cut"), RuneHybridPlaneCut::Stage(Source, FVector3d(7, -3, 2), Normal, 1.e-5, Oblique, Failure));
        TestTrue(TEXT("oblique complete partition volume"), FMath::Abs(PlaneCutVolume(Oblique.Negative) + PlaneCutVolume(Oblique.Positive) - PlaneCutVolume(Source)) < .01);
        for (int32 Vertex : Oblique.Negative.VertexIndicesItr())
        { TestTrue(TEXT("negative child respects selected plane"), FVector3d::DotProduct(Oblique.Negative.GetVertex(Vertex) - FVector3d(7, -3, 2), Normal) <= 2.e-5); }
        for (int32 Vertex : Oblique.Positive.VertexIndicesItr())
        { TestTrue(TEXT("positive child respects selected plane"), FVector3d::DotProduct(Oblique.Positive.GetVertex(Vertex) - FVector3d(7, -3, 2), Normal) >= -2.e-5); }
    }
    TestFalse(TEXT("nonunit normal rejected"), RuneHybridPlaneCut::Stage(Source, FVector3d::ZeroVector, FVector3d(2, 0, 0), 1.e-5, Result, Failure));
    TestTrue(TEXT("source unchanged"), Source.IsClosed() && Source.TriangleCount() == 12);
    return true;
}
#endif
