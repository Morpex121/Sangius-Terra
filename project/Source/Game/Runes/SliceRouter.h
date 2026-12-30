#pragma once

#include "CoreMinimal.h"
#include "Levels/MaterialLabSliceBody.h"

class AActor;
class UWorld;

// SLICE-4: opt-in registry routing the cut trigger (Claw / sword / cut rune)
// through the SLICE-3 slicer instead of runtime GC. GC stays for shatter.
namespace SliceRouter
{
GAME_API void RegisterSliceable(AActor* Actor);

// COMPOUND-1: the body is a compound of convex parts in the frame of its root
// primitive; a cut divides only the crossed parts and spawns <=2 side actors.
GAME_API void RegisterCompound(AActor* Actor, const CompoundGeometry::FCompound& PartsInRootFrame);
GAME_API bool IsCompound(AActor* Actor);
GAME_API uint64 VisualRevision(AActor* Actor);
GAME_API uint64 VisualMembershipEpoch();
GAME_API void CollectVisualBodies(const UWorld* World, TArray<TWeakObjectPtr<AActor>>& Out);
GAME_API bool GetRegisteredCompound(AActor* Actor, CompoundGeometry::FCompound& Out);

// Cut normal N = normalized aim direction (canon default "across the beam");
// blade orientation is deferred polish. Hides the source on success.
// Optional OutLedger exposes the exact SLICE-3 mass/energy ledger.
GAME_API bool IsProcedural(AActor* Actor);
GAME_API bool TryImpact(AActor* Target, FVector Normal);
struct FCutWork
{
    double LimitJ=0.;
    bool bRejected=false;
};
GAME_API bool TrySlice(AActor* Target, FVector P, FVector N, float R,
	MaterialLabSliceBody::FSliceCutLedger* OutLedger = nullptr, TArray<AActor*>* OutNewPieces = nullptr, FCutWork* Work = nullptr);

// Last successful cut ledger (diagnostics + wiring tests). False before any cut.
GAME_API bool GetLastCutLedger(MaterialLabSliceBody::FSliceCutLedger& Out);
}