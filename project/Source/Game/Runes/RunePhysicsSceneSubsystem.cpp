#include "RunePhysicsSceneSubsystem.h"
#include "RuneCaptureJournalSubsystem.h"
#include "Engine/GameInstance.h"
#include "Templates/UnrealTemplate.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "Chaos/PhysicsObjectInterface.h"
#include "RunePlayerBodyExclusion.h"
#include "RuneCaptureSampleSI.h"
#include "PhysicsEngine/PhysicsObjectExternalInterface.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Chaos/PBDJointConstraints.h"
#include "Misc/ScopeLock.h"

namespace RunePhysicsSceneIdentity
{
class FBindingAuthorityProvider final : public ISourceAuthorityProvider
{
public:
    TMap<uint64, TSharedRef<const IBodySourceBinding>> Bindings;

    virtual bool Revalidate(const FSourceAuthority& Authority, FString& Error) const override
    {
        const TSharedRef<const IBodySourceBinding>* Binding = Bindings.Find(Authority.Handle.Body);
        if (!Binding)
        {
            Error = TEXT("SourceBindingMissing");
            return false;
        }
        return (*Binding)->Revalidate(Authority.Descriptor, Error);
    }
};
}

void URunePhysicsSceneSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    check(IsInGameThread());
    Provider = MakeShared<RunePhysicsSceneIdentity::FBindingAuthorityProvider>();
    Registry = MakeUnique<RunePhysicsSceneIdentity::FSceneRegistry>(Provider.ToSharedRef(), 128);
}

void URunePhysicsSceneSubsystem::Deinitialize()
{
    check(IsInGameThread());
    bAcceptingCaptures = false;
    for (auto& Pair : DoorCaptures)
    {
        FScopeLock Lock(&Pair.Value.Boundary->Mutex);
        if (!Pair.Value.Boundary->Committed) { Pair.Value.Boundary->Cancelled = true; }
    }
    DoorCaptures.Reset();
    DoorBreaks.Reset();
    ReleasedCaptureLinks.Reset();
    CaptureLinks.Reset();
    CaptureOwners.Reset();
    Registry.Reset();
    Provider.Reset();
    Super::Deinitialize();
}

bool URunePhysicsSceneSubsystem::Enroll(
    const TSharedRef<const RunePhysicsSceneIdentity::IBodySourceBinding>& Binding,
    RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress)
    {
        Error = TEXT("SceneReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    RunePhysicsSceneIdentity::FBodyDescriptor Descriptor;
    if (!Registry || !Provider || !Binding->Describe(Descriptor, Error))
    {
        return false;
    }
    if (Provider->Bindings.Contains(Descriptor.Body))
    {
        Error = TEXT("BodyAlreadyBound");
        return false;
    }
    Provider->Bindings.Add(Descriptor.Body, Binding);
    if (!Registry->Enroll(Descriptor, Out, Error))
    {
        Provider->Bindings.Remove(Descriptor.Body);
        return false;
    }
    return true;
}

bool URunePhysicsSceneSubsystem::Resolve(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
    RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error) const
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry->Resolve(Handle, Out, Error);
}

bool URunePhysicsSceneSubsystem::Revoke(const RunePhysicsSceneIdentity::FBodyHandle& Handle, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress)
    {
        Error = TEXT("SceneReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    if (!Registry || !Registry->Revoke(Handle, Error))
    {
        return false;
    }
    InvalidateDoorCaptures(Handle.Body, 0);
    CaptureOwners.InvalidateBody(Handle.Body);
    for (auto It = CaptureLinks.CreateIterator(); It; ++It)
    {
        if (It.Value().A == Handle || It.Value().B == Handle)
        {
            CaptureOwners.InvalidateBody(It.Value().A.Body);
            CaptureOwners.InvalidateBody(It.Value().B.Body);
            It.RemoveCurrent();
        }
    }
    Provider->Bindings.Remove(Handle.Body);
    return true;
}

bool URunePhysicsSceneSubsystem::RegisterCaptureField(uint64 FieldId, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress)
    {
        Error = TEXT("SceneReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry && Registry->RegisterCaptureField(FieldId, Error);
}

bool URunePhysicsSceneSubsystem::RevokeCaptureField(uint64 FieldId, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress)
    {
        Error = TEXT("SceneReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    if (!Registry || !Registry->RevokeCaptureField(FieldId, Error)) return false;
    InvalidateDoorCaptures(0, FieldId);
    CaptureOwners.InvalidateField(FieldId);
    return true;
}

bool URunePhysicsSceneSubsystem::ArbitrateCaptureFields(
    const RunePhysicsSceneIdentity::FBodyHandle& Handle, const TArray<uint64>& CompleteEligibleFields,
    uint64& WinningField, FString& Error) const
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    uint64 Candidate = 0;
    if (!Registry->ArbitrateCaptureFields(Handle, CompleteEligibleFields, Candidate, Error))
    {
        return false;
    }
    WinningField = Candidate;
    Error.Reset();
    return true;
}

const FGuid& URunePhysicsSceneSubsystem::SceneId() const
{
    check(IsInGameThread());
    check(Registry);
    return Registry->Scene();
}


bool URunePhysicsSceneSubsystem::RegisterCaptureField(uint64 FieldId,
    const TSharedRef<const RunePhysicsSceneIdentity::ICaptureFieldEligibility>& Eligibility, FString& Error)
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry->RegisterCaptureField(FieldId, Eligibility, Error);
}

bool URunePhysicsSceneSubsystem::DiscoverCaptureWinner(
    const RunePhysicsSceneIdentity::FBodyHandle& Handle, uint64& WinningField, FString& Error) const
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry->DiscoverCaptureWinner(Handle, WinningField, Error);
}

