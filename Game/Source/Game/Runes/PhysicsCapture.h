#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace PhysicsCapture
{
/** State of a chain captured by a gravity field.
 *
 * EntryPointM is the field boundary anchor found by the raycast. ExternalEndpointM
 * is the outside anchor supplied by the caller and is never consumed or modified.
 */
struct FChainCaptureState
{
    uint64 SourceId = 0;
    uint64 AggregateId = 0;
    double MassKg = 0.0;
    double COM_delta_m = 0.0;
    FVector EntryPointM = FVector::ZeroVector;
    FVector ExternalEndpointM = FVector::ZeroVector;
    uint64 OperationId = 0;
    FString Timestamp;
    bool bIsActive = false;
    bool bEndpointPreserved = false;
};

/** Typed view of the metadata persisted for a chain capture operation. */
struct FCaptureJournalEntry
{
    uint64 source_id = 0;
    uint64 aggregate_id = 0;
    double mass_kg = 0.0;
    double COM_delta_m = 0.0;
    uint64 op_id = 0;
    FString timestamp;
};

/** Capture a chain by tracing from its external endpoint into the gravity field. */
GAME_API bool CaptureChainInGravityField(
    UWorld* InWorld,
    uint64 SourceId,
    uint64 AggregateId,
    double MassKg,
    const FVector& ExternalEndpointM,
    const FVector& FieldCenterM,
    double FieldRadiusM,
    const FVector& COMLocationM,
    FChainCaptureState& OutState);

/** Capture from a previously resolved entry point while preserving the outside anchor. */
GAME_API bool CaptureChainInGravityField(
    uint64 SourceId,
    uint64 AggregateId,
    const FVector& EntryPointM,
    const FVector& ExternalEndpointM,
    double MassKg,
    double COM_delta_m,
    FChainCaptureState& OutState);

/** Capture admission with explicit gameplay ownership. Player-owned bodies are rejected. */
GAME_API bool CaptureChainInGravityField(
    uint64 SourceId,
    uint64 AggregateId,
    const FVector& EntryPointM,
    const FVector& ExternalEndpointM,
    double MassKg,
    double COM_delta_m,
    bool bIsPlayerOwned,
    FChainCaptureState& OutState);

/** Create and persist the required journal record for a successful capture. */
GAME_API bool CreateCaptureJournalEntry(
    const FChainCaptureState& CaptureState,
    FCaptureJournalEntry& OutEntry);

/** Return the serialized journal record for an operation, when it exists. */
GAME_API const FString* GetCaptureJournalEntry(uint64 OperationId);

GAME_API bool ReleaseChainCapture(uint64 SourceId);
/** Cancel a capture before commit; the source becomes available again. */
GAME_API bool CancelCapture(uint64 SourceId);
GAME_API int32 GetActiveCaptureCount();
GAME_API uint64 GetCaptureOperationId(uint64 SourceId);
GAME_API bool IsChainEndpointPreserved(const FChainCaptureState& State);
/** Verify that capture retained two distinct anchors, including the external endpoint. */
GAME_API bool VerifyChainEndpointPreserved(const FChainCaptureState& State);
} // namespace PhysicsCapture
