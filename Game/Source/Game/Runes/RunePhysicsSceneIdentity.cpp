#include "RunePhysicsSceneIdentity.h"
#include "Templates/UnrealTemplate.h"

namespace RunePhysicsSceneIdentity
{
bool FBodyDescriptor::IsValid() const
{
    return PersistentId.IsValid() && Body != 0 && SourceId != 0 &&
        ShapeRevision != 0 && MaterialRevision != 0 && Certificate != 0;
}

bool FBodyDescriptor::operator==(const FBodyDescriptor& Other) const
{
    return PersistentId == Other.PersistentId && Body == Other.Body && SourceId == Other.SourceId &&
        SourceRevision == Other.SourceRevision && ShapeRevision == Other.ShapeRevision &&
        MaterialRevision == Other.MaterialRevision && Certificate == Other.Certificate;
}

FSceneRegistry::FSceneRegistry(const TSharedRef<const ISourceAuthorityProvider>& InProvider, int32 InCapacity)
    : SceneId(FGuid::NewGuid()), Provider(InProvider), Capacity(FMath::Max(0, InCapacity))
{
    check(IsInGameThread());
    Bodies.Reserve(Capacity);
}

bool FSceneRegistry::Enroll(const FBodyDescriptor& Descriptor, FSourceAuthority& Out, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress || !Descriptor.IsValid())
    {
        Error = TEXT("InvalidDescriptorOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    const FRecord* Existing = Bodies.Find(Descriptor.Body);
    if ((Existing && (Existing->bActive || Existing->Generation == MAX_uint64 ||
        Existing->Descriptor.PersistentId != Descriptor.PersistentId)) ||
        (!Existing && Bodies.Num() >= Capacity))
    {
        Error = TEXT("DuplicateBodyOrIdentityCapacity");
        return false;
    }
    for (const TPair<uint64, FRecord>& Pair : Bodies)
    {
        if (Pair.Key != Descriptor.Body && Pair.Value.Descriptor.PersistentId == Descriptor.PersistentId)
        {
            Error = TEXT("PersistentIdentityAlias");
            return false;
        }
    }
    FSourceAuthority Candidate;
    Candidate.Handle = {SceneId, Descriptor.Body, Existing ? Existing->Generation + 1 : 1};
    Candidate.Descriptor = Descriptor;
    if (!Provider->Revalidate(Candidate, Error))
    {
        return false;
    }
    FRecord Record;
    Record.Descriptor = Descriptor;
    Record.Generation = Candidate.Handle.Generation;
    Record.bActive = true;
    Bodies.Add(Descriptor.Body, Record);
    ++ActiveCount;
    Out = Candidate;
    Error.Reset();
    return true;
}

bool FSceneRegistry::IsCurrent(const FBodyHandle& Handle) const
{
    check(IsInGameThread());
    if (!Handle.IsValid() || Handle.Scene != SceneId)
    {
        return false;
    }
    const FRecord* Record = Bodies.Find(Handle.Body);
    return Record && Record->bActive && Record->Generation == Handle.Generation;
}

bool FSceneRegistry::Revoke(const FBodyHandle& Handle, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress || !IsCurrent(Handle))
    {
        Error = TEXT("StaleHandleOrReentry");
        return false;
    }
    Bodies.FindChecked(Handle.Body).bActive = false;
    --ActiveCount;
    Error.Reset();
    return true;
}

bool FSceneRegistry::Resolve(const FBodyHandle& Handle, FSourceAuthority& Out, FString& Error) const
{
    check(IsInGameThread());
    if (bOperationInProgress || !IsCurrent(Handle))
    {
        Error = TEXT("StaleHandleOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    FSourceAuthority Candidate;
    Candidate.Handle = Handle;
    Candidate.Descriptor = Bodies.FindChecked(Handle.Body).Descriptor;
    if (!Provider->Revalidate(Candidate, Error))
    {
        return false;
    }
    Out = Candidate;
    Error.Reset();
    return true;
}

bool FSceneRegistry::RegisterCaptureField(uint64 FieldId, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress || FieldId == 0 || CaptureFields.Num() >= Capacity ||
        CaptureFields.Contains(FieldId) || NextFieldIncarnation == MAX_uint64)
    {
        Error = TEXT("InvalidDuplicateOrCapacityCaptureField");
        return false;
    }
    CaptureFields.Add(FieldId);
    FieldIncarnations.Add(FieldId, ++NextFieldIncarnation);
    Error.Reset();
    return true;
}

bool FSceneRegistry::RevokeCaptureField(uint64 FieldId, FString& Error)
{
    check(IsInGameThread());
    if (bOperationInProgress || FieldId == 0 || !CaptureFields.Contains(FieldId))
    {
        Error = TEXT("UnknownOrReentrantCaptureField");
        return false;
    }
    FieldIncarnations.Remove(FieldId);
    CapturePolicies.Remove(FieldId);
    CaptureFields.Remove(FieldId);
    Error.Reset();
    return true;
}

bool FSceneRegistry::ArbitrateCaptureFields(const FBodyHandle& Handle,
    const TArray<uint64>& CompleteEligibleFields, uint64& WinningField, FString& Error) const
{
    check(IsInGameThread());
    if (bOperationInProgress || !IsCurrent(Handle) || CompleteEligibleFields.Num() > Capacity)
    {
        Error = TEXT("StaleHandleReentryOrFieldBudget");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    uint64 Candidate = MAX_uint64;
    TSet<uint64> Seen;
    for (const uint64 FieldId : CompleteEligibleFields)
    {
        if (FieldId == 0 || !CaptureFields.Contains(FieldId) || Seen.Contains(FieldId))
        {
            Error = TEXT("MalformedOrUnregisteredFieldSet");
            return false;
        }
        Seen.Add(FieldId);
        Candidate = FMath::Min(Candidate, FieldId);
    }
    if (!Provider->Revalidate({Handle, Bodies.FindChecked(Handle.Body).Descriptor}, Error))
    {
        return false;
    }
    WinningField = CompleteEligibleFields.IsEmpty() ? 0 : Candidate;
    Error.Reset();
    return true;
}

bool FSceneRegistry::RegisterCaptureField(uint64 FieldId,
    const TSharedRef<const ICaptureFieldEligibility>& Eligibility, FString& Error)
{
    if (!RegisterCaptureField(FieldId, Error)) { return false; }
    CapturePolicies.Add(FieldId, Eligibility);
    return true;
}

bool FSceneRegistry::DiscoverCaptureWinner(const FBodyHandle& Handle,
    uint64& WinningField, FString& Error) const
{
    check(IsInGameThread());
    if (bOperationInProgress || !IsCurrent(Handle))
    {
        Error = TEXT("StaleHandleOrReentry");
        return false;
    }
    TGuardValue<bool> Guard(bOperationInProgress, true);
    const FSourceAuthority Source{Handle, Bodies.FindChecked(Handle.Body).Descriptor};
    if (!Provider->Revalidate(Source, Error)) { return false; }
    // Sort evaluation as well as selection: no dependence on TSet iteration order.
    TArray<uint64> Ordered = CaptureFields.Array();
    Ordered.Sort();
    uint64 Candidate = 0;
    for (const uint64 FieldId : Ordered)
    {
        const auto* Policy = CapturePolicies.Find(FieldId);
        if (!Policy)
        {
            Error = TEXT("CaptureFieldEligibilityUnavailable");
            return false;
        }
        bool bEligible = false;
        if (!(*Policy)->Evaluate(Source, bEligible, Error)) { return false; }
        if (bEligible && Candidate == 0) { Candidate = FieldId; }
    }
    // Callbacks may observe external source changes; do not publish a stale decision.
    if (!Provider->Revalidate(Source, Error)) { return false; }
    WinningField = Candidate;
    Error.Reset();
    return true;
}

bool FSceneRegistry::PrepareCapture(const FBodyHandle& Handle, FCapturePermit& Out, FString& Error) const
{
    uint64 Winner = 0;
    if (!DiscoverCaptureWinner(Handle, Winner, Error)) { return false; }
    if (Winner == 0) { Error = TEXT("NoEligibleCaptureField"); return false; }
    FCapturePermit Candidate;
    Candidate.Source = {Handle, Bodies.FindChecked(Handle.Body).Descriptor};
    Candidate.FieldId = Winner;
    Candidate.Incarnation = FieldIncarnations.FindChecked(Winner);
    Candidate.Authorization = CapturePolicies.FindChecked(Winner)->Authorization();
    {
        FScopeLock Lock(&Candidate.Authorization->Mutex);
        Candidate.AuthorizationRevision = Candidate.Authorization->Revision;
    }
    Out = Candidate;
    Error.Reset();
    return true;
}

bool FSceneRegistry::ValidateCapture(const FCapturePermit& Permit, FString& Error) const
{
    check(IsInGameThread());
    const uint64* Incarnation = FieldIncarnations.Find(Permit.FieldId);
    if (bOperationInProgress || !IsCurrent(Permit.Source.Handle) || !Incarnation ||
        *Incarnation != Permit.Incarnation ||
        !(Bodies.FindChecked(Permit.Source.Handle.Body).Descriptor == Permit.Source.Descriptor))
    {
        Error = TEXT("StaleCapturePermit");
        return false;
    }
    const auto* Policy = CapturePolicies.Find(Permit.FieldId);
    if (!Policy || Permit.Authorization != (*Policy)->Authorization())
    { Error = TEXT("CaptureAuthorizationMissing"); return false; }
    {
        FScopeLock Lock(&Permit.Authorization->Mutex);
        if (Permit.AuthorizationRevision != Permit.Authorization->Revision)
        { Error = TEXT("CaptureAuthorizationChanged"); return false; }
    }
    uint64 Winner = 0;
    if (!DiscoverCaptureWinner(Permit.Source.Handle, Winner, Error)) { return false; }
    if (Winner != Permit.FieldId) { Error = TEXT("CaptureWinnerChanged"); return false; }
    Error.Reset();
    return true;
}

}