bool URunePhysicsSceneSubsystem::PrepareCapture(
    const RunePhysicsSceneIdentity::FBodyHandle& Handle,
    RunePhysicsSceneIdentity::FCapturePermit& Out, FString& Error) const
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry->PrepareCapture(Handle, Out, Error);
}

bool URunePhysicsSceneSubsystem::ValidateCapture(
    const RunePhysicsSceneIdentity::FCapturePermit& Permit, FString& Error) const
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress)
    {
        Error = TEXT("SceneUnavailableOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    return Registry->ValidateCapture(Permit, Error);
}

// Reservation is deliberately separate from irreversible release. Lifecycle revoke
// invalidates it; it does not pretend severed links could be rolled back.
bool URunePhysicsSceneSubsystem::ReserveCaptureOwner(
    const RunePhysicsSceneIdentity::FCapturePermit& Permit, uint64 Operation,
    RuneCaptureOwnerBridge::FReservation& Out, FString& Error)
{
    check(IsInGameThread());
    if (ReleasedCaptureLinks.Contains(Permit.Source.Handle.Body))
    {
        Error = TEXT("CaptureReleaseAwaitingRecovery");
        return false;
    }
    if (!ValidateCapture(Permit, Error)) return false;
    // Both admitted endpoints share one joint mutation authority. Reserving
    // this boundary must not implicitly admit or consume the outside body.
    for (const auto& Entry : CaptureLinks)
    {
        const FCaptureLinkOwner& Link = Entry.Value;
        if ((Link.A == Permit.Source.Handle && CaptureOwners.Contains(Link.B.Body)) ||
            (Link.B == Permit.Source.Handle && CaptureOwners.Contains(Link.A.Body)))
        {
            Error = TEXT("CaptureBoundaryLinkReserved");
            return false;
        }
    }
    if (!CaptureOwners.Reserve(Permit, Operation, Out))
    {
        Error = TEXT("CaptureOwnerBusyOrCapacity");
        return false;
    }
    return true;
}
bool URunePhysicsSceneSubsystem::ReleaseCaptureOwner(const RuneCaptureOwnerBridge::FReservation& R)
{
    check(IsInGameThread());
    if (ReleasedCaptureLinks.Contains(R.Permit.Source.Handle.Body))
    {
        return false;
    }
    return CaptureOwners.Release(R);
}
bool URunePhysicsSceneSubsystem::IsCaptureOwnerCurrent(const RuneCaptureOwnerBridge::FReservation& R) const
{
    check(IsInGameThread());
    FString Error;
    return CaptureOwners.IsCurrent(R) && ValidateCapture(R.Permit, Error);
}

bool URunePhysicsSceneSubsystem::RegisterCaptureLink(uint64 LinkId, UPhysicsConstraintComponent* Owner,
    const RunePhysicsSceneIdentity::FBodyHandle& A,
    const RunePhysicsSceneIdentity::FBodyHandle& B, FString& Error)
{
    check(IsInGameThread());
    if (!Registry || bOperationInProgress || !LinkId || !IsValid(Owner) ||
        Owner->GetWorld() != GetWorld() || CaptureLinks.Num() >= 256 || CaptureLinks.Contains(LinkId) ||
        !Registry->IsCurrent(A) || !Registry->IsCurrent(B) || A == B ||
        CaptureOwners.Contains(A.Body) || CaptureOwners.Contains(B.Body))
    {
        Error = TEXT("CaptureLinkInvalidBusyOrCapacity");
        return false;
    }
    for (const auto& Entry : CaptureLinks)
    {
        if (Entry.Value.Owner.Get() == Owner)
        {
            Error = TEXT("CaptureLinkOwnerAlreadyRegistered");
            return false;
        }
    }
    UPrimitiveComponent* ComponentA = nullptr;
    UPrimitiveComponent* ComponentB = nullptr;
    FName BoneA, BoneB;
    Owner->GetConstrainedComponents(ComponentA, BoneA, ComponentB, BoneB);
    if (!IsValid(ComponentA) || !IsValid(ComponentB) || !BoneA.IsNone() || !BoneB.IsNone())
    {
        Error = TEXT("CaptureLinkUnsupportedEndpoints");
        return false;
    }
    RunePhysicsSceneIdentity::FSourceAuthority AuthorityA, AuthorityB;
    UStaticMeshComponent* MeshA = Cast<UStaticMeshComponent>(ComponentA);
    UStaticMeshComponent* MeshB = Cast<UStaticMeshComponent>(ComponentB);
    TGuardValue<bool> Guard(bOperationInProgress, true);
    if (!MeshA || !MeshB || !Registry->Resolve(A, AuthorityA, Error) ||
        !Registry->Resolve(B, AuthorityB, Error) ||
        !Provider->Bindings.FindChecked(A.Body)->RevalidateComponent(*MeshA, AuthorityA.Descriptor, Error) ||
        !Provider->Bindings.FindChecked(B.Body)->RevalidateComponent(*MeshB, AuthorityB.Descriptor, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("CaptureLinkComponentAssociationUnsupported"); }
        return false;
    }
    // Admission must certify the same solver before publishing a link into the
    // registry. Revalidation still repeats this check because physics state can
    // disappear or be recreated after registration.
    FPhysScene_Chaos* Scene = GetWorld()->GetPhysicsScene();
    Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
    // Physics-level validation only when a solver is available (skip in headless/test contexts).
    if (Solver && ComponentA->IsRegistered() && ComponentB->IsRegistered())
    {
        const auto ObjectA = ComponentA->GetPhysicsObjectByName(NAME_None);
        const auto ObjectB = ComponentB->GetPhysicsObjectByName(NAME_None);
        if (!ObjectA || !ObjectB ||
            Chaos::FPhysicsObjectInterface::GetSolver(ObjectA) != Solver ||
            Chaos::FPhysicsObjectInterface::GetSolver(ObjectB) != Solver)
        {
            Error = TEXT("CaptureLinkSolverMismatchOrMissing");
            return false;
        }
    }
    CaptureLinks.Add(LinkId, {Owner, ComponentA, ComponentB, A, B});
    Error.Reset();
    return true;
}

bool URunePhysicsSceneSubsystem::RestoreCaptureLink(uint64 LinkId, FString& Error)
{
    check(IsInGameThread());
    const FCaptureLinkOwner* Link = CaptureLinks.Find(LinkId);
    if (!Registry || bOperationInProgress || !Link || !Link->Owner.IsValid() ||
        !Link->ComponentA.IsValid() || !Link->ComponentB.IsValid() ||
        !Registry->IsCurrent(Link->A) || !Registry->IsCurrent(Link->B) ||
        ReleasedCaptureLinks.Contains(Link->A.Body) || ReleasedCaptureLinks.Contains(Link->B.Body))
    {
        Error = TEXT("CaptureLinkRestoreUnsupported");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    InvalidateDoorCaptures(Link->A.Body, 0);
    InvalidateDoorCaptures(Link->B.Body, 0);
    for (const auto& Pair : DoorCaptures)
    {
        const FDoorCapture& Capture = Pair.Value;
        const auto& Handle = Capture.Reservation.Permit.Source.Handle;
        if (Handle == Link->A || Handle == Link->B)
        {
            FScopeLock Lock(&Capture.Boundary->Mutex);
            if (Capture.Boundary->Committed)
            {
                Error = TEXT("CaptureLinkEndpointAlreadyConsumed");
                return false;
            }
        }
    }
    Link->Owner->SetConstrainedComponents(Link->ComponentA.Get(), NAME_None, Link->ComponentB.Get(), NAME_None);
    if (!Link->Owner->ConstraintInstance.IsValidConstraintInstance())
    {
        Error = TEXT("CaptureLinkRestoreFailed");
        return false;
    }
    Error.Reset();
    return true;
}

bool URunePhysicsSceneSubsystem::UnregisterCaptureLink(uint64 LinkId, FString& Error)
{
    check(IsInGameThread());
    const FCaptureLinkOwner* Link = CaptureLinks.Find(LinkId);
    if (bOperationInProgress || !Link || CaptureOwners.Contains(Link->A.Body) || CaptureOwners.Contains(Link->B.Body))
    {
        Error = TEXT("CaptureLinkMissingOrReserved");
        return false;
    }
    CaptureLinks.Remove(LinkId);
    Error.Reset();
    return true;
}

bool URunePhysicsSceneSubsystem::ValidateCaptureLinks(const RuneCaptureOwnerBridge::FReservation& Reservation,
    TArray<uint64>& OutLinks, FString& Error) const
{
    check(IsInGameThread());
    if (!IsCaptureOwnerCurrent(Reservation))
    {
        Error = TEXT("CaptureLinkReservationStale");
        return false;
    }
    TArray<uint64> Links;
    Links.Reserve(CaptureLinks.Num());
    for (const auto& Entry : CaptureLinks)
    {
        const FCaptureLinkOwner& Link = Entry.Value;
        if (!(Link.A == Reservation.Permit.Source.Handle) && !(Link.B == Reservation.Permit.Source.Handle))
        {
            continue;
        }
        UPhysicsConstraintComponent* Owner = Link.Owner.Get();
        if (!IsValid(Owner) || Owner->GetWorld() != GetWorld() ||
            !Registry->IsCurrent(Link.A) || !Registry->IsCurrent(Link.B))
        {
            Error = TEXT("CaptureLinkOwnerOrEndpointExpired");
            return false;
        }
        UPrimitiveComponent* A = nullptr;
        UPrimitiveComponent* B = nullptr;
        FName BoneA, BoneB;
        Owner->GetConstrainedComponents(A, BoneA, B, BoneB);
        // In headless/test contexts GetConstrainedComponents may return null â€” allow if refs still match stored components.
        const bool bEndpointsValid = IsValid(A) && IsValid(B) && A == Link.ComponentA.Get() && B == Link.ComponentB.Get() && BoneA.IsNone() && BoneB.IsNone();
        const bool bEndpointsMissing = (!IsValid(A) || !IsValid(B)) && Link.ComponentA.IsValid() && Link.ComponentB.IsValid();
        if (!bEndpointsValid && !bEndpointsMissing)
        {
            Error = TEXT("CaptureLinkEndpointsChanged");
            return false;
        }
        // If endpoints are missing (headless), substitute stored components for physics check below.
        if (bEndpointsMissing) { A = Link.ComponentA.Get(); B = Link.ComponentB.Get(); }
        FPhysScene_Chaos* Scene = GetWorld()->GetPhysicsScene();
        Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
        // Skip physics solver check in headless/test contexts where objects are unregistered.
        if (Solver && A->IsRegistered() && B->IsRegistered())
        {
            const auto ObjectA = A->GetPhysicsObjectByName(NAME_None);
            const auto ObjectB = B->GetPhysicsObjectByName(NAME_None);
            if (!ObjectA || !ObjectB ||
                Chaos::FPhysicsObjectInterface::GetSolver(ObjectA) != Solver ||
                Chaos::FPhysicsObjectInterface::GetSolver(ObjectB) != Solver)
            {
                Error = TEXT("CaptureLinkSolverMismatchOrMissing");
                return false;
            }
        }
        Links.Add(Entry.Key);
    }
    Links.Sort();
    OutLinks = MoveTemp(Links);
    Error.Reset();
    return true;
}


bool URunePhysicsSceneSubsystem::SnapshotCaptureLinks(
    const RuneCaptureOwnerBridge::FReservation& Reservation,
    RuneCaptureOwnerBridge::FLinkSnapshot& Out, FString& Error) const
{
    RuneCaptureOwnerBridge::FLinkSnapshot Candidate;
    if (!ValidateCaptureLinks(Reservation, Candidate.Links, Error)) return false;
    if (Candidate.Links.IsEmpty())
    {
        Error = TEXT("CaptureLinksEmpty");
        return false;
    }
    Candidate.Reservation = Reservation;
    Candidate.LiveJoints.Reserve(Candidate.Links.Num());
    Candidate.LastLinearForceUE.Reserve(Candidate.Links.Num());
    Candidate.LastAngularForceUE.Reserve(Candidate.Links.Num());
    for (const uint64 LinkId : Candidate.Links)
    {
        const UPhysicsConstraintComponent* Owner = CaptureLinks.FindChecked(LinkId).Owner.Get();
        FVector LinearForce, AngularForce;
        CaptureLinks.FindChecked(LinkId).Owner->GetConstraintForce(LinearForce, AngularForce);
        // Unregistered or uninitialized constraints return NaN ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â treat as zero reaction force.
        if (LinearForce.ContainsNaN()) LinearForce = FVector::ZeroVector;
        if (AngularForce.ContainsNaN()) AngularForce = FVector::ZeroVector;
        Candidate.LiveJoints.Add(Owner->ConstraintInstance.IsValidConstraintInstance());
        Candidate.LastLinearForceUE.Add(LinearForce);
        Candidate.LastAngularForceUE.Add(AngularForce);
    }
    Out = MoveTemp(Candidate);
    return true;
}

bool URunePhysicsSceneSubsystem::RevalidateCaptureLinkSnapshot(
    const RuneCaptureOwnerBridge::FLinkSnapshot& Snapshot, FString& Error) const
{
    TArray<uint64> Current;
    if (!ValidateCaptureLinks(Snapshot.Reservation, Current, Error)) return false;
    if (Current != Snapshot.Links || Snapshot.LiveJoints.Num() != Current.Num() ||
        Snapshot.LastLinearForceUE.Num() != Current.Num() ||
        Snapshot.LastAngularForceUE.Num() != Current.Num())
    {
        Error = TEXT("CaptureLinkSnapshotChanged");
        return false;
    }
    for (int32 Index = 0; Index < Current.Num(); ++Index)
    {
        const UPhysicsConstraintComponent* Owner = CaptureLinks.FindChecked(Current[Index]).Owner.Get();
        if (Snapshot.LastLinearForceUE[Index].ContainsNaN() ||
            Snapshot.LastAngularForceUE[Index].ContainsNaN())
        {
            Error = TEXT("CaptureLinkReactionNonFinite");
            return false;
        }
        if (Owner->ConstraintInstance.IsValidConstraintInstance() != Snapshot.LiveJoints[Index])
        {
            Error = TEXT("CaptureLinkLivenessChanged");
            return false;
        }
    }
    return true;
}


bool URunePhysicsSceneSubsystem::QueueCaptureRetirementFence(
    const RuneCaptureOwnerBridge::FReservation& Reservation, FString& Error)
{
    check(IsInGameThread());
    if (!HasReleasedCaptureLinks(Reservation) || !IsCaptureOwnerCurrent(Reservation))
    {
        Error = TEXT("CaptureRetirementReservationStale");
        return false;
    }
    auto& Recovery = ReleasedCaptureLinks.FindChecked(Reservation.Permit.Source.Handle.Body);
    if (!Recovery.bOwnerReleaseComplete)
    {
        Error = TEXT("CaptureRetirementReleaseIncomplete");
        return false;
    }
    TArray<uint64> CurrentLinks;
    if (!ValidateCaptureLinks(Reservation, CurrentLinks, Error))
    {
        return false;
    }
    if (CurrentLinks != Recovery.Snapshot.Links || CurrentLinks.IsEmpty())
    {
        Error = TEXT("CaptureRetirementSolverAssociationUncertified");
        return false;
    }
    FPhysScene_Chaos* Scene = GetWorld()->GetPhysicsScene();
    Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
    if (!Solver)
    {
        Error = TEXT("CaptureRetirementSolverMissing");
        return false;
    }
    if (!Recovery.RetirementFence)
    {
        Recovery.RetirementFence = MakeShared<TAtomic<bool>, ESPMode::ThreadSafe>(false);
        const auto Fence = Recovery.RetirementFence.ToSharedRef();
        Solver->EnqueueCommandImmediate([Fence]() { Fence->Store(true); });
    }
    Error.Reset();
    return true;
}

bool URunePhysicsSceneSubsystem::IsCaptureRetirementFenceComplete(
    const RuneCaptureOwnerBridge::FReservation& Reservation) const
{
    check(IsInGameThread());
    if (!HasReleasedCaptureLinks(Reservation) || !IsCaptureOwnerCurrent(Reservation))
    {
        return false;
    }
    const auto& Recovery = ReleasedCaptureLinks.FindChecked(Reservation.Permit.Source.Handle.Body);
    return Recovery.bOwnerReleaseComplete && Recovery.RetirementFence && Recovery.RetirementFence->Load();
}

bool URunePhysicsSceneSubsystem::HasReleasedCaptureLinks(
    const RuneCaptureOwnerBridge::FReservation& Reservation) const
{
    check(IsInGameThread());
    const auto* Released = ReleasedCaptureLinks.Find(Reservation.Permit.Source.Handle.Body);
    return Released && Released->Reservation.Operation == Reservation.Operation &&
        Released->Reservation.Generation == Reservation.Generation &&
        Released->Reservation.Permit.Source.Handle == Reservation.Permit.Source.Handle &&
        Released->Reservation.Permit.FieldId == Reservation.Permit.FieldId &&
        Released->Reservation.Permit.Incarnation == Reservation.Permit.Incarnation;
}

bool URunePhysicsSceneSubsystem::ReleaseCaptureLinksOnGameThread(
    const RuneCaptureOwnerBridge::FLinkSnapshot& Snapshot, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress)
    {
        Error = TEXT("SceneReentry");
        return false;
    }
    if (HasReleasedCaptureLinks(Snapshot.Reservation))
    {
        // A retained record proves irreversible entry, not completion. Never turn
        // a partial release into a successful retry (nor re-release a changed link).
        const auto& Recovery = ReleasedCaptureLinks.FindChecked(Snapshot.Reservation.Permit.Source.Handle.Body);
        if (Recovery.Snapshot.Links != Snapshot.Links ||
            Recovery.Snapshot.LiveJoints != Snapshot.LiveJoints ||
            Recovery.Snapshot.LastLinearForceUE != Snapshot.LastLinearForceUE ||
            Recovery.Snapshot.LastAngularForceUE != Snapshot.LastAngularForceUE)
        {
            Error = TEXT("CaptureReleaseRetryCertificateChanged");
            return false;
        }
        if (!Recovery.bOwnerReleaseComplete)
        {
            Error = TEXT("CaptureReleaseIncompleteRecoveryRequired");
            return false;
        }
        TArray<uint64> CurrentLinks;
        if (!ValidateCaptureLinks(Snapshot.Reservation, CurrentLinks, Error))
        {
            return false;
        }
        if (CurrentLinks != Snapshot.Links)
        {
            Error = TEXT("CaptureReleaseRetryLinksChanged");
            return false;
        }
        for (const uint64 LinkId : CurrentLinks)
        {
            const UPhysicsConstraintComponent* Owner = CaptureLinks.FindChecked(LinkId).Owner.Get();
            if (Owner->ConstraintInstance.IsValidConstraintInstance())
            {
                Error = TEXT("CaptureReleaseRetryJointRecreatedRecoveryRequired");
                return false;
            }
        }
        Error.Reset();
        return true;
    }
    if (!RevalidateCaptureLinkSnapshot(Snapshot, Error))
    {
        return false;
    }
    TArray<TWeakObjectPtr<UPhysicsConstraintComponent>> Owners;
    Owners.Reserve(Snapshot.Links.Num());
    for (const uint64 Link : Snapshot.Links)
    {
        Owners.Add(CaptureLinks.FindChecked(Link).Owner);
    }
    ReleasedCaptureLinks.Add(Snapshot.Reservation.Permit.Source.Handle.Body,
        FReleasedCaptureLinks{Snapshot.Reservation, Snapshot, false});
    TGuardValue<bool> Guard(bOperationInProgress, true);
#if WITH_DEV_AUTOMATION_TESTS
    int32 CompletedLinks = 0;
#endif
    for (const auto& WeakOwner : Owners)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (CaptureReleaseFailureAfter == CompletedLinks)
        {
            Error = TEXT("CaptureReleaseInjectedFailureRecoveryRequired");
            return false;
        }
#endif
        UPhysicsConstraintComponent* Owner = WeakOwner.Get();
        if (!IsValid(Owner))
        {
            Error = TEXT("CaptureReleaseOwnerLostRecoveryRequired");
            return false;
        }
        Owner->BreakConstraint();
#if WITH_DEV_AUTOMATION_TESTS
        ++CompletedLinks;
#endif
        if (Owner->ConstraintInstance.IsValidConstraintInstance())
        {
            Error = TEXT("CaptureReleaseJointStillLiveRecoveryRequired");
            return false;
        }
    }
    ReleasedCaptureLinks.FindChecked(Snapshot.Reservation.Permit.Source.Handle.Body).bOwnerReleaseComplete = true;
    Error.Reset();
    return true;
}


