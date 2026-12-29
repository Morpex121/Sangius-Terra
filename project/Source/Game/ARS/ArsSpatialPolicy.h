// ARS-04 bounded spatial / streaming / LOD residency policy (DEFAULT OFF, source reusable).
// Pure deterministic policy; visual residency only. Does not delete entities, own physics,
// collide, stream assets, or replace UE frustum culling/ISM/HISM.
#pragma once

#include "CoreMinimal.h"

namespace ArsSpatial
{
    inline const int32 HardMaxCells = 8192;
    inline const int32 HardMaxCandidatesPerTick = 4096;
    inline const int32 HardMaxTransitionsPerTick = 512;
    inline const int32 HardMaxEntities = 131072;
    inline const int32 HardMaxProtected = 256;

    enum class ETier : uint8
    {
        None = 0,
        Near = 1,
        Mid = 2,
        Far = 3,
    };

    enum class EEventType : uint8
    {
        Keep = 0,
        EnterTier = 1,
        ChangeTier = 2,
        EvictVisual = 3,
    };

    struct FCaps
    {
        float CellSizeCm = 4096.0f;
        float NearCm = 3000.0f;
        float MidCm = 9000.0f;
        float FarCm = 16000.0f;
        float HysteresisRatio = 1.15f;
        float DwellSeconds = 0.2f;
        float TeleportThresholdCm = 20000.0f;
        int32 MaxEntities = 32768;
        int32 MaxCells = 8192;
        int32 MaxCandidatesPerTick = 512;
        int32 MaxTransitionsPerTick = 128;
        int32 MaxEvictionsPerTick = 64;
        int32 MaxProtectedEntities = 256;
        int32 NearBudget = 256;
        int32 MidBudget = 512;
        int32 FarBudget = 1024;
    };

    struct FEntity
    {
        FString EntityId;
        FVector Location = FVector::ZeroVector;
        float RadiusCm = 0.0f;
        int32 Generation = 1;
        int32 Revision = 1;
        bool bProtected = false;
        ETier CurrentTier = ETier::None;
        ETier PendingTier = ETier::None;
        float PendingTime = 0.0f;
        int32 PendingEpoch = 0;
    };

    struct FResidencyEvent
    {
        EEventType Type = EEventType::Keep;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        ETier OldTier = ETier::None;
        ETier NewTier = ETier::None;
        FVector Location = FVector::ZeroVector;
    };

    struct FStats
    {
        int64 Ticks = 0;
        int64 Queries = 0;
        int64 VisitedCells = 0;
        int64 CandidatesVisited = 0;
        int64 Entered = 0;
        int64 Changed = 0;
        int64 Evicted = 0;
        int64 DeferredOptional = 0;
        int64 DeferredTransitionCap = 0;
        int64 DeferredEvictionCap = 0;
        int64 ProtectedUnsatisfied = 0;
        int64 CandidateCapHits = 0;
        int64 Teleports = 0;
        bool bLastTickCapHit = false;
    };

    class FArsSpatialPolicy
    {
    public:
        FArsSpatialPolicy() = default;

        bool Initialize(const FCaps& InCaps, FString& OutError);
        void Shutdown();
        bool IsInitialized() const { return bInitialized; }

        bool UpsertEntity(const FEntity& Entity, FString& OutError);
        bool RemoveEntity(const FString& EntityId, FString& OutError);
        bool Tick(const FVector& CameraLocation, float DeltaSeconds,
                  TArray<FResidencyEvent>& OutEvents, FString* OutReason = nullptr);
        void ResetResidency(TArray<FResidencyEvent>& OutEvents);

        const FEntity* FindEntity(const FString& EntityId) const;
        int32 GetEntityCount() const { return Entities.Num(); }
        int32 GetResidentCount(ETier Tier) const;
        int32 GetProtectedCount() const { return ProtectedKeys.Num(); }
        int32 GetCellCount() const { return Cells.Num(); }
        const FCaps& GetCaps() const { return Caps; }
        const FStats& GetStats() const { return Stats; }
        bool IsDefaultActivationEnabled() const { return false; }
        bool bAutomaticActuator = false;
        FString ActuatorGrant = TEXT("NONE_IN_THIS_GATE");

    private:
        FIntVector CellOf(const FVector& Location) const;
        static ETier RawTierForDistance(const FCaps& InCaps, float Distance);
        ETier DesiredTierWithHysteresis(const FEntity& Entity, float Distance) const;
        void RemoveFromCell(const FString& EntityId, const FVector& Location);
        void AddToCell(const FString& EntityId, const FVector& Location);

        bool bInitialized = false;
        FCaps Caps;
        TMap<FString, FEntity> Entities;
        TMap<FIntVector, TArray<FString>> Cells;
        TSet<FString> ProtectedKeys;
        TSet<FString> ResidentKeys;
        int32 TierResidentCounts[4] = { 0, 0, 0, 0 };
        FVector LastCamera = FVector::ZeroVector;
        bool bHasLastCamera = false;
        int32 CameraEpoch = 1;
        FStats Stats;
    };
}
