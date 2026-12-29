#include "RuneHybridVoxelSource.h"
#include "RuneHybridPlaneCut.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "DynamicMesh/Operations/MergeCoincidentMeshEdges.h"

namespace RuneHybridVoxelSource
{
namespace
{
constexpr double Tolerance = 1.e-5;

double MeshVolume(const UE::Geometry::FDynamicMesh3& Solid)
{
    double Sum = 0;
    for (int32 Triangle : Solid.TriangleIndicesItr())
    {
        FVector3d A, B, C;
        Solid.GetTriVertices(Triangle, A, B, C);
        Sum += FVector3d::DotProduct(A, FVector3d::CrossProduct(B, C)) / 6;
    }
    return FMath::Abs(Sum);
}

bool FaceConnected(const FRegion& Source, const FIntVector& A, const FIntVector& B)
{
    const FIntVector Delta = B - A;
    if (FMath::Abs(Delta.X) + FMath::Abs(Delta.Y) + FMath::Abs(Delta.Z) != 1)
    {
        return false;
    }
    const FVector3d Center = Source.GridOrigin + (FVector3d(A) + FVector3d(B)) * (.5 * Source.CellSizeCm);
    const FVector3d U = Delta.X ? FVector3d(0,1,0) : FVector3d(1,0,0);
    const FVector3d V = Delta.Z ? FVector3d(0,1,0) : FVector3d(0,0,1);
    const double Half = Source.CellSizeCm * .5;
    TArray<FVector3d> Polygon = { Center-Half*U-Half*V, Center+Half*U-Half*V,
        Center+Half*U+Half*V, Center-Half*U+Half*V };
    for (const FPlane4d& Plane : Source.Boundaries)
    {
        TArray<FVector3d> Clipped;
        Clipped.Reserve(Polygon.Num()+1);
        for (int32 I=0; I<Polygon.Num(); ++I)
        {
            const FVector3d P = Polygon[I];
            const FVector3d Q = Polygon[(I+1)%Polygon.Num()];
            const double Dp = Plane.PlaneDot(P), Dq = Plane.PlaneDot(Q);
            if (Dp <= 0) { Clipped.Add(P); }
            if ((Dp < 0 && Dq > 0) || (Dp > 0 && Dq < 0))
            {
                Clipped.Add(P + (Q-P) * (Dp/(Dp-Dq)));
            }
        }
        Polygon = MoveTemp(Clipped);
        if (Polygon.Num() < 3) { return false; }
    }
    FVector3d Area = FVector3d::ZeroVector;
    for (int32 I=1; I+1<Polygon.Num(); ++I)
    {
        Area += FVector3d::CrossProduct(Polygon[I]-Polygon[0], Polygon[I+1]-Polygon[0]);
    }
    return Area.Length() > Tolerance * Source.CellSizeCm;
}
}

bool Create(const TArray<FIntVector>& Occupied, const TArray<FName>& Materials,
    double CellSizeCm, const FVector3d& GridOrigin, FRegion& Out, EFailure& Failure)
{
    if (Occupied.Num() > MaxCells)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    if (Occupied.IsEmpty() || Occupied.Num() != Materials.Num() || !FMath::IsFinite(CellSizeCm)
        || CellSizeCm < .01 || GridOrigin.ContainsNaN())
    {
        Failure = EFailure::InvalidInput;
        return false;
    }
    FRegion Candidate;
    Candidate.GridOrigin = GridOrigin;
    Candidate.CellSizeCm = CellSizeCm;
    Candidate.Cells.Reserve(Occupied.Num());
    TSet<FIntVector> Seen;
    for (int32 I=0; I<Occupied.Num(); ++I)
    {
        const FIntVector Index = Occupied[I];
        if (Materials[I].IsNone() || Seen.Contains(Index) || FMath::Abs(static_cast<int64>(Index.X)) > 1000000
            || FMath::Abs(static_cast<int64>(Index.Y)) > 1000000 || FMath::Abs(static_cast<int64>(Index.Z)) > 1000000)
        {
            Failure = EFailure::InvalidInput;
            return false;
        }
        Seen.Add(Index);
        UE::Geometry::FGridBoxMeshGenerator Generator;
        Generator.Box = UE::Geometry::FOrientedBox3d(GridOrigin + FVector3d(Index)*CellSizeCm, FVector3d(CellSizeCm*.5));
        Generator.EdgeVertices = UE::Geometry::FIndex3i(2,2,2);
        Generator.Generate();
        FCell Cell;
        Cell.Index = Index;
        Cell.Material = Materials[I];
        Cell.Solid = UE::Geometry::FDynamicMesh3(&Generator);
        Cell.Solid.DiscardAttributes();
        Candidate.Cells.Add(MoveTemp(Cell));
    }
    Out = MoveTemp(Candidate);
    Failure = EFailure::None;
    return true;
}

bool Partition(const FRegion& Source, const FVector3d& Origin, const FVector3d& UnitNormal,
    FPartition& Out, EFailure& Failure)
{
    if (Source.Cells.Num() > MaxCells || Source.Boundaries.Num() >= MaxPlanes)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    if (Source.Cells.IsEmpty() || Origin.ContainsNaN() || UnitNormal.ContainsNaN()
        || FMath::Abs(UnitNormal.SizeSquared()-1) > 1.e-10)
    {
        Failure = EFailure::InvalidInput;
        return false;
    }
    FPartition Candidate;
    Candidate.Negative.GridOrigin = Candidate.Positive.GridOrigin = Source.GridOrigin;
    Candidate.Negative.CellSizeCm = Candidate.Positive.CellSizeCm = Source.CellSizeCm;
    Candidate.Negative.Boundaries = Candidate.Positive.Boundaries = Source.Boundaries;
    const double Offset = FVector3d::DotProduct(Origin, UnitNormal);
    Candidate.Negative.Boundaries.Add(FPlane4d(UnitNormal, Offset));
    Candidate.Positive.Boundaries.Add(FPlane4d(-UnitNormal, -Offset));
    for (const FCell& Cell : Source.Cells)
    {
        bool Negative = false, Positive = false;
        for (int32 Vertex : Cell.Solid.VertexIndicesItr())
        {
            const double Distance = FVector3d::DotProduct(Cell.Solid.GetVertex(Vertex)-Origin, UnitNormal);
            Negative |= Distance < -Tolerance;
            Positive |= Distance > Tolerance;
        }
        if (Negative && Positive)
        {
            RuneHybridPlaneCut::FResult Cut;
            RuneHybridPlaneCut::EFailure CutFailure;
            if (!RuneHybridPlaneCut::Stage(Cell.Solid, Origin, UnitNormal, Tolerance, Cut, CutFailure))
            {
                Failure = EFailure::Geometry;
                return false;
            }
            FCell N, P;
            N.Index = P.Index = Cell.Index;
            N.Material = P.Material = Cell.Material;
            N.Solid = MoveTemp(Cut.Negative);
            P.Solid = MoveTemp(Cut.Positive);
            Candidate.Negative.Cells.Add(MoveTemp(N));
            Candidate.Positive.Cells.Add(MoveTemp(P));
        }
        else if (Negative) { Candidate.Negative.Cells.Add(Cell); }
        else if (Positive) { Candidate.Positive.Cells.Add(Cell); }
        else
        {
            Failure = EFailure::Geometry;
            return false;
        }
    }
    if (Candidate.Negative.Cells.IsEmpty() || Candidate.Positive.Cells.IsEmpty())
    {
        Failure = EFailure::NoSplit;
        return false;
    }
    Out = MoveTemp(Candidate);
    Failure = EFailure::None;
    return true;
}

namespace
{
bool ValidRegion(const FRegion& Source)
{
    if (Source.Cells.IsEmpty() || Source.Cells.Num() > MaxCells || Source.Boundaries.Num() > MaxPlanes
        || !FMath::IsFinite(Source.CellSizeCm) || Source.CellSizeCm < .01 || Source.GridOrigin.ContainsNaN())
    {
        return false;
    }
    for (const FPlane4d& Plane : Source.Boundaries)
    {
        if (Plane.ContainsNaN() || FMath::Abs(FVector3d(Plane.X,Plane.Y,Plane.Z).SizeSquared()-1) > 1.e-10)
        {
            return false;
        }
    }
    TSet<FIntVector> Seen;
    for (const FCell& Cell : Source.Cells)
    {
        if (Seen.Contains(Cell.Index) || Cell.Material.IsNone() || Cell.Solid.VertexCount() < 4
            || !Cell.Solid.IsClosed() || !Cell.Solid.CheckValidity(UE::Geometry::FDynamicMesh3::FValidityOptions(), UE::Geometry::EValidityCheckFailMode::ReturnOnly) || MeshVolume(Cell.Solid) <= Tolerance)
        {
            return false;
        }
        Seen.Add(Cell.Index);
        const FVector3d Center = Source.GridOrigin + FVector3d(Cell.Index)*Source.CellSizeCm;
        for (int32 Vertex : Cell.Solid.VertexIndicesItr())
        {
            const FVector3d Point = Cell.Solid.GetVertex(Vertex);
            if (Point.ContainsNaN() || (Point-Center).GetAbs().GetMax() > Source.CellSizeCm*.5+Tolerance)
            {
                return false;
            }
            for (const FPlane4d& Plane : Source.Boundaries)
            {
                if (Plane.PlaneDot(Point) > Tolerance) { return false; }
            }
        }
        for (int32 Triangle : Cell.Solid.TriangleIndicesItr())
        {
            FVector3d A,B,C;
            Cell.Solid.GetTriVertices(Triangle,A,B,C);
            FVector3d Interior = FVector3d::ZeroVector;
            for (int32 Vertex : Cell.Solid.VertexIndicesItr()) { Interior += Cell.Solid.GetVertex(Vertex); }
            Interior /= Cell.Solid.VertexCount();
            FVector3d Normal = FVector3d::CrossProduct(B-A,C-A).GetSafeNormal();
            if (FVector3d::DotProduct(Interior-A,Normal) > 0) { Normal = -Normal; }
            for (int32 Vertex : Cell.Solid.VertexIndicesItr())
            {
                if (FVector3d::DotProduct(Cell.Solid.GetVertex(Vertex)-A,Normal) > Tolerance)
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool InternalFace(const FRegion& Source, const FCell& Cell, const FVector3d& A,
    const FVector3d& B, const FVector3d& C)
{
    const FVector3d Center = Source.GridOrigin + FVector3d(Cell.Index)*Source.CellSizeCm;
    const double Half = Source.CellSizeCm*.5;
    for (int32 Axis=0; Axis<3; ++Axis)
    {
        for (int32 Sign : {-1,1})
        {
            const double Face = Center[Axis]+Sign*Half;
            if (FMath::Abs(A[Axis]-Face)>Tolerance || FMath::Abs(B[Axis]-Face)>Tolerance
                || FMath::Abs(C[Axis]-Face)>Tolerance) { continue; }
            FIntVector Neighbor = Cell.Index;
            Neighbor[Axis] += Sign;
            for (const FCell& Other : Source.Cells)
            {
                if (Other.Index == Neighbor && FaceConnected(Source,Cell.Index,Neighbor)) { return true; }
            }
        }
    }
    return false;
}
}

bool ExtractComponents(const FRegion& Source, TArray<FRegion>& Out, EFailure& Failure)
{
    if (!ValidRegion(Source)) { Failure = EFailure::InvalidInput; return false; }
    TArray<FRegion> Candidate;
    TSet<int32> Visited;
    for (int32 Seed=0; Seed<Source.Cells.Num(); ++Seed)
    {
        if (Visited.Contains(Seed)) { continue; }
        FRegion Region;
        Region.GridOrigin = Source.GridOrigin;
        Region.CellSizeCm = Source.CellSizeCm;
        Region.Boundaries = Source.Boundaries;
        TArray<int32> Queue;
        Queue.Reserve(Source.Cells.Num());
        Queue.Add(Seed);
        Visited.Add(Seed);
        for (int32 Head=0; Head<Queue.Num(); ++Head)
        {
            Region.Cells.Add(Source.Cells[Queue[Head]]);
            for (int32 Other=0; Other<Source.Cells.Num(); ++Other)
            {
                if (!Visited.Contains(Other) && FaceConnected(Source, Source.Cells[Queue[Head]].Index,
                    Source.Cells[Other].Index))
                {
                    Visited.Add(Other);
                    Queue.Add(Other);
                }
            }
        }
        Candidate.Add(MoveTemp(Region));
    }
    Out = MoveTemp(Candidate);
    Failure = EFailure::None;
    return true;
}

bool BuildCompound(const FRegion& Source, UE::Geometry::FDynamicMesh3& Surface,
    FKAggregateGeom& Collision, EFailure& Failure)
{
    if (!ValidRegion(Source)) { Failure = EFailure::InvalidInput; return false; }
    UE::Geometry::FDynamicMesh3 Mesh;
    FKAggregateGeom Shapes;
    Shapes.ConvexElems.Reserve(Source.Cells.Num());
    for (const FCell& Cell : Source.Cells)
    {
        FKConvexElem Hull;
        Hull.VertexData.Reserve(Cell.Solid.VertexCount());
        for (int32 Vertex : Cell.Solid.VertexIndicesItr())
        {
            Hull.VertexData.Add(FVector(Cell.Solid.GetVertex(Vertex)));
        }
        Hull.UpdateElemBox();
        Shapes.ConvexElems.Add(MoveTemp(Hull));
        TMap<int32,int32> Vertices;
        for (int32 Triangle : Cell.Solid.TriangleIndicesItr())
        {
            FVector3d A,B,C;
            Cell.Solid.GetTriVertices(Triangle,A,B,C);
            if (InternalFace(Source,Cell,A,B,C)) { continue; }
            const UE::Geometry::FIndex3i Old = Cell.Solid.GetTriangle(Triangle);
            UE::Geometry::FIndex3i New;
            for (int32 Corner=0; Corner<3; ++Corner)
            {
                int32* Existing = Vertices.Find(Old[Corner]);
                if (!Existing)
                {
                    New[Corner] = Mesh.AppendVertex(Cell.Solid.GetVertex(Old[Corner]));
                    Vertices.Add(Old[Corner],New[Corner]);
                }
                else { New[Corner] = *Existing; }
            }
            if (Mesh.AppendTriangle(New)<0) { Failure = EFailure::Geometry; return false; }
        }
    }
    UE::Geometry::FMergeCoincidentMeshEdges Weld(&Mesh);
    Weld.MergeVertexTolerance = Tolerance;
    if (!Weld.Apply() || !Mesh.IsClosed() || !Mesh.CheckValidity(UE::Geometry::FDynamicMesh3::FValidityOptions(), UE::Geometry::EValidityCheckFailMode::ReturnOnly)
        || FMath::Abs(MeshVolume(Mesh)-VolumeCm3(Source)) > .01)
    {
        Failure = EFailure::Geometry;
        return false;
    }
    Surface = MoveTemp(Mesh);
    Collision = MoveTemp(Shapes);
    Failure = EFailure::None;
    return true;
}

int32 CountComponents(const FRegion& Source)
{
    if (Source.Cells.IsEmpty()) { return 0; }
    TArray<FRegion> Components;
    EFailure Failure;
    return ExtractComponents(Source,Components,Failure) ? Components.Num() : INDEX_NONE;
}

double VolumeCm3(const FRegion& Source, FName Material)
{
    double Volume = 0;
    for (const FCell& Cell : Source.Cells)
    {
        if (Material.IsNone() || Material == Cell.Material) { Volume += MeshVolume(Cell.Solid); }
    }
    return Volume;
}
}
