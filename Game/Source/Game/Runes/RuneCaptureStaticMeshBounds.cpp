#include "RuneCaptureStaticMeshBounds.h"
#include "RunePlayerBodyExclusion.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodyInstance.h"

namespace RunePhysicsSceneIdentity {
FStaticMeshWholeBodyBounds::FStaticMeshWholeBodyBounds(UStaticMeshComponent& InComponent,
    const TSharedRef<const IBodySourceBinding>& InSource)
    : Component(&InComponent), World(InComponent.GetWorld()), Source(InSource) { check(IsInGameThread()); }

bool FStaticMeshWholeBodyBounds::SetSourceWorldTransform(const FTransform& Transform, FString& Error)
{
    check(IsInGameThread());
    if (Transform.ContainsNaN() || !Supported(Error))
    {
        return false;
    }
    {
        FScopeLock Lock(&Authorization->Mutex);
        ++Authorization->Revision;
    }
    Component->SetWorldTransform(Transform, false, nullptr, ETeleportType::TeleportPhysics);
    Error.Reset();
    return true;
}

bool FStaticMeshWholeBodyBounds::RecreateSourcePhysicsState(FString& Error)
{
    check(IsInGameThread());
    if (!Supported(Error))
    {
        return false;
    }
    {
        FScopeLock Lock(&Authorization->Mutex);
        ++Authorization->Revision;
    }
    Component->RecreatePhysicsState();
    Error.Reset();
    return true;
}

bool FStaticMeshWholeBodyBounds::StopSourceSimulation(FString& Error)
{
    check(IsInGameThread());
    if (!Supported(Error))
    {
        return false;
    }
    {
        FScopeLock Lock(&Authorization->Mutex);
        ++Authorization->Revision;
    }
    Component->SetSimulatePhysics(false);
    Error.Reset();
    return true;
}

bool FStaticMeshWholeBodyBounds::SetSourceOwner(AActor* NewOwner, FString& Error)
{
    check(IsInGameThread());
    AActor* SourceActor = Component.IsValid() ? Component->GetOwner() : nullptr;
    if (!IsValid(SourceActor) || SourceActor->IsActorBeingDestroyed() ||
        (NewOwner && (!IsValid(NewOwner) || NewOwner->GetWorld() != World.Get())))
    {
        Error = TEXT("InvalidCaptureSourceOwner");
        return false;
    }
    {
        FScopeLock Lock(&Authorization->Mutex);
        ++Authorization->Revision;
    }
    SourceActor->SetOwner(NewOwner);
    if (SourceActor->GetOwner() != NewOwner)
    {
        Error = TEXT("CaptureSourceOwnerMutationRefused");
        return false;
    }
    Error.Reset();
    return true;
}

bool FStaticMeshWholeBodyBounds::Supported(FString& Error) const {
    check(IsInGameThread());
    const auto* C = Component.Get();
    const auto* B = C ? C->GetBodyInstance(NAME_None, false) : nullptr;
    if (!C || !World.IsValid() || C->GetWorld() != World.Get() || !C->IsRegistered() ||
        !C->GetOwner() || C->GetOwner()->IsActorBeingDestroyed() ||
        C->GetOwner()->GetRootComponent() != C || C->GetAttachParent() ||
        C->GetAttachChildren().Num() != 0 || !C->GetStaticMesh() ||
        !B || !B->IsValidBodyInstance() || !B->IsInstanceSimulatingPhysics() ||
        B->WeldParent || (B->GetCurrentWeldInfo() && B->GetCurrentWeldInfo()->Num() != 0) ||
        !C->GetPhysicsObjectByName(NAME_None)) {
        Error = TEXT("UnsupportedCaptureStaticMeshBody"); return false;
    }
    if (RunePhysics::IsPlayerOwnedBody(C->GetOwner())) {
        Error = TEXT("PlayerBodyExcluded"); return false;
    }
    if (B->DOFConstraint) {
        Error = TEXT("UnsupportedCaptureDOFConstraint"); return false;
    }
    Error.Reset(); return true;
}
bool FStaticMeshWholeBodyBounds::Describe(FBodyDescriptor& Out, FString& Error) const {
    FBodyDescriptor Staged;
    if (!Supported(Error) || !Source->Describe(Staged, Error) ||
        !Supported(Error) || !Source->RevalidateComponent(*Component.Get(), Staged, Error)) return false;
    Out = Staged; Error.Reset(); return true;
}
bool FStaticMeshWholeBodyBounds::Revalidate(const FBodyDescriptor& Descriptor, FString& Error) const {
    return Supported(Error) && Source->RevalidateComponent(*Component.Get(), Descriptor, Error) && Supported(Error);
}
bool FStaticMeshWholeBodyBounds::ReadPhysicalBounds(RuneAggregateSI::FVector& MinimumMeters,
    RuneAggregateSI::FVector& MaximumMeters, FString& Error) const {
    FBodyDescriptor Before;
    if (!Describe(Before, Error)) return false;
    const FBox Bounds = Component.Get()->GetBodyInstance(NAME_None, false)->GetBodyBounds();
    const RuneAggregateSI::FVector Min{Bounds.Min.X*.01, Bounds.Min.Y*.01, Bounds.Min.Z*.01};
    const RuneAggregateSI::FVector Max{Bounds.Max.X*.01, Bounds.Max.Y*.01, Bounds.Max.Z*.01};
    if (!Bounds.IsValid || !RuneAggregateSI::Finite(Min) || !RuneAggregateSI::Finite(Max) ||
        Min.X >= Max.X || Min.Y >= Max.Y || Min.Z >= Max.Z) {
        Error = TEXT("InvalidCapturePhysicalBounds"); return false;
    }
    if (!Revalidate(Before, Error)) return false;
    MinimumMeters = Min; MaximumMeters = Max; Error.Reset(); return true;
}
}