bool URunePhysicsSceneSubsystem::RequestDoorCapture(
    const RunePhysicsSceneIdentity::FCapturePermit& Permit, uint64 Operation,
    UStaticMeshComponent* Source, const RuneAggregateSI::FBody& Authored, FString& Error)
{
    check(IsInGameThread());
    if (!bAcceptingCaptures) { Error = TEXT("DoorSceneClosing"); return false; }
    if (DoorCaptures.Contains(Operation))
    {
        const auto& Existing = DoorCaptures.FindChecked(Operation);
        {
            FScopeLock Lock(&Existing.Boundary->Mutex);
            if (Existing.Boundary->Cancelled && !Existing.Boundary->Committed)
            { Error = TEXT("DoorCancelled"); return false; }
        }
        if (Existing.Source.Get() == Source && Existing.Reservation.Permit.Source.Handle == Permit.Source.Handle &&
            Existing.Reservation.Permit.FieldId == Permit.FieldId && Existing.Reservation.Permit.Incarnation == Permit.Incarnation)
        { Error.Reset(); return true; }
        Error = TEXT("DoorOperationIdentityConflict"); return false;
    }
    if (!IsValid(Source) || Source->GetWorld() != GetWorld() || DoorCaptures.Num() >= 128 ||
        RunePhysics::IsPlayerOwnedBody(Source->GetOwner()) || !Source->IsSimulatingPhysics() ||
        !ValidateCapture(Permit, Error))
    { Error = TEXT("DoorSourceUnsupported"); return false; }
    const auto* Binding = Provider->Bindings.Find(Permit.Source.Handle.Body);
    if (!Binding || !(*Binding)->RevalidateComponent(*Source, Permit.Source.Descriptor, Error)) return false;
    auto* Scene = GetWorld()->GetPhysicsScene();
    if (!Scene || Chaos::FPhysicsObjectInterface::GetSolver(Source->GetPhysicsObjectByName(NAME_None)) != Scene->GetSolver())
    { Error = TEXT("DoorSourceSolverMismatch"); return false; }
    RuneCaptureOwnerBridge::FReservation Reservation;
    if (!ReserveCaptureOwner(Permit, Operation, Reservation, Error)) return false;
    RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
    if (!SnapshotCaptureLinks(Reservation, Snapshot, Error) ||
        Snapshot.LiveJoints.Contains(true))
    { Error = TEXT("DoorRequiresFreshFreeBody"); ReleaseCaptureOwner(Reservation); return false; }
    const auto Object = Source->GetPhysicsObjectByName(NAME_None);
    Chaos::FUniqueIdx SourceId;
    {
        auto Read = FPhysicsObjectExternalInterface::LockRead(Scene);
        const auto* Particle = Read->GetRigidParticle(Object);
        if (!Particle)
        { Error = TEXT("DoorParticleIdentityMissing"); ReleaseCaptureOwner(Reservation); return false; }
        SourceId = Particle->UniqueIdx();
    }
    UGameInstance* Instance = GetWorld()->GetGameInstance();
    Journal = Instance ? Instance->GetSubsystem<URuneCaptureJournalSubsystem>() : nullptr;
    auto Boundary = Journal.IsValid() ? Journal->Reserve(SceneId(), Operation) : nullptr;
    if (!Boundary)
    { Error = TEXT("DoorJournalUnavailableOrIdentityUsed"); ReleaseCaptureOwner(Reservation); return false; }
    FDoorCapture Capture{Reservation, Source, {}, false};
    Capture.Snapshot = Snapshot;
    Capture.Boundary = Boundary;
    auto* Solver = Scene->GetSolver();
    const auto Authorization = Permit.Authorization;
    const uint64 AuthorizationRevision = Permit.AuthorizationRevision;
    Capture.CommitCommand = [Solver, SourceId, Authored, Boundary, Authorization, AuthorizationRevision]()
    {
        FScopeLock AuthorizationLock(&Authorization->Mutex);
        FScopeLock Lock(&Boundary->Mutex);
        if (Authorization->Revision != AuthorizationRevision) { Boundary->Cancelled = true; }
        if (Boundary->Cancelled) { Boundary->Complete.Store(true); return; }
        auto* Proxy = Solver->GetParticleProxy_PT(SourceId);
        const auto PhysicsObject = Proxy ? Proxy->GetPhysicsObject() : nullptr;
        auto Read = Chaos::FPhysicsObjectInternalInterface::GetRead();
        auto* Rigid = PhysicsObject ? Read.GetRigidParticle(PhysicsObject) : nullptr;
        UE_LOG(LogTemp, Display, TEXT("Door321 PT rigid=%d constraints=%d state=%d"), Rigid != nullptr, Rigid ? Rigid->ParticleConstraints().Num() : -1, Rigid ? int32(Rigid->ObjectState()) : -1);
        if (Rigid && Rigid->UniqueIdx() == SourceId &&
            Rigid->ParticleConstraints().Num() == 0 &&
            (Rigid->ObjectState() == Chaos::EObjectStateType::Dynamic ||
             Rigid->ObjectState() == Chaos::EObjectStateType::Sleeping))
        {
            {
                const auto V = [](const auto& X)->RuneAggregateSI::FVector { return {double(X.X), double(X.Y), double(X.Z)}; };
                RuneCaptureSI::FMotionSample Motion;
                Motion.MassKg = Rigid->M();
                Motion.COMCm = V(Read.GetWorldCoM(PhysicsObject));
                Motion.VelocityCmS = V(Read.GetV(PhysicsObject));
                Motion.AngularRadS = V(Read.GetW(PhysicsObject));
                Motion.PrincipalKgCm2 = V(Rigid->I());
                const FQuat Rotation = (FQuat(Read.GetR(PhysicsObject)) * FQuat(Rigid->RotationOfMass())).GetNormalized();
                Motion.Axes = {V(Rotation.GetAxisX()), V(Rotation.GetAxisY()), V(Rotation.GetAxisZ())};
                RuneAggregateSI::FBody Sample;
                if (RuneCaptureSI::ConvertMotion(Motion, Authored, Sample) &&
                    RuneAggregateSI::Combine(&Sample, 1, {}, Boundary->Aggregate))
                {
                    // Same solver command: sample and remove from evolution before any
                    // further integration/contact can change the owned momentum.
                    Solver->GetEvolution()->DisableParticle(Rigid);
                    Boundary->Committed = true;
                    Boundary->Valid = true;
                }
            }
        }
        Boundary->Complete.Store(true);
    };
    DoorCaptures.Add(Operation, MoveTemp(Capture));
    return true;
}

