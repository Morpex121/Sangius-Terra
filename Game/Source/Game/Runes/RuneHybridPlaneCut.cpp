#include "RuneHybridPlaneCut.h"
#include "Operations/MeshPlaneCut.h"

namespace RuneHybridPlaneCut
{
bool Stage(const UE::Geometry::FDynamicMesh3& Source, const FVector3d& Origin,
    const FVector3d& UnitNormal, double PlaneToleranceCm, FResult& Out, EFailure& Failure)
{
    if (Origin.ContainsNaN() || UnitNormal.ContainsNaN() ||
        !FMath::IsFinite(PlaneToleranceCm) || PlaneToleranceCm <= 0 ||
        FMath::Abs(UnitNormal.SizeSquared() - 1) > 1.e-10)
    {
        Failure = EFailure::InvalidInput;
        return false;
    }
    if (Source.TriangleCount() > MaxInputTriangles)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    if (!Source.IsClosed() || Source.TriangleCount() == 0)
    {
        Failure = EFailure::OpenInput;
        return false;
    }
    bool HasNegative = false, HasPositive = false;
    for (int32 Vertex : Source.VertexIndicesItr())
    {
        const double Distance = FVector3d::DotProduct(Source.GetVertex(Vertex) - Origin, UnitNormal);
        if (!FMath::IsFinite(Distance))
        {
            Failure = EFailure::InvalidInput;
            return false;
        }
        HasNegative |= Distance < -PlaneToleranceCm;
        HasPositive |= Distance > PlaneToleranceCm;
    }
    if (!HasNegative || !HasPositive)
    {
        Failure = EFailure::NoSplit;
        return false;
    }
    FResult Candidate;
    Candidate.Negative.Copy(Source);
    Candidate.Positive.Copy(Source);
    UE::Geometry::FMeshPlaneCut Negative(&Candidate.Negative, Origin, UnitNormal);
    UE::Geometry::FMeshPlaneCut Positive(&Candidate.Positive, Origin, -UnitNormal);
    Negative.PlaneTolerance = Positive.PlaneTolerance = PlaneToleranceCm;
    if (!Negative.Cut() || !Negative.SimpleHoleFill() || !Positive.Cut() || !Positive.SimpleHoleFill())
    {
        Failure = EFailure::CutFailed;
        return false;
    }
    if (Candidate.Negative.TriangleCount() + Candidate.Positive.TriangleCount() > MaxOutputTriangles)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    if (!Candidate.Negative.IsClosed() || !Candidate.Positive.IsClosed())
    {
        Failure = EFailure::OpenOutput;
        return false;
    }
    Out = MoveTemp(Candidate);
    Failure = EFailure::None;
    return true;
}
}
