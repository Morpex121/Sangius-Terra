// ARS-01-NATIVE-CLOSURE test-only native scene builder, separate thread/GPU/RAM/VRAM
// instrumentation and diagnostic capture command. Compiled only with WITH_DEV_AUTOMATION_TESTS.
// No production hooks, no persistence, no gameplay/physics/collision writes, no CVar writes.
#include "Misc/AutomationTest.h"
#include <initializer_list>

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsNativeBenchmark.h"
#include "ARS/ArsNativeFixtureCore.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkyLight.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HighResScreenshot.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "RHIDefinitions.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#include "UnrealClient.h"

namespace ArsNativeBenchmarkHarness
{
    struct FSceneFixture
    {
        TArray<AActor*> SpawnedActors;
        TArray<AActor*> SpawnedCameras;
        TArray<AActor*> SpawnedLights;
        AActor* IsmActor = nullptr;
        UInstancedStaticMeshComponent* IsmComponent = nullptr;
        AActor* FallbackIsmActor = nullptr;
        UInstancedStaticMeshComponent* FallbackIsm = nullptr;
        TMap<FString, AActor*> EntityActors;
        FString CaseId;
        FString PlacementDigest;
        int32 SpawnedActorCount = 0;
        int32 IsmInstanceCount = 0;
        bool bMutableMockScriptRan = false;
        int32 MutableSwapCycles = 0;
        bool bTombstoneExcluded = false;
        bool bMockDigestStable = false;
    };

