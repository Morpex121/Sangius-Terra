#include "RuneHybridSliceCut.h"
#include "RuneHybridPlaneCut.h"
#include "RunePhysicsComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConvexElem.h"

namespace RuneHybridSliceCut
{
bool SliceAlongLine(const UE::Geometry::FDynamicMesh3& Source, const FVector3d& CutOrigin,
    const FVector3d& CutNormal, const FVector3d& CutLineDir, int32 NumFragments, double Tolerance,
    TArray<UE::Geometry::FDynamicMesh3>& OutFragments, EFailure& Failure)
{
    if (CutOrigin.ContainsNaN() || CutNormal.ContainsNaN() || CutLineDir.ContainsNaN()
        || !FMath::IsFinite(Tolerance) || Tolerance <= 0
        || FMath::Abs(CutNormal.SizeSquared() - 1) > 1.e-10
        || FMath::Abs(CutLineDir.SizeSquared() - 1) > 1.e-10
        || FMath::Abs(FVector3d::DotProduct(CutNormal, CutLineDir)) > 1.e-6
        || NumFragments < 2)
    {
        Failure = EFailure::InvalidInput;
        return false;
    }
    if (NumFragments > MaxFragments || Source.TriangleCount() > RuneHybridPlaneCut::MaxInputTriangles)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    if (!Source.IsClosed() || Source.TriangleCount() == 0)
    {
        Failure = EFailure::OpenInput;
        return false;
    }
    double Min = TNumericLimits<double>::Max();
    double Max = TNumericLimits<double>::Lowest();
    for (int32 Vertex : Source.VertexIndicesItr())
    {
        const double Along = FVector3d::DotProduct(Source.GetVertex(Vertex) - CutOrigin, CutLineDir);
        if (!FMath::IsFinite(Along))
        {
            Failure = EFailure::InvalidInput;
            return false;
        }
        Min = FMath::Min(Min, Along);
        Max = FMath::Max(Max, Along);
    }
    const double Span = Max - Min;
    // Every strip must be thicker than the plane snap tolerance on both sides,
    // otherwise Stage would report NoSplit for a degenerate sliver.
    if (Span <= NumFragments * 4 * Tolerance)
    {
        Failure = EFailure::NoSplit;
        return false;
    }
    TArray<UE::Geometry::FDynamicMesh3> Candidate;
    Candidate.Reserve(NumFragments);
    UE::Geometry::FDynamicMesh3 Remaining;
    Remaining.Copy(Source);
    for (int32 I = 1; I < NumFragments; ++I)
    {
        const double Offset = Min + Span * (static_cast<double>(I) / NumFragments);
        RuneHybridPlaneCut::FResult Parts;
        RuneHybridPlaneCut::EFailure StageFailure;
        if (!RuneHybridPlaneCut::Stage(Remaining, CutOrigin + CutLineDir * Offset, CutLineDir,
            Tolerance, Parts, StageFailure))
        {
            switch (StageFailure)
            {
            case RuneHybridPlaneCut::EFailure::Capacity: Failure = EFailure::Capacity; break;
            case RuneHybridPlaneCut::EFailure::OpenInput: Failure = EFailure::OpenInput; break;
            case RuneHybridPlaneCut::EFailure::NoSplit: Failure = EFailure::NoSplit; break;
            case RuneHybridPlaneCut::EFailure::OpenOutput: Failure = EFailure::OpenOutput; break;
            case RuneHybridPlaneCut::EFailure::CutFailed: Failure = EFailure::CutFailed; break;
            default: Failure = EFailure::InvalidInput; break;
            }
            return false;
        }
        Candidate.Add(MoveTemp(Parts.Negative));
        Remaining = MoveTemp(Parts.Positive);
    }
    Candidate.Add(MoveTemp(Remaining));
    int32 TotalTriangles = 0;
    for (const UE::Geometry::FDynamicMesh3& Fragment : Candidate)
    {
        if (!Fragment.IsClosed() || Fragment.TriangleCount() == 0)
        {
            Failure = EFailure::OpenOutput;
            return false;
        }
        TotalTriangles += Fragment.TriangleCount();
    }
    if (TotalTriangles > RuneHybridPlaneCut::MaxOutputTriangles)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    OutFragments = MoveTemp(Candidate);
    Failure = EFailure::None;
    return true;
}

bool SpawnFragment(UWorld* World, const UE::Geometry::FDynamicMesh3& Surface,
    const FTransform& Transform, UMaterialInterface* Material, double MassKg,
    const URunePhysicsComponent* ThermalSource, FFragment& Out, EFailure& Failure)
{
    if (!World || !Transform.IsValid() || !FMath::IsFinite(MassKg) || MassKg <= 0)
    {
        Failure = EFailure::InvalidInput;
        return false;
    }
    if (!Surface.IsClosed() || Surface.TriangleCount() == 0)
    {
        Failure = EFailure::OpenInput;
        return false;
    }
    if (Surface.TriangleCount() > RuneHybridPlaneCut::MaxInputTriangles
        || Surface.VertexCount() > MaxHullVertices)
    {
        Failure = EFailure::Capacity;
        return false;
    }
    AActor* Actor = World->SpawnActor<AActor>();
    if (!Actor)
    {
        Failure = EFailure::BodyNotReady;
        return false;
    }
    // Same native body recipe as ARuneHybridConvexActor::InitializeBody: movable
    // UDynamicMeshComponent, synchronous convex cooking, simple-as-complex collision.
    UDynamicMeshComponent* Body = NewObject<UDynamicMeshComponent>(Actor);
    Actor->SetRootComponent(Body);
    Actor->AddInstanceComponent(Body);
    Body->SetWorldTransform(Transform);
    Body->SetMobility(EComponentMobility::Movable);
    Body->CollisionType = CTF_UseSimpleAsComplex;
    Body->bUseAsyncCooking = false;
    Body->SetDeferredCollisionUpdatesEnabled(true, false);
    Body->SetMesh(UE::Geometry::FDynamicMesh3(Surface));
    if (Material)
    {
        Body->SetMaterial(0, Material);
    }
    FKConvexElem Hull;
    Hull.VertexData.Reserve(Surface.VertexCount());
    for (int32 Vertex : Surface.VertexIndicesItr())
    {
        Hull.VertexData.Add(FVector(Surface.GetVertex(Vertex)));
    }
    Hull.UpdateElemBox();
    FKAggregateGeom Collision;
    Collision.ConvexElems.Add(MoveTemp(Hull));
    Body->SetSimpleCollisionShapes(Collision, false);
    Body->SetCollisionObjectType(ECC_PhysicsBody);
    Body->SetCollisionResponseToAllChannels(ECR_Block);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Body->RegisterComponent();
    Body->UpdateCollision(false);
    Body->SetMassOverrideInKg(NAME_None, static_cast<float>(MassKg));
    Body->SetSimulatePhysics(true);
    if (!Body->IsSimulatingPhysics() || !Body->BodyInstance.IsValidBodyInstance())
    {
        Actor->Destroy();
        Failure = EFailure::BodyNotReady;
        return false;
    }
    URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(Actor, EMaterialType::Stone, 0.f);
    if (!Physics)
    {
        Actor->Destroy();
        Failure = EFailure::BodyNotReady;
        return false;
    }
    // Live-state inheritance AFTER spawn/registration, mirroring the production
    // debris path (RuneVoxelBlock::SpawnFractureDebris).
    if (ThermalSource)
    {
        Physics->InheritThermalState(ThermalSource);
    }
    Out.Actor = Actor;
    Out.Body = Body;
    Out.Physics = Physics;
    Failure = EFailure::None;
    return true;
}
}
