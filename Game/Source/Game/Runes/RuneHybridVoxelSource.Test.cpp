#include "RuneHybridVoxelSource.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridVoxelSourceTest, "Game.Runes.Physics.Hybrid.MulticellTopology",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridVoxelSourceTest::RunTest(const FString&)
{
    using namespace RuneHybridVoxelSource;
    const FName Stone(TEXT("Stone")), Metal(TEXT("Metal"));
    FRegion Source;
    EFailure Failure;
    const TArray<FIntVector> Bridge = { FIntVector(-1,0,0), FIntVector(0,0,0), FIntVector(1,0,0),
        FIntVector(-1,1,0), FIntVector(1,1,0) };
    const TArray<FName> Materials = { Stone, Metal, Stone, Stone, Stone };
    if (!TestTrue(TEXT("sparse thin neck admitted"), Create(Bridge, Materials, 10, FVector3d::ZeroVector, Source, Failure)))
    {
        return false;
    }
    TestEqual(TEXT("face connected thin neck"), CountComponents(Source), 1);
    TestTrue(TEXT("composition volume"), FMath::Abs(VolumeCm3(Source, Stone) - 4000) < .001);
    TestTrue(TEXT("neck material volume"), FMath::Abs(VolumeCm3(Source, Metal) - 1000) < .001);
    FPartition Split;
    if (!TestTrue(TEXT("selected plane clips neck inside cell"), Partition(Source, FVector3d::ZeroVector,
        FVector3d(1,0,0), Split, Failure)))
    {
        return false;
    }
    TestEqual(TEXT("negative connected"), CountComponents(Split.Negative), 1);
    TestEqual(TEXT("positive connected"), CountComponents(Split.Positive), 1);
    TestTrue(TEXT("same cell material partition"), FMath::Abs(VolumeCm3(Split.Negative, Metal) - 500) < .001
        && FMath::Abs(VolumeCm3(Split.Positive, Metal) - 500) < .001);
    FPartition Repeated;
    TestTrue(TEXT("directional repeat cut"), Partition(Split.Negative, FVector3d::ZeroVector,
        FVector3d(0,1,0), Repeated, Failure));
    TestTrue(TEXT("repeated conserved source"), FMath::Abs(VolumeCm3(Repeated.Negative)
        + VolumeCm3(Repeated.Positive) + VolumeCm3(Split.Positive) - 5000) < .001);
    TestTrue(TEXT("source immutable"), FMath::Abs(VolumeCm3(Source) - 5000) < .001);
    const int32 Retained = Split.Negative.Cells.Num();
    TestFalse(TEXT("grazing refuses"), Partition(Source, FVector3d(15,0,0), FVector3d(1,0,0), Split, Failure));
    TestEqual(TEXT("refusal output retained"), Split.Negative.Cells.Num(), Retained);
    TArray<FIntVector> Shell;
    TArray<FName> ShellMaterials;
    for (int32 X=-1; X<=1; ++X)
    {
        for (int32 Y=-1; Y<=1; ++Y)
        {
            for (int32 Z=-1; Z<=1; ++Z)
            {
                if (X || Y || Z) { Shell.Add(FIntVector(X,Y,Z)); ShellMaterials.Add(Stone); }
            }
        }
    }
    FRegion Cavity;
    TestTrue(TEXT("hollow shell admitted without solid center"), Create(Shell, ShellMaterials, 10,
        FVector3d::ZeroVector, Cavity, Failure));
    TestEqual(TEXT("cavity stays face connected"), CountComponents(Cavity), 1);
    TestTrue(TEXT("cavity not filled by hull"), FMath::Abs(VolumeCm3(Cavity) - 26000) < .001);
    FPartition CavityCut;
    TestTrue(TEXT("hollow shell directional cut"), Partition(Cavity, FVector3d::ZeroVector,
        FVector3d(1,0,0), CavityCut, Failure));
    TestTrue(TEXT("cut cavity volume retained"), FMath::Abs(VolumeCm3(CavityCut.Negative) - 13000) < .001
        && FMath::Abs(VolumeCm3(CavityCut.Positive) - 13000) < .001);
    FRegion Severed;
    TestTrue(TEXT("removed neck fixture"), Create({FIntVector(-1,0,0), FIntVector(-1,1,0),
        FIntVector(1,0,0), FIntVector(1,1,0)}, {Stone,Stone,Stone,Stone},
        10, FVector3d::ZeroVector, Severed, Failure));
    TestEqual(TEXT("removed thin neck disconnects remote lobes"), CountComponents(Severed), 2);
    FRegion Limited = Source;
    Limited.Boundaries.SetNum(MaxPlanes);
    TestFalse(TEXT("plane budget refuses atomically"), Partition(Limited, FVector3d::ZeroVector,
        FVector3d(1,0,0), Split, Failure));
    TestTrue(TEXT("typed plane capacity"), Failure == EFailure::Capacity);
    TestEqual(TEXT("budget refusal retains output"), Split.Negative.Cells.Num(), Retained);
    FRegion Corners;
    TestTrue(TEXT("corner fixture"), Create({FIntVector(0,0,0), FIntVector(1,1,0)}, {Stone,Stone},
        10, FVector3d::ZeroVector, Corners, Failure));
    TestEqual(TEXT("edge contact is not volumetric connectivity"), CountComponents(Corners), 2);
    FPartition Diagonal;
    TestTrue(TEXT("diagonal retained planes"), Partition(Source, FVector3d(0,5,0),
        FVector3d(1,1,0).GetSafeNormal(), Diagonal, Failure));
    TestTrue(TEXT("oblique composition conservation"), FMath::Abs(VolumeCm3(Diagonal.Negative)
        + VolumeCm3(Diagonal.Positive) - 5000) < .001);
    TestEqual(TEXT("clipped face with zero area disconnects lobes"), CountComponents(Diagonal.Positive), 2);
    TArray<FRegion> Components;
    if (!TestTrue(TEXT("extract disconnected cell sets"), ExtractComponents(Severed, Components, Failure)))
    {
        return false;
    }
    TestEqual(TEXT("two explicit regions"), Components.Num(), 2);
    TestEqual(TEXT("first deterministic seed"), Components[0].Cells[0].Index, FIntVector(-1,0,0));
    TestTrue(TEXT("component material volume preserved"), FMath::Abs(VolumeCm3(Components[0], Stone)
        + VolumeCm3(Components[1], Stone) - 4000) < .001);
    TestTrue(TEXT("clipped connectivity extraction"), ExtractComponents(Diagonal.Positive, Components, Failure));
    TestEqual(TEXT("clipped separated regions"), Components.Num(), 2);
    TestEqual(TEXT("retained clipping history"), Components[0].Boundaries.Num(), 1);
    UE::Geometry::FDynamicMesh3 Surface;
    FKAggregateGeom Collision;
    TestTrue(TEXT("cavity compound staged"), BuildCompound(Cavity, Surface, Collision, Failure));
    TestEqual(TEXT("one hull per occupied cell not one hull for shell"), Collision.ConvexElems.Num(), 26);
    TestTrue(TEXT("exposed shell is closed"), Surface.IsClosed());
    TestTrue(TEXT("no internal coincident faces"), Surface.TriangleCount() < 26*12);
    FRegion Bad = Cavity;
    Bad.Cells[0].Solid.Clear();
    const int32 BeforeTriangles = Surface.TriangleCount();
    TestFalse(TEXT("forged empty solid refuses"), BuildCompound(Bad, Surface, Collision, Failure));
    TestEqual(TEXT("bad compound retains surface"), Surface.TriangleCount(), BeforeTriangles);
    TestEqual(TEXT("bad compound retains collision"), Collision.ConvexElems.Num(), 26);
    TestFalse(TEXT("duplicate sparse cell refused"), Create({FIntVector::ZeroValue,FIntVector::ZeroValue},
        {Stone,Metal}, 10, FVector3d::ZeroVector, Corners, Failure));
    TestEqual(TEXT("bad create retains prior output"), Corners.Cells.Num(), 2);
    return true;
}
#endif