    static bool SpawnFixedLighting(UWorld* World, FSceneFixture& Fixture, FString& OutError)
    {
        ADirectionalLight* FixedLight = World->SpawnActor<ADirectionalLight>(FVector(0.0, 0.0, 500.0), FRotator(-45.0, 35.0, 0.0));
        ASkyAtmosphere* FixedAtmosphere = World->SpawnActor<ASkyAtmosphere>(FVector::ZeroVector, FRotator::ZeroRotator);
        ASkyLight* FixedSkyLight = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 600.0), FRotator::ZeroRotator);
        if (!FixedLight || !FixedAtmosphere || !FixedSkyLight)
        {
            OutError = TEXT("SPAWN_FIXED_LIGHTING_FAILED");
            return false;
        }
        FixedLight->Tags.Add(FName(TEXT("ARS_BENCH")));
        FixedAtmosphere->Tags.Add(FName(TEXT("ARS_BENCH")));
        FixedSkyLight->Tags.Add(FName(TEXT("ARS_BENCH")));
        Fixture.SpawnedLights.Add(FixedLight);
        Fixture.SpawnedLights.Add(FixedAtmosphere);
        Fixture.SpawnedLights.Add(FixedSkyLight);
        return true;
    }

    static bool RunMutableMockScript(FSceneFixture& Fixture, UWorld* World, UStaticMesh* Cube, UMaterialInterface* Material,
        const FTransform& E01Transform, bool bDoSwaps, FString& OutError)
    {
        using namespace ArsNative;
        FNativeFixtureManager Manager(TEXT("asset://ars/native-s3-mock"), 1, 16, 64);
        FNativeSnapshot Initial;
        Initial.WorldId = Manager.WorldId;
        Initial.Epoch = 1;
        Initial.Sequence = 1;
        for (int32 Index = 1; Index <= 12; ++Index)
        {
            FNativeEntity Entity;
            Entity.EntityId = FString::Printf(TEXT("e%02d"), Index);
            Entity.AllowedModes.Add(ERepresentationMode::Near);
            Entity.AllowedModes.Add(ERepresentationMode::Fallback);
            Initial.Entities.Add(Entity);
        }
        FString Reason;
        if (!Manager.ApplySnapshot(Initial, Reason))
        {
            OutError = FString::Printf(TEXT("MOCK_INITIAL_SNAPSHOT_FAILED:%s"), *Reason);
            return false;
        }
        Fixture.bMutableMockScriptRan = true;
        if (!bDoSwaps)
        {
            const FString InitialDigestBefore = Manager.GetAcceptedAuthoritativeDigest();
            const FString InitialDigestAfter = Manager.GetAcceptedAuthoritativeDigest();
            Fixture.MutableSwapCycles = 0;
            Fixture.bTombstoneExcluded = false;
            Fixture.bMockDigestStable = !InitialDigestBefore.IsEmpty() && InitialDigestBefore == InitialDigestAfter;
            return true;
        }
        // Fallback visual representation lives on a render-only shared ISM host.
        AActor* Host = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
        UInstancedStaticMeshComponent* Fallback = NewObject<UInstancedStaticMeshComponent>(Host);
        Host->SetRootComponent(Fallback);
        Fallback->SetStaticMesh(Cube);
        Fallback->SetMaterial(0, Material);
        Fallback->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Fallback->RegisterComponent();
        Fixture.FallbackIsmActor = Host;
        Fixture.FallbackIsm = Fallback;
        Fixture.SpawnedActors.Add(Host);

        // Spec S3 script order: event_1 revision change e01, then event_2 tombstone/remove e12.
        FNativeEvent RevisionEvent;
        RevisionEvent.WorldId = Manager.WorldId;
        RevisionEvent.Epoch = 1;
        RevisionEvent.Sequence = 1;
        RevisionEvent.Type = TEXT("REVISION");
        RevisionEvent.EntityId = TEXT("e01");
        RevisionEvent.Generation = 2;
        RevisionEvent.Revision = 2;
        if (!Manager.ApplyEvent(RevisionEvent, Reason))
        {
            OutError = FString::Printf(TEXT("MOCK_REVISION_EVENT_FAILED:%s"), *Reason);
            return false;
        }
        FNativeSnapshot Revised;
        Revised.WorldId = Manager.WorldId;
        Revised.Epoch = 1;
        Revised.Sequence = 2;
        for (FNativeEntity Entity : Initial.Entities)
        {
            if (Entity.EntityId == TEXT("e01"))
            {
                Entity.Generation = 2;
                Entity.Revision = 2;
            }
            Revised.Entities.Add(Entity);
        }
        if (!Manager.ApplySnapshot(Revised, Reason))
        {
            OutError = FString::Printf(TEXT("MOCK_REVISED_SNAPSHOT_FAILED:%s"), *Reason);
            return false;
        }
        FNativeEvent RemoveEvent;
        RemoveEvent.WorldId = Manager.WorldId;
        RemoveEvent.Epoch = 1;
        RemoveEvent.Sequence = 2;
        RemoveEvent.Type = TEXT("REMOVE");
        RemoveEvent.EntityId = TEXT("e12");
        if (!Manager.ApplyEvent(RemoveEvent, Reason))
        {
            OutError = FString::Printf(TEXT("MOCK_REMOVE_EVENT_FAILED:%s"), *Reason);
            return false;
        }
        FNativeSnapshot Moved;
        Moved.WorldId = Manager.WorldId;
        Moved.Epoch = 1;
        Moved.Sequence = 3;
        Moved.Tombstones.Add(TEXT("e12"));
        for (FNativeEntity Entity : Revised.Entities)
        {
            if (Entity.EntityId == TEXT("e12"))
            {
                continue;
            }
            Moved.Entities.Add(Entity);
        }
        if (!Manager.ApplySnapshot(Moved, Reason))
        {
            OutError = FString::Printf(TEXT("MOCK_MOVED_SNAPSHOT_FAILED:%s"), *Reason);
            return false;
        }
        // Complete initial revision-invalidation transitions before manual swap cycles.
        while (Manager.Queue.Num() > 0)
        {
            FString InitialCompleteResult;
            if (!Manager.CompleteTransition(Manager.Queue[0].TokenId, InitialCompleteResult))
            {
                OutError = FString::Printf(TEXT("MOCK_INITIAL_TRANSITION_FAILED:%s"), *InitialCompleteResult);
                return false;
            }
        }
        if (AActor** E12ActorPtr = Fixture.EntityActors.Find(TEXT("e12")))
        {
            if (*E12ActorPtr)
            {
                (*E12ActorPtr)->SetActorHiddenInGame(true);
            }
        }
        AActor** E01ActorPtr = Fixture.EntityActors.Find(TEXT("e01"));
        AActor* E01Actor = E01ActorPtr ? *E01ActorPtr : nullptr;
        if (!E01Actor)
        {
            OutError = TEXT("MOCK_E01_ACTOR_MISSING");
            return false;
        }
        const FString MovedDigestBeforeSwaps = Manager.GetAcceptedAuthoritativeDigest();
        for (int32 Cycle = 0; Cycle < 10; ++Cycle)
        {
            const ERepresentationMode Sequence[2] = { ERepresentationMode::Fallback, ERepresentationMode::Near };
            for (ERepresentationMode Mode : Sequence)
            {
                if (!Manager.SelectRepresentation(TEXT("e01"), Mode, Reason))
                {
                    OutError = FString::Printf(TEXT("MOCK_SELECT_FAILED:%s"), *Reason);
                    return false;
                }
                while (Manager.Queue.Num() > 0)
                {
                    FString CompleteResult;
                    if (!Manager.CompleteTransition(Manager.Queue[0].TokenId, CompleteResult))
                    {
                        OutError = FString::Printf(TEXT("MOCK_TRANSITION_FAILED:%s"), *CompleteResult);
                        return false;
                    }
                }
                const bool bFallback = Mode == ERepresentationMode::Fallback;
                E01Actor->SetActorHiddenInGame(bFallback);
                if (bFallback)
                {
                    if (Fallback->AddInstance(E01Transform, false) == INDEX_NONE)
                    {
                        OutError = TEXT("MOCK_FALLBACK_ADD_FAILED");
                        return false;
                    }
                }
                else
                {
                    Fallback->ClearInstances();
                }
            }
            ++Fixture.MutableSwapCycles;
        }
        Fixture.bTombstoneExcluded = Manager.FindProxy(TEXT("e12")) == nullptr;
        // Query manager authoritative state after swaps; render-only swaps must not change it.
        const FString AfterSwapsDigest = Manager.GetAcceptedAuthoritativeDigest();
        Fixture.bMockDigestStable = !MovedDigestBeforeSwaps.IsEmpty() && (MovedDigestBeforeSwaps == AfterSwapsDigest);
        return true;
    }

    static bool BuildSceneCase(UWorld* World, const ArsNativeBenchmark::FCaseSpec& Case, FSceneFixture& OutFixture, FString& OutError)
    {
        using namespace ArsNativeBenchmark;
        OutError.Reset();
        if (!World)
        {
            OutError = TEXT("NO_WORLD");
            return false;
        }
        if (Case.bSkippedCap)
        {
            OutError = Case.SkipReason.IsEmpty() ? TEXT("SKIPPED_CAP") : Case.SkipReason;
            return false;
        }
        if (Case.Kind == TEXT("primitive_actor") && Case.Actors > 1200)
        {
            OutError = TEXT("ACTOR_CAP_EXCEEDED_1200");
            return false;
        }
        if ((Case.Kind == TEXT("ism") || Case.Kind == TEXT("hism")) && Case.Instances > 50000)
        {
            OutError = TEXT("INSTANCE_CAP_EXCEEDED_50000");
            return false;
        }

        const TArray<FPlacementInt> Placements = GeneratePlacements(Case.SceneId, Case.PlacementCount);
        if (Placements.Num() != Case.PlacementCount)
        {
            OutError = TEXT("PLACEMENT_GENERATION_FAILED");
            return false;
        }
        OutFixture = FSceneFixture();
        OutFixture.CaseId = Case.CaseId;
        OutFixture.PlacementDigest = PlacementDigest(Placements);

        if (!SpawnFixedLighting(World, OutFixture, OutError))
        {
            return false;
        }
        if (Case.Kind == TEXT("empty"))
        {
            return true;
        }
        if (Placements.Num() == 0)
        {
            OutError = TEXT("ZERO_PLACEMENTS_FOR_NON_EMPTY_CASE");
            return false;
        }

        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!Cube)
        {
            OutError = TEXT("MISSING_CUBE_MESH");
            return false;
        }
        UMaterialInterface* Material = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone")));
        if (!Material)
        {
            OutError = TEXT("MISSING_M_STONE_MATERIAL");
            return false;
        }

        if (Case.Kind == TEXT("primitive_actor") || Case.Kind == TEXT("dynamic_proxy_mock"))
        {
            OutFixture.SpawnedActors.Reserve(Placements.Num());
            for (const FPlacementInt& Placement : Placements)
            {
                AActor* Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
                if (!Actor)
                {
                    OutError = TEXT("SPAWN_ACTOR_FAILED");
                    return false;
                }
                UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Actor);
                Actor->SetRootComponent(Comp);
                Comp->SetStaticMesh(Cube);
                Comp->SetMaterial(0, Material);
                Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Comp->RegisterComponent();
                // Spawn transform is only applied once a native root exists; set explicitly for individual actors.
                Actor->SetActorLocationAndRotation(Placement.LocationCm(), Placement.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
                Comp->SetWorldScale3D(Placement.Scale());
                OutFixture.SpawnedActors.Add(Actor);
                if (Case.Kind == TEXT("dynamic_proxy_mock"))
                {
                    OutFixture.EntityActors.Add(FString::Printf(TEXT("e%02d"), OutFixture.SpawnedActors.Num()), Actor);
                }
            }
            OutFixture.SpawnedActorCount = OutFixture.SpawnedActors.Num();
            if (Case.Kind == TEXT("dynamic_proxy_mock"))
            {
                const bool bDoSwaps = Case.CaseId == TEXT("S3_B_swap");
                if (!RunMutableMockScript(OutFixture, World, Cube, Material, Placements[0].Transform(), bDoSwaps, OutError))
                {
                    return false;
                }
            }
            return true;
        }

        if (Case.Kind == TEXT("ism") || Case.Kind == TEXT("hism"))
        {
            AActor* Host = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
            if (!Host)
            {
                OutError = TEXT("SPAWN_ISM_HOST_FAILED");
                return false;
            }
            OutFixture.SpawnedActors.Add(Host);
            UInstancedStaticMeshComponent* Comp = Case.Kind == TEXT("hism")
                ? static_cast<UInstancedStaticMeshComponent*>(NewObject<UHierarchicalInstancedStaticMeshComponent>(Host))
                : NewObject<UInstancedStaticMeshComponent>(Host);
            Host->SetRootComponent(Comp);
            Comp->SetStaticMesh(Cube);
            Comp->SetMaterial(0, Material);
            Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Comp->RegisterComponent();
            if (UHierarchicalInstancedStaticMeshComponent* Hism = Cast<UHierarchicalInstancedStaticMeshComponent>(Comp))
            {
                // Matched distant visibility intent: no extra custom culling distances in the base case.
                Hism->SetCullDistances(0, 0);
            }
            const int32 ChunkSize = 4096;
            TArray<FTransform> Chunk;
            Chunk.Reserve(FMath::Min(ChunkSize, Placements.Num()));
            for (int32 Index = 0; Index < Placements.Num(); ++Index)
            {
                Chunk.Add(Placements[Index].Transform());
                if (Chunk.Num() == ChunkSize || Index + 1 == Placements.Num())
                {
                    const TArray<int32> AddedIndices = Comp->AddInstances(Chunk, true, false, false);
                    if (AddedIndices.Num() != Chunk.Num())
                    {
                        OutError = TEXT("ISM_ADD_INSTANCES_FAILED");
                        return false;
                    }
                    Chunk.Reset();
                }
            }
            OutFixture.IsmActor = Host;
            OutFixture.IsmComponent = Comp;
            OutFixture.IsmInstanceCount = Comp->GetInstanceCount();
            OutFixture.SpawnedActorCount = 1;
            if (OutFixture.IsmInstanceCount != Case.PlacementCount)
            {
                OutError = TEXT("ISM_INSTANCE_COUNT_MISMATCH");
                return false;
            }
            return true;
        }

        OutError = TEXT("UNKNOWN_CASE_KIND");
        return false;
    }

    static void ClearSceneFixture(FSceneFixture& Fixture)
    {
        for (AActor* Actor : Fixture.SpawnedActors)
        {
            if (Actor)
            {
                Actor->Destroy();
            }
        }
        for (AActor* Cam : Fixture.SpawnedCameras)
        {
            if (Cam)
            {
                Cam->Destroy();
            }
        }
        for (AActor* Light : Fixture.SpawnedLights)
        {
            if (Light)
            {
                Light->Destroy();
            }
        }
        Fixture = FSceneFixture();
    }

    static FRotator LookAtRotation(const ArsNativeBenchmark::FCameraSpec& Camera)
    {
        using namespace ArsNativeBenchmark;
        const FVector Location(Camera.LocationX, Camera.LocationY, Camera.LocationZ);
        const FVector Target(Camera.LookAtX, Camera.LookAtY, Camera.LookAtZ);
        return (Target - Location).Rotation();
    }

    static ACameraActor* SpawnCameraForSpec(UWorld* World, const ArsNativeBenchmark::FCameraSpec& Camera)
    {
        using namespace ArsNativeBenchmark;
        if (!World)
        {
            return nullptr;
        }
        const FVector Location(Camera.LocationX, Camera.LocationY, Camera.LocationZ);
        ACameraActor* Cam = World->SpawnActor<ACameraActor>(Location, LookAtRotation(Camera));
        if (Cam && Cam->GetCameraComponent())
        {
            Cam->GetCameraComponent()->SetFieldOfView(Camera.FovDeg);
            Cam->GetCameraComponent()->SetConstraintAspectRatio(true);
            Cam->GetCameraComponent()->SetAspectRatio(Camera.AspectRatio);
        }
        return Cam;
    }

    struct FDetailSample
    {
        bool bFrameAvailable = false;
        double FrameMs = 0.0;
        bool bGameAvailable = false;
        double GameMs = 0.0;
        bool bRenderAvailable = false;
        double RenderMs = 0.0;
        bool bGpuAvailable = false;
        double GpuMs = 0.0;
        bool bRhiAvailable = false;
        double RhiMs = 0.0;
        bool bDrawCallsAvailable = false;
        int32 DrawCalls = 0;
        int32 Primitives = 0;
        bool bRamAvailable = false;
        double ProcessRamMB = 0.0;
        double ProcessPeakRamMB = 0.0;
        double SystemAvailableRamMB = 0.0;
        bool bVramAvailable = false;
        double VramUsedLocalMB = 0.0;
        double VramBudgetLocalMB = 0.0;
        double VramUsedSystemMB = 0.0;
        double VramDedicatedTotalMB = 0.0;
    };

    static FDetailSample SampleCurrentMetrics(double FrameMsValue)
    {
        FDetailSample Sample;
        if (FrameMsValue > 0.0)
        {
            Sample.bFrameAvailable = true;
            Sample.FrameMs = FrameMsValue;
        }
        // Engine thread/GPU cycle counters are updated every frame independently of the
        // 'stat unit' HUD display (RenderTimer.h globals + RHIGetGPUFrameCycles). They are
        // latest-completed-frame values, not guaranteed 1:1 with ticker wall delta.
        if (GGameThreadTime > 0)
        {
            Sample.bGameAvailable = true;
            Sample.GameMs = static_cast<double>(FPlatformTime::ToMilliseconds(GGameThreadTime));
        }
        if (GRenderThreadTime > 0)
        {
            Sample.bRenderAvailable = true;
            Sample.RenderMs = static_cast<double>(FPlatformTime::ToMilliseconds(GRenderThreadTime));
        }
        if (GRHIThreadTime > 0)
        {
            Sample.bRhiAvailable = true;
            Sample.RhiMs = static_cast<double>(FPlatformTime::ToMilliseconds(GRHIThreadTime));
        }
        if (GDynamicRHI && RHIGetInterfaceType() != ERHIInterfaceType::Null)
        {
            const uint32 GpuCycles = RHIGetGPUFrameCycles(0);
            if (GpuCycles > 0)
            {
                Sample.bGpuAvailable = true;
                Sample.GpuMs = static_cast<double>(FPlatformTime::ToMilliseconds(GpuCycles));
            }
        }
        if (GDynamicRHI && RHIGetInterfaceType() != ERHIInterfaceType::Null)
        {
            Sample.bDrawCallsAvailable = true;
            Sample.DrawCalls = GNumDrawCallsRHI[0];
            Sample.Primitives = GNumPrimitivesDrawnRHI[0];
        }
        const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
        Sample.bRamAvailable = true;
        Sample.ProcessRamMB = static_cast<double>(MemStats.UsedPhysical) / (1024.0 * 1024.0);
        Sample.ProcessPeakRamMB = static_cast<double>(MemStats.PeakUsedPhysical) / (1024.0 * 1024.0);
        Sample.SystemAvailableRamMB = static_cast<double>(MemStats.AvailablePhysical) / (1024.0 * 1024.0);
        if (GDynamicRHI)
        {
            FRHIMemoryStats RhiMem;
            RHIGetMemoryStats(RhiMem);
            Sample.VramDedicatedTotalMB = static_cast<double>(GRHIGlobals.GpuInfo.DedicatedVideoMemory) / (1024.0 * 1024.0);
            if (RhiMem.IsValid())
            {
                Sample.bVramAvailable = true;
                Sample.VramUsedLocalMB = static_cast<double>(RhiMem.UsedLocal) / (1024.0 * 1024.0);
                Sample.VramBudgetLocalMB = static_cast<double>(RhiMem.BudgetLocal) / (1024.0 * 1024.0);
                Sample.VramUsedSystemMB = static_cast<double>(RhiMem.UsedSystem) / (1024.0 * 1024.0);
            }
        }
        return Sample;
    }

    static FString FormatF4(bool bAvailable, double Value)
    {
        return bAvailable ? FString::Printf(TEXT("%.4f"), Value) : FString(TEXT("NOT_AVAILABLE"));
    }

    static FString FormatF3(bool bAvailable, double Value)
    {
        return bAvailable ? FString::Printf(TEXT("%.3f"), Value) : FString(TEXT("NOT_AVAILABLE"));
    }

    static FString FormatDetailCsvHeader()
    {
        return TEXT("run_id,frame_index,timestamp_monotonic_ms,frame_ms,game_ms,render_ms,gpu_ms,rhi_ms,draw_calls,primitives,process_ram_mb,process_peak_ram_mb,system_available_ram_mb,vram_used_local_mb,vram_budget_local_mb,vram_used_system_mb,vram_dedicated_total_mb");
    }

    static FString FormatDetailCsvRow(const FString& RunId, int32 FrameIndex, double TimestampMs, const FDetailSample& S)
    {
        FString Row = FString::Printf(TEXT("%s,%d,%.4f,"), *RunId, FrameIndex, TimestampMs);
        Row += FormatF4(S.bFrameAvailable, S.FrameMs); Row += TEXT(",");
        Row += FormatF4(S.bGameAvailable, S.GameMs); Row += TEXT(",");
        Row += FormatF4(S.bRenderAvailable, S.RenderMs); Row += TEXT(",");
        Row += FormatF4(S.bGpuAvailable, S.GpuMs); Row += TEXT(",");
        Row += FormatF4(S.bRhiAvailable, S.RhiMs); Row += TEXT(",");
        Row += S.bDrawCallsAvailable ? FString::Printf(TEXT("%d"), S.DrawCalls) : FString(TEXT("NOT_AVAILABLE")); Row += TEXT(",");
        Row += S.bDrawCallsAvailable ? FString::Printf(TEXT("%d"), S.Primitives) : FString(TEXT("NOT_AVAILABLE")); Row += TEXT(",");
        Row += FormatF3(S.bRamAvailable, S.ProcessRamMB); Row += TEXT(",");
        Row += FormatF3(S.bRamAvailable, S.ProcessPeakRamMB); Row += TEXT(",");
        Row += FormatF3(S.bRamAvailable, S.SystemAvailableRamMB); Row += TEXT(",");
        Row += FormatF3(S.bVramAvailable, S.VramUsedLocalMB); Row += TEXT(",");
        Row += FormatF3(S.bVramAvailable, S.VramBudgetLocalMB); Row += TEXT(",");
        Row += FormatF3(S.bVramAvailable, S.VramUsedSystemMB); Row += TEXT(",");
        Row += FormatF3(S.VramDedicatedTotalMB > 0.0, S.VramDedicatedTotalMB);
        return Row;
    }

    static UWorld* FindBenchmarkWorld()
    {
        if (!GEngine)
        {
            return nullptr;
        }
        for (const FWorldContext& Context : GEngine->GetWorldContexts())
        {
            if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && Context.World())
            {
                return Context.World();
            }
        }
        return GEngine->GetCurrentPlayWorld();
    }

    struct FBenchConsoleState
    {
        FSceneFixture Fixture;
        TWeakObjectPtr<UWorld> World;
        ACameraActor* CameraActor = nullptr;
        FString CaseId;
        FString CameraId;
        FString PlacementDigest;
    };

    static FBenchConsoleState GActiveBenchmark;

    static int32 ReadCVarInt(const TCHAR* Name, int32 DefaultValue)
    {
        if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
        {
            return Var->GetInt();
        }
        return DefaultValue;
    }

    struct FBenchCaptureState
    {
        FString RunId;
        FString OutDir;
        FString PrimaryCsv;
        FString DetailCsv;
        FString MetaJson;
        FString CaseId;
        FString SceneId;
        FString CameraId;
        FString PlacementDigest;
        int32 CountActors = 0;
        int32 CountInstances = 0;
        int32 CountEntities = 0;
        double WarmupS = 30.0;
        double CaptureS = 60.0;
        double FirstWallSeconds = 0.0;
        double LastWallSeconds = 0.0;
        double CaptureElapsedS = 0.0;
        int64 FrameIndex = 0;
        TArray<FString> PrimaryLines;
        TArray<FString> DetailLines;
        FTSTicker::FDelegateHandle TickerHandle;
    };

    static TSharedPtr<FBenchCaptureState> GActiveBenchCapture;

    static void WriteBenchMetadataJson(const FBenchCaptureState& State)
    {
        const FString RhiName = GDynamicRHI ? FString(GDynamicRHI->GetName()) : FString(TEXT("none"));
        const FString Adapter = GRHIGlobals.GpuInfo.AdapterName.IsEmpty() ? FPlatformMisc::GetPrimaryGPUBrand() : GRHIGlobals.GpuInfo.AdapterName;
        const bool bD3D12 = GDynamicRHI && RHIGetInterfaceType() == ERHIInterfaceType::D3D12;
        const bool bRealTargetAdapter = bD3D12 && Adapter.TrimStartAndEnd().Equals(TEXT("NVIDIA GeForce RTX 3060 Laptop GPU"), ESearchCase::IgnoreCase);
        FVector2D ViewportSize(0.0, 0.0);
        if (GEngine && GEngine->GameViewport)
        {
            GEngine->GameViewport->GetViewportSize(ViewportSize);
        }
        const FIntPoint ActualResolution(FMath::RoundToInt(ViewportSize.X), FMath::RoundToInt(ViewportSize.Y));
        const int32 Vsync = ReadCVarInt(TEXT("r.VSync"), 0);
        const int32 FrameCap = ReadCVarInt(TEXT("t.MaxFPS"), 0);
        const int32 DynRes = ReadCVarInt(TEXT("r.DynamicRes.OperationMode"), 0);
        const int32 RawScreenPercentage = ReadCVarInt(TEXT("r.ScreenPercentage"), 0);
        const int32 ScreenPercentage = RawScreenPercentage > 0 ? RawScreenPercentage : ReadCVarInt(TEXT("r.ScreenPercentage.Default"), 100);
        const int32 AAMethod = ReadCVarInt(TEXT("r.AntiAliasingMethod"), 0);
        const FString Upscaler = AAMethod == 0 ? FString(TEXT("none")) : FString(TEXT("other"));
        const FString Json = FString::Printf(
            TEXT("{\n")
            TEXT("  \"run_id\": \"%s\",\n  \"case_id\": \"%s\",\n  \"scene_id\": \"%s\",\n  \"camera\": \"%s\",\n")
            TEXT("  \"seed\": 1337,\n  \"resolution\": [%d, %d],\n  \"rhi\": \"%s\",\n  \"adapter\": \"%s\",\n  \"adapter_verified_real_d3d12\": %s,\n")
            TEXT("  \"material\": \"M_Stone\",\n  \"screen_percentage\": %d,\n  \"placement_digest\": \"%s\",\n")
            TEXT("  \"counts\": {\"actors\": %d, \"instances\": %d, \"entities\": %d},\n")
            TEXT("  \"warmup_s\": %.3f,\n  \"capture_s\": %.3f,\n")
            TEXT("  \"profile\": {\"vsync\": %s, \"frame_cap\": %d, \"dynamic_resolution\": %s, \"screen_percentage\": %d, \"temporal_upscaler\": \"%s\", \"aa_method\": %d}\n}\n"),
            *State.RunId, *State.CaseId, *State.SceneId, *State.CameraId, ActualResolution.X, ActualResolution.Y,
            *RhiName, *Adapter, bRealTargetAdapter ? TEXT("true") : TEXT("false"), ScreenPercentage, *State.PlacementDigest,
            State.CountActors, State.CountInstances, State.CountEntities, State.WarmupS, State.CaptureS,
            Vsync != 0 ? TEXT("true") : TEXT("false"), FrameCap, DynRes != 0 ? TEXT("true") : TEXT("false"),
            ScreenPercentage, *Upscaler, AAMethod);
        FFileHelper::SaveStringToFile(Json, *State.MetaJson);
    }

    static void ClearActiveBenchmarkScene()
    {
        if (GActiveBenchCapture.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(GActiveBenchCapture->TickerHandle);
            GActiveBenchCapture.Reset();
        }
        if (UWorld* World = GActiveBenchmark.World.Get())
        {
            if (GActiveBenchmark.CameraActor)
            {
                GActiveBenchmark.CameraActor->Destroy();
            }
            ClearSceneFixture(GActiveBenchmark.Fixture);
        }
        GActiveBenchmark = FBenchConsoleState();
    }

    static void ArsNativeBuildBenchCommand(const TArray<FString>& Args)
    {
        using namespace ArsNativeBenchmark;
        if (Args.Num() < 1)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_USAGE: Ars.Native.BuildBenchScene <CaseId> [CameraId]"));
            return;
        }
        const FCaseSpec* Case = FindCase(Args[0]);
        if (!Case)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_UNKNOWN_CASE %s"), *Args[0]);
            return;
        }
        UWorld* World = FindBenchmarkWorld();
        if (!World)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_NO_PIE_OR_GAME_WORLD"));
            return;
        }
        ClearActiveBenchmarkScene();
        FString Error;
        if (!BuildSceneCase(World, *Case, GActiveBenchmark.Fixture, Error))
        {
            ClearSceneFixture(GActiveBenchmark.Fixture);
            GActiveBenchmark = FBenchConsoleState();
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_BUILD_FAILED case=%s reason=%s"), *Case->CaseId, *Error);
            return;
        }
        GActiveBenchmark.CaseId = Case->CaseId;
        GActiveBenchmark.PlacementDigest = GActiveBenchmark.Fixture.PlacementDigest;
        GActiveBenchmark.World = World;
        const FString CameraId = Args.Num() > 1 ? Args[1] : (Case->Cameras.Num() > 0 ? Case->Cameras[0] : FString(TEXT("cam_near")));
        FCameraSpec CameraSpec;
        if (FindCamera(CameraId, CameraSpec))
        {
            GActiveBenchmark.CameraId = CameraId;
            GActiveBenchmark.CameraActor = SpawnCameraForSpec(World, CameraSpec);
            if (GActiveBenchmark.CameraActor)
            {
                GActiveBenchmark.Fixture.SpawnedCameras.Add(GActiveBenchmark.CameraActor);
                if (APlayerController* PC = World->GetFirstPlayerController())
                {
                    PC->SetViewTargetWithBlend(GActiveBenchmark.CameraActor, 0.0f);
                }
            }
        }
        UE_LOG(LogTemp, Warning, TEXT("ARS_BENCH_SCENE_BUILT case=%s actors=%d ism_instances=%d placement_digest=%s camera=%s"),
            *Case->CaseId, GActiveBenchmark.Fixture.SpawnedActorCount, GActiveBenchmark.Fixture.IsmInstanceCount,
            *GActiveBenchmark.PlacementDigest, *GActiveBenchmark.CameraId);
    }

    static void ArsNativeBenchCommand(const TArray<FString>& Args)
    {
        using namespace ArsNativeBenchmark;
        if (Args.Num() < 6)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_USAGE: Ars.Native.Bench <CaseId> <CameraId> <RunId> <WarmupS> <CaptureS> <OutDir>"));
            return;
        }
        const FString CaseId = Args[0];
        const FString CameraId = Args[1];
        const FString RunId = Args[2];
        const double WarmupS = FCString::Atod(*Args[3]);
        const double CaptureS = FCString::Atod(*Args[4]);
        const FString OutDir = Args[5];
        if (WarmupS < 0.0 || CaptureS <= 0.0)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_INVALID_DURATION warmup=%.3f capture=%.3f"), WarmupS, CaptureS);
            return;
        }
        const FCaseSpec* Case = FindCase(CaseId);
        if (!Case)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_UNKNOWN_CASE %s"), *CaseId);
            return;
        }
        FCameraSpec CameraSpec;
        if (!FindCamera(CameraId, CameraSpec))
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_UNKNOWN_CAMERA %s"), *CameraId);
            return;
        }
        UWorld* World = FindBenchmarkWorld();
        if (!World)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_NO_PIE_OR_GAME_WORLD"));
            return;
        }
        if (GActiveBenchCapture.IsValid())
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_CAPTURE_ALREADY_ACTIVE"));
            return;
        }
        ClearActiveBenchmarkScene();
        FString Error;
        if (!BuildSceneCase(World, *Case, GActiveBenchmark.Fixture, Error))
        {
            ClearSceneFixture(GActiveBenchmark.Fixture);
            GActiveBenchmark = FBenchConsoleState();
            UE_LOG(LogTemp, Error, TEXT("ARS_BENCH_BUILD_FAILED case=%s reason=%s"), *CaseId, *Error);
            return;
        }
        GActiveBenchmark.CaseId = CaseId;
        GActiveBenchmark.CameraId = CameraId;
        GActiveBenchmark.PlacementDigest = GActiveBenchmark.Fixture.PlacementDigest;
        GActiveBenchmark.World = World;
        GActiveBenchmark.CameraActor = SpawnCameraForSpec(World, CameraSpec);
        if (GActiveBenchmark.CameraActor)
        {
            GActiveBenchmark.Fixture.SpawnedCameras.Add(GActiveBenchmark.CameraActor);
            if (APlayerController* PC = World->GetFirstPlayerController())
            {
                PC->SetViewTargetWithBlend(GActiveBenchmark.CameraActor, 0.0f);
            }
        }
        IFileManager::Get().MakeDirectory(*OutDir, true);
        TSharedPtr<FBenchCaptureState> State = MakeShared<FBenchCaptureState>();
        State->RunId = RunId;
        State->OutDir = OutDir;
        State->PrimaryCsv = OutDir / (RunId + TEXT(".frame_ms.csv"));
        State->DetailCsv = OutDir / (RunId + TEXT(".detail.csv"));
        State->MetaJson = OutDir / (RunId + TEXT(".meta.json"));
        State->CaseId = CaseId;
        State->SceneId = Case->SceneId;
        State->CameraId = CameraId;
        State->PlacementDigest = GActiveBenchmark.PlacementDigest;
        State->CountActors = Case->Actors;
        State->CountInstances = Case->Instances;
        State->CountEntities = Case->Entities;
        State->WarmupS = WarmupS;
        State->CaptureS = CaptureS;
        State->PrimaryLines.Add(TEXT("run_id,frame_index,timestamp_monotonic_ms,frame_ms"));
        State->DetailLines.Add(FormatDetailCsvHeader());
        GActiveBenchCapture = State;
        FScreenshotRequest::RequestScreenshot(OutDir / (RunId + TEXT(".begin.png")), false, false);
        State->TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float) -> bool
        {
            const double NowS = FPlatformTime::Seconds();
            const double NowMs = NowS * 1000.0;
            double FrameMsValue = 0.0;
            if (State->LastWallSeconds > 0.0)
            {
                FrameMsValue = (NowS - State->LastWallSeconds) * 1000.0;
            }
            State->LastWallSeconds = NowS;
            if (State->FirstWallSeconds <= 0.0)
            {
                State->FirstWallSeconds = NowS;
                FrameMsValue = 0.0; // first sample establishes baseline only
            }
            const double ElapsedWallS = NowS - State->FirstWallSeconds;
            const FDetailSample Sample = SampleCurrentMetrics(FrameMsValue);
            State->FrameIndex++;
            if (ElapsedWallS >= State->WarmupS && State->CaptureElapsedS < State->CaptureS && Sample.bFrameAvailable && FrameMsValue > 0.0)
            {
                State->PrimaryLines.Add(FString::Printf(TEXT("%s,%d,%.4f,%.4f"), *State->RunId, static_cast<int32>(State->FrameIndex), NowMs, Sample.FrameMs));
                State->DetailLines.Add(FormatDetailCsvRow(State->RunId, static_cast<int32>(State->FrameIndex), NowMs, Sample));
                State->CaptureElapsedS += FrameMsValue / 1000.0;
            }
            if (State->CaptureElapsedS >= State->CaptureS)
            {
                FScreenshotRequest::RequestScreenshot(State->OutDir / (State->RunId + TEXT(".end.png")), false, false);
                FString PrimaryText;
                for (const FString& Line : State->PrimaryLines) { PrimaryText += Line; PrimaryText += TEXT("\n"); }
                FString DetailText;
                for (const FString& Line : State->DetailLines) { DetailText += Line; DetailText += TEXT("\n"); }
                FFileHelper::SaveStringToFile(PrimaryText, *State->PrimaryCsv);
                FFileHelper::SaveStringToFile(DetailText, *State->DetailCsv);
                WriteBenchMetadataJson(*State);
                UE_LOG(LogTemp, Warning, TEXT("ARS_BENCH_CAPTURE_DONE run=%s frames=%d primary=%s detail=%s meta=%s"),
                    *State->RunId, State->PrimaryLines.Num() - 1, *State->PrimaryCsv, *State->DetailCsv, *State->MetaJson);
                FTSTicker::GetCoreTicker().RemoveTicker(State->TickerHandle);
                GActiveBenchCapture.Reset();
                return false;
            }
            return true;
        }));
        UE_LOG(LogTemp, Warning, TEXT("ARS_BENCH_CAPTURE_STARTED run=%s case=%s camera=%s digest=%s warmup=%.1f capture=%.1f"),
            *RunId, *CaseId, *CameraId, *GActiveBenchmark.PlacementDigest, WarmupS, CaptureS);
    }

    static void ArsNativeClearBenchCommand(const TArray<FString>& Args)
    {
        ClearActiveBenchmarkScene();
        UE_LOG(LogTemp, Warning, TEXT("ARS_BENCH_SCENE_CLEARED"));
    }

    static FAutoConsoleCommand ArsNativeBuildBenchCmd(
        TEXT("Ars.Native.BuildBenchScene"),
        TEXT("Test-only: build deterministic matched benchmark case in current PIE/Game world. Args: CaseId [CameraId]"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&ArsNativeBuildBenchCommand));

    static FAutoConsoleCommand ArsNativeBenchCmd(
        TEXT("Ars.Native.Bench"),
        TEXT("Test-only: build case/camera, capture primary frame CSV + detail instrumentation CSV after warmup. Args: CaseId CameraId RunId WarmupS CaptureS OutDir"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&ArsNativeBenchCommand));

    static FAutoConsoleCommand ArsNativeClearBenchCmd(
        TEXT("Ars.Native.ClearBenchScene"),
        TEXT("Test-only: clear active benchmark scene/actors."),
        FConsoleCommandWithArgsDelegate::CreateStatic(&ArsNativeClearBenchCommand));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeBenchmarkSceneGeneratorTest,
    "Game.ARS.Native.SceneGeneratorDeterministic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeBenchmarkSceneGeneratorTest::RunTest(const FString& Parameters)
{
    using namespace ArsNativeBenchmark;

    // Hardcoded oracles generated independently by tools/ars/ars_closure_scenes.py.
    const TArray<FPlacementInt> S0 = GeneratePlacements(TEXT("S0_CALIBRATION_EMPTY"), 10);
    TestEqual(TEXT("S0 placement count"), S0.Num(), 10);
    if (S0.Num() == 10)
    {
        TestEqual(TEXT("S0 first x"), S0[0].X, -1266);
        TestEqual(TEXT("S0 first y"), S0[0].Y, 527);
        TestEqual(TEXT("S0 first z"), S0[0].Z, 68);
        TestEqual(TEXT("S0 first yaw"), S0[0].Yaw, 0);
    }
    // Amendment 2: spec v2 reference 64-point prefix + deterministic tiling beyond 64.
    const TArray<FIntVector>& ReferencePoints = GetReferencePlacementPoints();
    TestEqual(TEXT("reference prefix size"), ReferencePoints.Num(), 64);
    const TArray<FPlacementInt> S1TwoHundred = GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 200);
    if (S1TwoHundred.Num() == 200)
    {
        TestEqual(TEXT("reference prefix point0 x"), S1TwoHundred[0].X, ReferencePoints[0].X);
        TestEqual(TEXT("reference prefix point63 y"), S1TwoHundred[63].Y, ReferencePoints[63].Y);
        TestEqual(TEXT("tiled point64 x"), S1TwoHundred[64].X, ReferencePoints[0].X + PlacementTilingStepCm);
        TestEqual(TEXT("tiled point64 y"), S1TwoHundred[64].Y, ReferencePoints[0].Y);
        TestEqual(TEXT("tiled point64 z"), S1TwoHundred[64].Z, ReferencePoints[0].Z);
    }
    TestEqual(TEXT("S0 digest"), PlacementDigest(S0), FString(TEXT("3ccfc42b4e7062ed")));
    TestEqual(TEXT("empty digest"), PlacementDigest(GeneratePlacements(TEXT("S0_CALIBRATION_EMPTY"), 0)), FString(TEXT("cbf29ce484222325")));
    TestEqual(TEXT("S1 1k digest"), PlacementDigest(GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 1000)), FString(TEXT("c1e1bdf5cb7f212e")));
    TestEqual(TEXT("S1 10k digest"), PlacementDigest(GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 10000)), FString(TEXT("ec097242a02c00af")));
    TestEqual(TEXT("S1 50k digest"), PlacementDigest(GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 50000)), FString(TEXT("38ca5fffb057779a")));
    TestEqual(TEXT("S2 200 digest"), PlacementDigest(GeneratePlacements(TEXT("S2_INDUSTRIAL_METAL"), 200)), FString(TEXT("d360154bed155197")));
    TestEqual(TEXT("S3 digest"), PlacementDigest(GeneratePlacements(TEXT("S3_MUTABLE_MOCK"), 12)), FString(TEXT("d8e0586aa87eb61b")));

    const TArray<FPlacementInt> S1Prefix = GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 1000);
    const TArray<FPlacementInt> S1TenK = GeneratePlacements(TEXT("S1_NATURAL_ASSETS"), 10000);
    bool bPrefixMatches = S1TenK.Num() >= S1Prefix.Num();
    for (int32 Index = 0; Index < FMath::Min(S1Prefix.Num(), S1TenK.Num()); ++Index)
    {
        if (S1Prefix[Index].X != S1TenK[Index].X || S1Prefix[Index].Y != S1TenK[Index].Y || S1Prefix[Index].Yaw != S1TenK[Index].Yaw)
        {
            bPrefixMatches = false;
            break;
        }
    }
    TestTrue(TEXT("S1 placement stream prefix stable across density ladder"), bPrefixMatches);
    TArray<FPlacementInt> Mutated = S0;
    if (Mutated.Num() > 0)
    {
        Mutated[0].X += 1;
    }
    TestNotEqual(TEXT("placement identity negative control detects mutation"), PlacementDigest(Mutated), FString(TEXT("3ccfc42b4e7062ed")));

    const FCaseSpec* Actors1k = FindCase(TEXT("S1_A_actors_1k"));
    const FCaseSpec* Ism1k = FindCase(TEXT("S1_B_ism_1k"));
    const FCaseSpec* Hism1k = FindCase(TEXT("S1_C_hism_1k"));
    TestNotNull(TEXT("actors case found"), Actors1k);
    TestNotNull(TEXT("ism case found"), Ism1k);
    TestNotNull(TEXT("hism case found"), Hism1k);
    if (Actors1k && Ism1k && Hism1k)
    {
        TestEqual(TEXT("matched 1k placements digest"), PlacementDigest(GeneratePlacements(Actors1k->SceneId, Actors1k->PlacementCount)), PlacementDigest(GeneratePlacements(Ism1k->SceneId, Ism1k->PlacementCount)));
        TestEqual(TEXT("matched 1k hism digest"), PlacementDigest(GeneratePlacements(Hism1k->SceneId, Hism1k->PlacementCount)), PlacementDigest(GeneratePlacements(Ism1k->SceneId, Ism1k->PlacementCount)));
    }
    const FCaseSpec* Skipped = FindCase(TEXT("S1_A_actors_10k"));
    TestNotNull(TEXT("skipped cap case present"), Skipped);
    if (Skipped)
    {
        TestTrue(TEXT("10k actors marked SKIPPED_CAP"), Skipped->bSkippedCap);
    }
    const FCaseSpec* FiftyK = FindCase(TEXT("S1_E_ism_50k"));
    TestNotNull(TEXT("50k case present"), FiftyK);
    if (FiftyK)
    {
        TestEqual(TEXT("50k is instancing only"), FiftyK->Kind, FString(TEXT("ism")));
        TestEqual(TEXT("50k actors count is host only"), FiftyK->Actors, 1);
        TestEqual(TEXT("50k instances"), FiftyK->Instances, 50000);
    }

    FCameraSpec Near;
    TestTrue(TEXT("cam_near found"), FindCamera(TEXT("cam_near"), Near));
    TestEqual(TEXT("cam_near x"), Near.LocationX, -900.0);
    TestEqual(TEXT("cam_near look z"), Near.LookAtZ, 80.0);
    TestEqual(TEXT("cam_near fov"), Near.FovDeg, 60.0f);
    FCameraSpec Sampled;
    TestTrue(TEXT("trajectory t0"), SampleTrajectory(TEXT("traverse_near_mid_far"), 0.0, Sampled));
    TestEqual(TEXT("trajectory t0 camera"), Sampled.CameraId, FString(TEXT("cam_near")));
    TestTrue(TEXT("trajectory t10"), SampleTrajectory(TEXT("traverse_near_mid_far"), 10.0, Sampled));
    TestEqual(TEXT("trajectory t10 camera"), Sampled.CameraId, FString(TEXT("cam_mid")));
    TestTrue(TEXT("trajectory t5"), SampleTrajectory(TEXT("traverse_near_mid_far"), 5.0, Sampled));
    TestEqual(TEXT("trajectory t5 x"), Sampled.LocationX, -2200.0);
    TestEqual(TEXT("trajectory t5 z"), Sampled.LocationZ, 335.0);
    TestTrue(TEXT("cold teleport t0 far"), SampleTrajectory(TEXT("cold_far_near_teleport"), 0.0, Sampled));
    TestEqual(TEXT("cold teleport t0 camera"), Sampled.CameraId, FString(TEXT("cam_far")));
    TestTrue(TEXT("cold teleport t1 near"), SampleTrajectory(TEXT("cold_far_near_teleport"), 1.0, Sampled));
    TestEqual(TEXT("cold teleport t1 camera"), Sampled.CameraId, FString(TEXT("cam_near")));
    TestNull(TEXT("unknown case rejected"), FindCase(TEXT("NoSuchCase")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeBenchmarkSceneBuildOracleTest,
    "Game.ARS.Native.SceneBuildMatchedOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeBenchmarkSceneBuildOracleTest::RunTest(const FString& Parameters)
{
    using namespace ArsNativeBenchmark;
    using namespace ArsNativeBenchmarkHarness;

    const UWorld::InitializationValues Init = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("test world"), World))
    {
        return false;
    }
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();

    const FCaseSpec* Actors = FindCase(TEXT("S2_A_actors200"));
    const FCaseSpec* Ism = FindCase(TEXT("S2_B_ism200"));
    const FCaseSpec* Hism = FindCase(TEXT("S2_C_hism200"));
    const FCaseSpec* Skipped = FindCase(TEXT("S1_A_actors_10k"));
    TestNotNull(TEXT("S2 actors case"), Actors);
    TestNotNull(TEXT("S2 ism case"), Ism);
    TestNotNull(TEXT("S2 hism case"), Hism);
    TestNotNull(TEXT("skipped case"), Skipped);
    if (Actors && Ism && Hism)
    {
        FSceneFixture ActorsFixture;
        FString Error;
        TestTrue(TEXT("build actors scene"), BuildSceneCase(World, *Actors, ActorsFixture, Error));
        TestEqual(TEXT("actors spawned"), ActorsFixture.SpawnedActorCount, 200);
        TestEqual(TEXT("actors placement digest"), ActorsFixture.PlacementDigest, FString(TEXT("d360154bed155197")));
        TestTrue(TEXT("actors visuals no collision"), ActorsFixture.SpawnedActors.Num() > 0 && ActorsFixture.SpawnedActors[0]->FindComponentByClass<UStaticMeshComponent>() != nullptr);
        if (ActorsFixture.SpawnedActors.Num() > 0)
        {
            UStaticMeshComponent* FirstComp = ActorsFixture.SpawnedActors[0]->FindComponentByClass<UStaticMeshComponent>();
            TestTrue(TEXT("actor render proxy collision disabled"), FirstComp && FirstComp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
            const FTransform FirstTransform = ActorsFixture.SpawnedActors[0]->GetActorTransform();
            const TArray<FPlacementInt> Placements = GeneratePlacements(Actors->SceneId, Actors->PlacementCount);
            TestTrue(TEXT("first transform location matches placement"), FirstTransform.GetLocation().Equals(Placements[0].LocationCm(), 0.01));
        }

        FSceneFixture IsmFixture;
        TestTrue(TEXT("build ism scene"), BuildSceneCase(World, *Ism, IsmFixture, Error));
        TestEqual(TEXT("ism host count"), IsmFixture.SpawnedActorCount, 1);
        TestEqual(TEXT("ism instance count"), IsmFixture.IsmInstanceCount, 200);
        TestEqual(TEXT("ism placement digest matched"), IsmFixture.PlacementDigest, ActorsFixture.PlacementDigest);
        bool bTransformsMatch = IsmFixture.IsmComponent != nullptr;
        if (IsmFixture.IsmComponent)
        {
            TestTrue(TEXT("ism collision disabled"), IsmFixture.IsmComponent->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
            for (int32 Index = 0; Index < FMath::Min(200, IsmFixture.IsmComponent->GetInstanceCount()); ++Index)
            {
                FTransform InstanceTransform;
                IsmFixture.IsmComponent->GetInstanceTransform(Index, InstanceTransform, true);
                const FTransform ActorTransform = ActorsFixture.SpawnedActors.IsValidIndex(Index) ? ActorsFixture.SpawnedActors[Index]->GetActorTransform() : FTransform();
                if (!InstanceTransform.GetLocation().Equals(ActorTransform.GetLocation(), 0.1))
                {
                    bTransformsMatch = false;
                    break;
                }
            }
        }
        TestTrue(TEXT("matched actors vs ISM transforms equal"), bTransformsMatch);

        FSceneFixture HismFixture;
        TestTrue(TEXT("build hism scene"), BuildSceneCase(World, *Hism, HismFixture, Error));
        TestEqual(TEXT("hism instance count"), HismFixture.IsmInstanceCount, 200);
        TestEqual(TEXT("hism placement digest matched"), HismFixture.PlacementDigest, ActorsFixture.PlacementDigest);

        FCameraSpec CameraSpec;
        TestTrue(TEXT("cam_near lookup"), FindCamera(TEXT("cam_near"), CameraSpec));
        ACameraActor* SpawnedCamera = SpawnCameraForSpec(World, CameraSpec);
        TestNotNull(TEXT("camera spawned"), SpawnedCamera);
        if (SpawnedCamera)
        {
            TestTrue(TEXT("camera location matches"), SpawnedCamera->GetActorLocation().Equals(FVector(CameraSpec.LocationX, CameraSpec.LocationY, CameraSpec.LocationZ), 0.01));
            TestTrue(TEXT("camera fov set"), SpawnedCamera->GetCameraComponent() && FMath::IsNearlyEqual(SpawnedCamera->GetCameraComponent()->FieldOfView, CameraSpec.FovDeg, 0.01f));
            SpawnedCamera->Destroy();
        }

        ClearSceneFixture(ActorsFixture);
        ClearSceneFixture(IsmFixture);
        ClearSceneFixture(HismFixture);
    }
    if (Skipped)
    {
        FSceneFixture SkippedFixture;
        FString SkippedError;
        TestFalse(TEXT("skipped cap case refuses to build"), BuildSceneCase(World, *Skipped, SkippedFixture, SkippedError));
        TestTrue(TEXT("skipped cap reason"), SkippedError.Contains(TEXT("SKIPPED_CAP")));
        TestEqual(TEXT("skipped case spawned nothing"), SkippedFixture.SpawnedActorCount, 0);
    }
    const FCaseSpec* S3Swap = FindCase(TEXT("S3_B_swap"));
    TestNotNull(TEXT("S3_B_swap case"), S3Swap);
    if (S3Swap)
    {
        FSceneFixture S3Fixture;
        FString S3Error;
        const bool bS3Built = BuildSceneCase(World, *S3Swap, S3Fixture, S3Error);
        if (!bS3Built)
        {
            AddInfo(FString::Printf(TEXT("ARS_NATIVE_S3_BUILD_ERROR=%s"), *S3Error));
        }
        TestTrue(TEXT("build S3 mutable mock"), bS3Built);
        TestTrue(TEXT("S3 mutable script ran"), S3Fixture.bMutableMockScriptRan);
        TestEqual(TEXT("S3 swap cycles"), S3Fixture.MutableSwapCycles, 10);
        TestTrue(TEXT("S3 tombstone excluded"), S3Fixture.bTombstoneExcluded);
        TestTrue(TEXT("S3 mock digest stable across swaps"), S3Fixture.bMockDigestStable);
        TestEqual(TEXT("S3 entities spawned"), S3Fixture.SpawnedActorCount, 12);
        TestTrue(TEXT("S3 actors tracked by stable identity"), S3Fixture.EntityActors.Contains(TEXT("e12")) && S3Fixture.EntityActors.Contains(TEXT("e01")));
        ClearSceneFixture(S3Fixture);
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeBenchmarkInstrumentationFormatTest,
    "Game.ARS.Native.InstrumentationFormatter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeBenchmarkInstrumentationFormatTest::RunTest(const FString& Parameters)
{
    using namespace ArsNativeBenchmarkHarness;
    FDetailSample Unavailable;
    const FString UnavailableRow = FormatDetailCsvRow(TEXT("run_u"), 7, 1234.5, Unavailable);
    TestTrue(TEXT("unavailable frame is NOT_AVAILABLE"), UnavailableRow.Contains(TEXT("NOT_AVAILABLE")));
    TestTrue(TEXT("row starts with run id/index/timestamp"), UnavailableRow.StartsWith(TEXT("run_u,7,1234.5000,")));
    TestFalse(TEXT("unavailable does not fake zero gpu"), UnavailableRow.Contains(TEXT(",0.0000,NOT_AVAILABLE,NOT_AVAILABLE")));
    const FString Header = FormatDetailCsvHeader();
    TestTrue(TEXT("detail header has separate game/render/gpu"), Header.Contains(TEXT("game_ms")) && Header.Contains(TEXT("render_ms")) && Header.Contains(TEXT("gpu_ms")) && Header.Contains(TEXT("rhi_ms")));
    TestTrue(TEXT("detail header has draw calls/ram/vram"), Header.Contains(TEXT("draw_calls")) && Header.Contains(TEXT("process_ram_mb")) && Header.Contains(TEXT("vram_used_local_mb")));
    FDetailSample Full;
    Full.bFrameAvailable = true; Full.FrameMs = 16.7;
    Full.bGameAvailable = true; Full.GameMs = 7.5;
    Full.bRenderAvailable = true; Full.RenderMs = 5.25;
    Full.bGpuAvailable = true; Full.GpuMs = 9.75;
    Full.bRhiAvailable = true; Full.RhiMs = 1.5;
    Full.bDrawCallsAvailable = true; Full.DrawCalls = 42; Full.Primitives = 1000;
    Full.bRamAvailable = true; Full.ProcessRamMB = 512.0; Full.ProcessPeakRamMB = 768.0; Full.SystemAvailableRamMB = 4096.0;
    Full.bVramAvailable = true; Full.VramUsedLocalMB = 1024.0; Full.VramBudgetLocalMB = 5600.0; Full.VramUsedSystemMB = 128.0; Full.VramDedicatedTotalMB = 6144.0;
    const FString FullRow = FormatDetailCsvRow(TEXT("run_f"), 8, 2000.0, Full);
    TestTrue(TEXT("full row has separate values"), FullRow.Contains(TEXT("7.5000")) && FullRow.Contains(TEXT("5.2500")) && FullRow.Contains(TEXT("9.7500")) && FullRow.Contains(TEXT("1.5000")));
    TestTrue(TEXT("full row has counters"), FullRow.Contains(TEXT(",42,1000,")));
    TestTrue(TEXT("full row has ram/vram"), FullRow.Contains(TEXT("512.000")) && FullRow.Contains(TEXT("1024.000")) && FullRow.Contains(TEXT("5600.000")));
    TestFalse(TEXT("full row has no NOT_AVAILABLE"), FullRow.Contains(TEXT("NOT_AVAILABLE")));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