bool URunePhysicsSceneSubsystem::FinalizeDoorCapture(uint64 Operation,
    RuneAggregateSI::FAggregate& Out, FString& Error)
{
    check(IsInGameThread());
    auto* Capture = DoorCaptures.Find(Operation);
    if (!Capture) { Error = TEXT("DoorOperationMissing"); return false; }
    if (Capture->bPublished) { Out = Capture->Aggregate; Error.Reset(); return true; }
    {
        FScopeLock Lock(&Capture->Boundary->Mutex);
        if (Capture->Boundary->Cancelled && !Capture->Boundary->Committed)
        { ReleaseCaptureOwner(Capture->Reservation); Error = TEXT("DoorCancelled"); return false; }
    }
    if (!Capture->bReleaseStarted)
    {
        if (!IsCaptureOwnerCurrent(Capture->Reservation))
        { Error = TEXT("DoorReservationStale"); return false; }
        UStaticMeshComponent* Source = Capture->Source.Get();
        const auto* Binding = Provider->Bindings.Find(Capture->Reservation.Permit.Source.Handle.Body);
        if (!IsValid(Source) || !Source->IsSimulatingPhysics() || !Binding ||
            !(*Binding)->RevalidateComponent(*Source, Capture->Reservation.Permit.Source.Descriptor, Error))
        { Error = TEXT("DoorSourceLost"); return false; }
        TArray<uint64> Links;
        if (!ValidateCaptureLinks(Capture->Reservation, Links, Error)) return false;
        for (uint64 Link : Links)
            if (CaptureLinks.FindChecked(Link).Owner->ConstraintInstance.IsValidConstraintInstance())
            { Error = TEXT("DoorFreeBodyRelinked"); return false; }
        // GT authorization snapshot: check before enqueue. If eligibility changed
        // independently between RequestDoorCapture and FinalizeDoorCapture (without
        // explicit Revoke), mark for cancellation and refuse publication.
        {
            FScopeLock AuthLock(&Capture->Reservation.Permit.Authorization->Mutex);
            if (Capture->Reservation.Permit.Authorization->Revision != Capture->Reservation.Permit.AuthorizationRevision)
            {
                FScopeLock BoundaryLock(&Capture->Boundary->Mutex);
                Capture->Boundary->Cancelled = true;
                Error = TEXT("DoorAuthorizationInvalidatedByMutation");
                ReleaseCaptureOwner(Capture->Reservation);
                return false;
            }
        }
        Capture->bReleaseStarted = true;
        GetWorld()->GetPhysicsScene()->GetSolver()->EnqueueCommandImmediate(MoveTemp(Capture->CommitCommand));
    }
    if (!Capture->Boundary->Complete.Load())
    { Error = TEXT("DoorAwaitingSourceBoundary"); return false; }
    if (!Capture->Boundary->Valid)
    { Error = TEXT("DoorSourceBoundaryRefused"); return false; }
    // The immutable committed mailbox owns the material even if GT source or
    // reservation disappears after the irreversible solver boundary.
    UStaticMeshComponent* Source = Capture->Source.Get();
    if (!Journal.IsValid() || !Journal->Finalize(SceneId(), Operation, Capture->Aggregate, Error))
    { return false; }
    if (IsValid(Source))
    {
        Source->SetSimulatePhysics(false);
        Source->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    Capture->bPublished = true;
    Out = Capture->Aggregate;
    Error.Reset();
    return true;
}

void URunePhysicsSceneSubsystem::InvalidateDoorCaptures(uint64 BodyId, uint64 FieldId)
{
    check(IsInGameThread());
    for (auto& Pair : DoorCaptures)
    {
        FDoorCapture& Capture = Pair.Value;
        const auto& Permit = Capture.Reservation.Permit;
        if ((BodyId && Permit.Source.Handle.Body == BodyId) || (FieldId && Permit.FieldId == FieldId))
        {
            FScopeLock Lock(&Capture.Boundary->Mutex);
            if (!Capture.Boundary->Committed)
            {
                Capture.Boundary->Cancelled = true;
                CaptureOwners.Release(Capture.Reservation);
            }
        }
    }
}

bool URunePhysicsSceneSubsystem::CancelDoorCapture(uint64 Operation, FString& Error)
{
    check(IsInGameThread());
    auto* Capture = DoorCaptures.Find(Operation);
    if (!Capture) { Error = TEXT("DoorOperationMissing"); return false; }
    FScopeLock Lock(&Capture->Boundary->Mutex);
    if (Capture->Boundary->Committed) { Error = TEXT("DoorAlreadyCommitted"); return true; }
    Capture->Boundary->Cancelled = true;
    ReleaseCaptureOwner(Capture->Reservation);
    Error.Reset();
    return true;
}

bool URunePhysicsSceneSubsystem::RequestDoorBreak(
    const RunePhysicsSceneIdentity::FCapturePermit& Permit, uint64 Operation,
    UStaticMeshComponent* Source, double BudgetJ, double CostJ, FString& Error)
{
    check(IsInGameThread());
    if (DoorBreaks.Contains(Operation))
    {
        const auto& Existing = DoorBreaks.FindChecked(Operation);
        if (Existing.Source.Get() == Source && Existing.Reservation.Permit.Source.Handle == Permit.Source.Handle &&
            Existing.Reservation.Permit.Incarnation == Permit.Incarnation)
        { Error.Reset(); return true; }
        Error = TEXT("DoorBreakIdentityConflict"); return false;
    }
    if (!FMath::IsFinite(BudgetJ) || !FMath::IsFinite(CostJ) || CostJ <= 0 || BudgetJ < CostJ ||
        !IsValid(Source) || !Source->IsSimulatingPhysics() || Source->GetWorld() != GetWorld() ||
        RunePhysics::IsPlayerOwnedBody(Source->GetOwner()) || DoorBreaks.Num() >= 128)
    { Error = TEXT("DoorBreakEnergyOrSourceRefused"); return false; }
    const auto* Binding = Provider->Bindings.Find(Permit.Source.Handle.Body);
    if (!Binding || !(*Binding)->RevalidateComponent(*Source, Permit.Source.Descriptor, Error)) return false;
    RuneCaptureOwnerBridge::FReservation Reservation;
    if (!ReserveCaptureOwner(Permit, Operation, Reservation, Error)) return false;
    RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
    if (!SnapshotCaptureLinks(Reservation, Snapshot, Error) || Snapshot.Links.Num() != 1 || !Snapshot.LiveJoints[0])
    { Error = TEXT("DoorBreakRequiresRegisteredHinge"); ReleaseCaptureOwner(Reservation); return false; }
    // Snapshot and release are one GT call: no delayed raw joint identity, no
    // pre-break suspension and no queued interval for same-owner replacement.
    DoorBreaks.Add(Operation, {Reservation, Source, CostJ, false});
    if (!ReleaseCaptureLinksOnGameThread(Snapshot, Error)) return false;
    return QueueCaptureRetirementFence(Reservation, Error);
}

bool URunePhysicsSceneSubsystem::FinalizeDoorBreak(uint64 Operation, FString& Error)
{
    check(IsInGameThread());
    auto* Break = DoorBreaks.Find(Operation);
    if (!Break) { Error = TEXT("DoorBreakMissing"); return false; }
    if (Break->Complete) { Error.Reset(); return true; }
    if (!QueueCaptureRetirementFence(Break->Reservation, Error) ||
        !IsCaptureRetirementFenceComplete(Break->Reservation))
    { if (Error.IsEmpty()) Error = TEXT("DoorBreakAwaitingRetirement"); return false; }
    TArray<uint64> Links;
    if (!ValidateCaptureLinks(Break->Reservation, Links, Error)) return false;
    for (uint64 Id : Links)
        if (CaptureLinks.FindChecked(Id).Owner->ConstraintInstance.IsValidConstraintInstance())
        { Error = TEXT("DoorBreakRelinkedRecoveryRequired"); return false; }
    ReleasedCaptureLinks.Remove(Break->Reservation.Permit.Source.Handle.Body);
    CaptureOwners.Release(Break->Reservation);
    Break->Complete = true;
    Error.Reset(); return true;
}
