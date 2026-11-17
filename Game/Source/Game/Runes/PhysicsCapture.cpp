#include "PhysicsCapture.h"
#include "CaptureLogic.h"

#include "Engine/World.h"
#include "HAL/CriticalSection.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeLock.h"

namespace PhysicsCapture
{
namespace
{
struct FRaycastEntry
{
    FVector Point = FVector::ZeroVector;
    bool bValid = false;
};

FCriticalSection CaptureMutex;
TMap<uint64, FChainCaptureState> ActiveCapturesBySource;
TMap<uint64, FString> JournalByOperation;
uint64 NextOperationId = 1000;

bool IsFiniteVector(const FVector& Value)
{
    return FMath::IsFinite(Value.X) && FMath::IsFinite(Value.Y) && FMath::IsFinite(Value.Z);
}

bool FindGravityFieldEntry(
    UWorld* InWorld,
    const FVector& ExternalEndpointM,
    const FVector& FieldCenterM,
    double FieldRadiusM,
    FRaycastEntry& OutEntry)
{
    if (InWorld == nullptr || !IsFiniteVector(ExternalEndpointM) ||
        !IsFiniteVector(FieldCenterM) || !FMath::IsFinite(FieldRadiusM) || FieldRadiusM <= 0.0)
    {
        return false;
    }

    const FVector ToCenter = FieldCenterM - ExternalEndpointM;
    const double DistanceSquared = ToCenter.SizeSquared();
    const double RadiusSquared = FieldRadiusM * FieldRadiusM;
    if (!FMath::IsFinite(DistanceSquared) || DistanceSquared <= RadiusSquared)
    {
        return false;
    }

    const FVector Direction = ToCenter.GetSafeNormal();
    if (Direction.IsNearlyZero())
    {
        return false;
    }

    // This is the gravity-field raycast: the ray starts at the external endpoint,
    // so the endpoint remains an independent anchor and cannot become the hit.
    const double Projection = FVector::DotProduct(ToCenter, Direction);
    const double Discriminant = Projection * Projection - (DistanceSquared - RadiusSquared);
    if (!FMath::IsFinite(Discriminant) || Discriminant < 0.0)
    {
        return false;
    }

    const double EntryDistance = Projection - FMath::Sqrt(FMath::Max(0.0, Discriminant));
    if (!FMath::IsFinite(EntryDistance) || EntryDistance < 0.0)
    {
        return false;
    }

    OutEntry.Point = ExternalEndpointM + Direction * EntryDistance;
    OutEntry.bValid = IsFiniteVector(OutEntry.Point) &&
        !OutEntry.Point.Equals(ExternalEndpointM, KINDA_SMALL_NUMBER);
    return OutEntry.bValid;
}

uint64 AllocateOperationId()
{
    FScopeLock Lock(&CaptureMutex);
    if (NextOperationId == MAX_uint64)
    {
        return 0;
    }
    return ++NextOperationId;
}

bool IsValidTimestamp(const FString& Timestamp)
{
    FDateTime ParsedTimestamp;
    return !Timestamp.IsEmpty() && FDateTime::ParseIso8601(*Timestamp, ParsedTimestamp) &&
        ParsedTimestamp.GetTicks() > 0;
}

FString SerializeJournalEntry(const FCaptureJournalEntry& Entry)
{
    return FString::Printf(
        TEXT("{\"source_id\":%llu,\"aggregate_id\":%llu,\"mass_kg\":%.17g,\"COM_delta_m\":%.17g,\"op_id\":%llu,\"timestamp\":\"%s\"}"),
        static_cast<unsigned long long>(Entry.source_id),
        static_cast<unsigned long long>(Entry.aggregate_id),
        Entry.mass_kg,
        Entry.COM_delta_m,
        static_cast<unsigned long long>(Entry.op_id),
        *Entry.timestamp);
}

bool BuildCaptureState(
    uint64 SourceId,
    uint64 AggregateId,
    const FVector& EntryPointM,
    const FVector& ExternalEndpointM,
    double MassKg,
    double COM_delta_m,
    FChainCaptureState& OutState)
{
    if (SourceId == 0 || AggregateId == 0 || !IsFiniteVector(EntryPointM) ||
        !IsFiniteVector(ExternalEndpointM) || !FMath::IsFinite(MassKg) || MassKg <= 0.0 ||
        !FMath::IsFinite(COM_delta_m) || COM_delta_m < 0.0 ||
        EntryPointM.Equals(ExternalEndpointM, KINDA_SMALL_NUMBER))
    {
        return false;
    }

    FChainCaptureState Candidate;
    Candidate.SourceId = SourceId;
    Candidate.AggregateId = AggregateId;
    Candidate.MassKg = MassKg;
    Candidate.COM_delta_m = COM_delta_m;
    Candidate.EntryPointM = EntryPointM;
    Candidate.ExternalEndpointM = ExternalEndpointM;
    Candidate.OperationId = AllocateOperationId();
    Candidate.Timestamp = FDateTime::UtcNow().ToIso8601();
    Candidate.bIsActive = true;
    Candidate.bEndpointPreserved = true;

    if (Candidate.OperationId == 0 || !IsValidTimestamp(Candidate.Timestamp) ||
        !IsChainEndpointPreserved(Candidate))
    {
        return false;
    }

    {
        FScopeLock Lock(&CaptureMutex);
        if (ActiveCapturesBySource.Contains(SourceId))
        {
            return false;
        }
        ActiveCapturesBySource.Add(SourceId, Candidate);
        OutState = Candidate;
    }

    FCaptureJournalEntry JournalEntry;
    if (!CreateCaptureJournalEntry(OutState, JournalEntry))
    {
        ReleaseChainCapture(SourceId);
        return false;
    }
    return true;
}
} // namespace

bool CaptureChainInGravityField(
    UWorld* InWorld,
    uint64 SourceId,
    uint64 AggregateId,
    double MassKg,
    const FVector& ExternalEndpointM,
    const FVector& FieldCenterM,
    double FieldRadiusM,
    const FVector& COMLocationM,
    FChainCaptureState& OutState)
{
    if (!IsFiniteVector(COMLocationM))
    {
        return false;
    }

    FRaycastEntry Entry;
    if (!FindGravityFieldEntry(InWorld, ExternalEndpointM, FieldCenterM, FieldRadiusM, Entry))
    {
        return false;
    }

    const double COM_delta_m = FVector::Distance(COMLocationM, Entry.Point);
    return FMath::IsFinite(COM_delta_m) && BuildCaptureState(
        SourceId, AggregateId, Entry.Point, ExternalEndpointM, MassKg, COM_delta_m, OutState);
}

bool CaptureChainInGravityField(
    uint64 SourceId,
    uint64 AggregateId,
    const FVector& EntryPointM,
    const FVector& ExternalEndpointM,
    double MassKg,
    double COM_delta_m,
    FChainCaptureState& OutState)
{
    return CaptureChainInGravityField(SourceId, AggregateId, EntryPointM, ExternalEndpointM,
        MassKg, COM_delta_m, false, OutState);
}

bool CaptureChainInGravityField(
    uint64 SourceId,
    uint64 AggregateId,
    const FVector& EntryPointM,
    const FVector& ExternalEndpointM,
    double MassKg,
    double COM_delta_m,
    bool bIsPlayerOwned,
    FChainCaptureState& OutState)
{
    if (bIsPlayerOwned)
    {
        return false;
    }
    return BuildCaptureState(
        SourceId, AggregateId, EntryPointM, ExternalEndpointM, MassKg, COM_delta_m, OutState);
}

bool CreateCaptureJournalEntry(const FChainCaptureState& CaptureState, FCaptureJournalEntry& OutEntry)
{
    if (CaptureState.SourceId == 0 || CaptureState.AggregateId == 0 ||
        CaptureState.OperationId == 0 || !FMath::IsFinite(CaptureState.MassKg) ||
        CaptureState.MassKg <= 0.0 || !FMath::IsFinite(CaptureState.COM_delta_m) ||
        CaptureState.COM_delta_m < 0.0 || !IsValidTimestamp(CaptureState.Timestamp) ||
        !IsChainEndpointPreserved(CaptureState))
    {
        return false;
    }

    OutEntry.source_id = CaptureState.SourceId;
    OutEntry.aggregate_id = CaptureState.AggregateId;
    OutEntry.mass_kg = CaptureState.MassKg;
    OutEntry.COM_delta_m = CaptureState.COM_delta_m;
    OutEntry.op_id = CaptureState.OperationId;
    OutEntry.timestamp = CaptureState.Timestamp;

    const FString SerializedEntry = SerializeJournalEntry(OutEntry);
    FScopeLock Lock(&CaptureMutex);
    JournalByOperation.Add(OutEntry.op_id, SerializedEntry);
    return true;
}

const FString* GetCaptureJournalEntry(uint64 OperationId)
{
    FScopeLock Lock(&CaptureMutex);
    const FString* Entry = JournalByOperation.Find(OperationId);
    if (Entry == nullptr)
    {
        return nullptr;
    }

    // The pointer remains valid until the next mutation of the journal map. Callers
    // use this as a read-only diagnostic view while the capture lock protects lookup.
    return Entry;
}

bool CancelCapture(uint64 SourceId)
{
    return ReleaseChainCapture(SourceId);
}

bool ReleaseChainCapture(uint64 SourceId)
{
    FScopeLock Lock(&CaptureMutex);
    FChainCaptureState* State = ActiveCapturesBySource.Find(SourceId);
    if (State == nullptr)
    {
        return false;
    }
    State->bIsActive = false;
    ActiveCapturesBySource.Remove(SourceId);
    return true;
}

int32 GetActiveCaptureCount()
{
    FScopeLock Lock(&CaptureMutex);
    return ActiveCapturesBySource.Num();
}

uint64 GetCaptureOperationId(uint64 SourceId)
{
    FScopeLock Lock(&CaptureMutex);
    const FChainCaptureState* State = ActiveCapturesBySource.Find(SourceId);
    return State != nullptr ? State->OperationId : 0;
}

bool IsChainEndpointPreserved(const FChainCaptureState& State)
{
    return State.bEndpointPreserved && !State.EntryPointM.Equals(State.ExternalEndpointM, KINDA_SMALL_NUMBER);
}

bool VerifyChainEndpointPreserved(const FChainCaptureState& State)
{
    return IsChainEndpointPreserved(State);
}

} // namespace PhysicsCapture
