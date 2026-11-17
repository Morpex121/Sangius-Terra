#include "RuneHybridBodyReplacement.h"

#include "Components/DynamicMeshComponent.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodySetup.h"

bool RuneHybridBodyReplacement::ReplaceCompound(UDynamicMeshComponent& Parent,
    TArray<FPart>&& Parts,
    TArray<UDynamicMeshComponent*>& OutChildren, EFailure& Failure)
{
    check(IsInGameThread());
    Failure = EFailure::InvalidParent;
    AActor* Owner = Parent.GetOwner();
    if (!IsValid(Owner) || !Parent.IsSimulatingPhysics() || !Parent.GetComponentScale().Equals(FVector::OneVector)
        || !FMath::IsFinite(Parent.GetMass()) || Parent.GetMass() <= 0)
    {
        return false;
    }
    Failure = EFailure::InvalidPartition;
    if (Parts.Num()<2 || Parts.Num()>16) { return false; }
    double Total = 0;
    for (const FPart& Part : Parts)
    {
        if (!FMath::IsFinite(Part.MassFraction) || Part.MassFraction<=0 || !Part.Surface.IsClosed()
            || Part.Collision.ConvexElems.IsEmpty()) { return false; }
        Total += Part.MassFraction;
    }
    if (FMath::Abs(Total-1) > 1.e-8) { return false; }
    TArray<UDynamicMeshComponent*> Staged;
    Staged.Reserve(Parts.Num());
    for (int32 Side = 0; Side < Parts.Num(); ++Side)
    {
        UDynamicMeshComponent* Child = NewObject<UDynamicMeshComponent>(Owner);
        Owner->AddInstanceComponent(Child);
        Child->SetMobility(EComponentMobility::Movable);
        Child->SetWorldTransform(Parent.GetComponentTransform());
        Child->SetVisibility(false);
        Child->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Child->SetCollisionObjectType(Parent.GetCollisionObjectType());
        Child->SetCollisionResponseToChannels(Parent.GetCollisionResponseToChannels());
        Child->CollisionType = CTF_UseSimpleAsComplex;
        Child->bUseAsyncCooking = false;
        Child->SetDeferredCollisionUpdatesEnabled(true, false);
        Child->SetMesh(MoveTemp(Parts[Side].Surface));
        Child->SetSimpleCollisionShapes(Parts[Side].Collision, false);
        Child->RegisterComponent();
        Child->UpdateCollision(false);
        Staged.Add(Child);
        UBodySetup* Setup = Child->GetBodySetup();
        bool Ready = Setup && !Setup->bFailedToCreatePhysicsMeshes
            && Setup->AggGeom.ConvexElems.Num() == Parts[Side].Collision.ConvexElems.Num();
        if (Ready)
        {
            for (const FKConvexElem& Hull : Setup->AggGeom.ConvexElems)
            {
                Ready &= Hull.GetChaosConvexMesh().IsValid();
            }
        }
        if (!Ready)
        {
            for (UDynamicMeshComponent* Candidate : Staged)
            {
                Candidate->DestroyComponent();
            }
            Failure = EFailure::CollisionNotReady;
            return false;
        }
    }
    const FVector Center = Parent.GetCenterOfMass();
    const FVector Velocity = Parent.GetPhysicsLinearVelocity();
    const FVector Omega = Parent.GetPhysicsAngularVelocityInRadians();
    const float Mass = Parent.GetMass();
    const ECollisionEnabled::Type ParentCollision = Parent.GetCollisionEnabled();
    Parent.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    for (int32 Side = 0; Side < Staged.Num(); ++Side)
    {
        UDynamicMeshComponent* Child = Staged[Side];
        Child->SetPhysMaterialOverride(Parent.BodyInstance.GetSimplePhysicalMaterial());
        Child->SetEnableGravity(Parent.IsGravityEnabled());
        Child->SetLinearDamping(Parent.GetLinearDamping());
        Child->SetAngularDamping(Parent.GetAngularDamping());
        Child->SetMassOverrideInKg(NAME_None, Mass * Parts[Side].MassFraction);
        Child->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Child->SetSimulatePhysics(true);
        if (!Child->IsSimulatingPhysics() || !Child->BodyInstance.IsValidBodyInstance())
        {
            for (UDynamicMeshComponent* Candidate : Staged)
            {
                Candidate->DestroyComponent();
            }
            Parent.SetCollisionEnabled(ParentCollision);
            Parent.SetSimulatePhysics(true);
            Parent.SetPhysicsLinearVelocity(Velocity);
            Parent.SetPhysicsAngularVelocityInRadians(Omega);
            Failure = EFailure::CollisionNotReady;
            return false;
        }
        Child->SetPhysicsLinearVelocity(Velocity + FVector::CrossProduct(Omega, Child->GetCenterOfMass() - Center));
        Child->SetPhysicsAngularVelocityInRadians(Omega);
    }
    Parent.SetSimulatePhysics(false);
    Parent.SetVisibility(false);
    for (UDynamicMeshComponent* Child : Staged)
    {
        Child->SetVisibility(true);
    }
    OutChildren = MoveTemp(Staged);
    Failure = EFailure::None;
    return true;
}

bool RuneHybridBodyReplacement::ReplaceConvex(UDynamicMeshComponent& Parent,
    RuneHybridPlaneCut::FResult&& Geometry, double NegativeMassFraction,
    TArray<UDynamicMeshComponent*>& OutChildren, EFailure& Failure)
{
    if (!FMath::IsFinite(NegativeMassFraction) || NegativeMassFraction<=0 || NegativeMassFraction>=1)
    {
        Failure = EFailure::InvalidPartition;
        return false;
    }
    TArray<FPart> Parts;
    Parts.SetNum(2);
    Parts[0].Surface = MoveTemp(Geometry.Negative);
    Parts[1].Surface = MoveTemp(Geometry.Positive);
    Parts[0].MassFraction = NegativeMassFraction;
    Parts[1].MassFraction = 1-NegativeMassFraction;
    for (FPart& Part : Parts)
    {
        FKConvexElem Hull;
        for (int32 Vertex : Part.Surface.VertexIndicesItr())
        {
            Hull.VertexData.Add(FVector(Part.Surface.GetVertex(Vertex)));
        }
        Hull.UpdateElemBox();
        Part.Collision.ConvexElems.Add(MoveTemp(Hull));
    }
    return ReplaceCompound(Parent,MoveTemp(Parts),OutChildren,Failure);
}
