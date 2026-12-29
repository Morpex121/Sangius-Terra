// ARS-08 test-only isolated integration harness (default-OFF; never constructed by production startup).
#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsContracts.h"
#include "ARS/ArsMutableVisualBackend.h"
#include "ARS/ArsSpatialPolicy.h"
#include "ARS/ArsStaticVisualBackend.h"

class UWorld;

namespace ArsIntegration
{
    struct FScenarioEntity
    {
        bool bMutable = false;
        ArsContracts::FWorldEntityRecord Record;
        ArsStaticVisual::FEntitySpec StaticSpec;
        ArsMutable::FSnapshotEntity MutableSpec;
    };

    struct FConfig
    {
        bool bEnableArs = false;
        int32 StaticMaxInstances = 4096;
        int32 StaticMaxEntities = 4096;
        int32 StaticMaxGroups = 16;
        int32 StaticMaxPending = 4096;
        int32 StaticMaxWorkPerFlush = 64;
        int32 MutableMaxEntities = 128;
        int32 MutableMaxJobs = 64;
        int32 MutableMaxInFlightBytes = 1 << 20;
        int32 MutableMaxMeshBytes = 1 << 20;
        int32 MutableMaxTriangles = 256;
        int32 MutableMaxVertices = 256;
        ArsSpatial::FCaps SpatialCaps = ArsSpatial::FCaps();
    };

    struct FStepResult
    {
        int32 StaticActive = 0;
        int32 StaticPending = 0;
        int32 MutableActive = 0;
        int32 MutablePending = 0;
        int32 SpatialResidents = 0;
        int32 SpatialEvents = 0;
        int32 SpatialCandidates = 0;
        FString AuthorityDigest;
        FString StaticDigest;
        FString MutableDigest;
    };

    void GenerateScenario(const FString& WorldId, int32 StaticCount, int32 MutableCount, TArray<FScenarioEntity>& OutEntities);

    class FArsIntegrationHarness
    {
    public:
        FArsIntegrationHarness();
        ~FArsIntegrationHarness();

        bool Initialize(UWorld* InWorld, const FConfig& InConfig, FString& OutError);
        void Shutdown();
        bool IsEnabled() const { return bEnabled; }
        bool IsInitialized() const { return bInitialized; }
        bool IsDefaultOffInNormalStartup() const { return true; }

        bool ApplyScenario(const TArray<FScenarioEntity>& Entities, const TArray<FString>& Tombstones,
                           int64 Sequence, FString& OutReason, const FString& WorldIdOverride = FString());
        FStepResult Step(float DeltaSeconds, const FVector& Camera, int32 WorkBudget = 32);

        const ArsContracts::FArsWorldSnapshotTestDouble& GetAuthority() const { return Authority; }
        const ArsStaticVisual::FArsStaticVisualBackend& GetStaticBackend() const { return StaticBackend; }
        const ArsMutable::FArsMutableVisualBackend& GetMutableBackend() const { return MutableBackend; }
        const ArsSpatial::FArsSpatialPolicy& GetSpatialPolicy() const { return SpatialPolicy; }

    private:
        bool bInitialized = false;
        bool bEnabled = false;
        FConfig Config;
        FString WorldId;
        TWeakObjectPtr<UWorld> WorldWeak;
        ArsContracts::FArsWorldSnapshotTestDouble Authority;
        ArsStaticVisual::FArsStaticVisualBackend StaticBackend;
        ArsMutable::FArsMutableVisualBackend MutableBackend;
        ArsSpatial::FArsSpatialPolicy SpatialPolicy;
        TSet<FString> KnownSpatialIds;
        int64 LastSequence = 0;
        int64 LastVisitedCandidates = 0;
    };
}

#endif // WITH_DEV_AUTOMATION_TESTS
