// ARS-01-NATIVE test-only native UE harness (opt-in automation/console only).
// Entire translation unit is compiled only when WITH_DEV_AUTOMATION_TESTS is enabled;
// no production runtime hooks, no save/gameplay/physics writes, no default config edits.
#include "Misc/AutomationTest.h"
#include <initializer_list>

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsNativeFixtureCore.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HighResScreenshot.h"
#include "RHIGlobals.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "RHIDefinitions.h"
#include "UnrealClient.h"
#include "CollisionShape.h"
#include "CollisionQueryParams.h"
#include "GameFramework/Actor.h"

namespace ArsNativeHarness
{
    static ArsNative::FNativeEntity MakeEntity(const FString& Id, int32 Gen, int32 Rev, bool bProtected, std::initializer_list<ArsNative::ERepresentationMode> Modes)
    {
        using namespace ArsNative;
        FNativeEntity Entity;
        Entity.EntityId = Id;
        Entity.Generation = Gen;
        Entity.Revision = Rev;
        Entity.bProtected = bProtected;
        for (ArsNative::ERepresentationMode Mode : Modes)
        {
            Entity.AllowedModes.Add(Mode);
        }
        return Entity;
    }

    struct FWorldFixture
    {
        UWorld* World = nullptr;
        AActor* FixtureActor = nullptr;
        UBoxComponent* RootCollision = nullptr;
        UStaticMeshComponent* IndividualVisual = nullptr;
        AActor* IsmActor = nullptr;
        UInstancedStaticMeshComponent* SharedIsm = nullptr;
        UStaticMesh* Cube = nullptr;
    };

    static FWorldFixture* CreateWorldFixture()
    {
        FWorldFixture* Fixture = new FWorldFixture();
        const UWorld::InitializationValues Init = UWorld::InitializationValues()
            .AllowAudioPlayback(false)
            .CreatePhysicsScene(true)
            .CreateNavigation(false)
            .CreateAISystem(false)
            .ShouldSimulatePhysics(false);
        Fixture->World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (!Fixture->World)
        {
            return Fixture;
        }
        Fixture->World->InitializeActorsForPlay(FURL());
        Fixture->World->BeginPlay();

        Fixture->Cube = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        Fixture->FixtureActor = Fixture->World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
        if (Fixture->FixtureActor)
        {
            Fixture->RootCollision = NewObject<UBoxComponent>(Fixture->FixtureActor);
            Fixture->FixtureActor->SetRootComponent(Fixture->RootCollision);
            Fixture->RootCollision->SetBoxExtent(FVector(50.0f, 50.0f, 50.0f));
            Fixture->RootCollision->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Fixture->RootCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
            Fixture->RootCollision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            Fixture->RootCollision->RegisterComponent();

            Fixture->IndividualVisual = NewObject<UStaticMeshComponent>(Fixture->FixtureActor);
            Fixture->IndividualVisual->SetupAttachment(Fixture->RootCollision);
            Fixture->IndividualVisual->SetStaticMesh(Fixture->Cube);
            Fixture->IndividualVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Fixture->IndividualVisual->RegisterComponent();
        }

        Fixture->IsmActor = Fixture->World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
        if (Fixture->IsmActor)
        {
            Fixture->SharedIsm = NewObject<UInstancedStaticMeshComponent>(Fixture->IsmActor);
            Fixture->IsmActor->SetRootComponent(Fixture->SharedIsm);
            Fixture->SharedIsm->SetStaticMesh(Fixture->Cube);
            Fixture->SharedIsm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Fixture->SharedIsm->RegisterComponent();
        }
        return Fixture;
    }

    static void DestroyWorldFixture(FWorldFixture* Fixture)
    {
        if (!Fixture)
        {
            return;
        }
        if (Fixture->World)
        {
            Fixture->World->DestroyWorld(false);
        }
        delete Fixture;
    }

    struct FOracleSnapshot
    {
        bool bHit = false;
        bool bHitRoot = false;
        bool bHitVisual = false;
        AActor* HitActor = nullptr;
        int32 OverlapCount = 0;
        bool bOverlapRoot = false;
        bool bOverlapVisual = false;
        ECollisionEnabled::Type RootCollisionEnabled = ECollisionEnabled::NoCollision;
        ECollisionResponse RootVisibilityResponse = ECR_Ignore;
        FVector RootLocation = FVector::ZeroVector;
        ECollisionEnabled::Type VisualCollisionEnabled = ECollisionEnabled::NoCollision;
        ECollisionEnabled::Type IsmCollisionEnabled = ECollisionEnabled::NoCollision;
    };

    // Independent collision oracle: queries real UE collision channels/traces,
    // does not derive expected results from the render representation switch.
    static FOracleSnapshot QueryOracle(const FWorldFixture& Fixture)
    {
        FOracleSnapshot Out;
        if (!Fixture.World || !Fixture.FixtureActor || !Fixture.RootCollision)
        {
            return Out;
        }
        FCollisionQueryParams Params(FName(TEXT("ArsNativeOracle")), false);
        FHitResult Hit;
        Out.bHit = Fixture.World->LineTraceSingleByChannel(Hit, FVector(300.0f, 0.0f, 0.0f), FVector(-300.0f, 0.0f, 0.0f), ECC_Visibility, Params);
        if (Out.bHit)
        {
            Out.HitActor = Hit.GetActor();
            Out.bHitRoot = (Hit.GetComponent() == Fixture.RootCollision);
            Out.bHitVisual = (Hit.GetComponent() == Fixture.IndividualVisual);
        }
        TArray<FOverlapResult> Overlaps;
        Fixture.World->OverlapMultiByChannel(Overlaps, FVector::ZeroVector, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(10.0f), Params);
        Out.OverlapCount = Overlaps.Num();
        for (const FOverlapResult& Overlap : Overlaps)
        {
            if (Overlap.GetComponent() == Fixture.RootCollision)
            {
                Out.bOverlapRoot = true;
            }
            if (Overlap.GetComponent() == Fixture.IndividualVisual)
            {
                Out.bOverlapVisual = true;
            }
        }
        Out.RootCollisionEnabled = Fixture.RootCollision->GetCollisionEnabled();
        Out.RootVisibilityResponse = Fixture.RootCollision->GetCollisionResponseToChannel(ECC_Visibility);
        Out.RootLocation = Fixture.RootCollision->GetComponentLocation();
        Out.VisualCollisionEnabled = Fixture.IndividualVisual ? Fixture.IndividualVisual->GetCollisionEnabled() : ECollisionEnabled::NoCollision;
        Out.IsmCollisionEnabled = Fixture.SharedIsm ? Fixture.SharedIsm->GetCollisionEnabled() : ECollisionEnabled::NoCollision;
        return Out;
    }

    static bool OracleIsIntact(const FOracleSnapshot& S)
    {
        return S.bHit && S.bHitRoot && !S.bHitVisual && S.HitActor != nullptr
            && S.OverlapCount == 1 && S.bOverlapRoot && !S.bOverlapVisual
            && S.RootCollisionEnabled == ECollisionEnabled::QueryAndPhysics
            && S.RootVisibilityResponse == ECR_Block
            && S.VisualCollisionEnabled == ECollisionEnabled::NoCollision
            && S.IsmCollisionEnabled == ECollisionEnabled::NoCollision;
    }

    // Optional test-only capture command (runs only in dev builds with automation enabled;
    // invoked explicitly from a real D3D12 PIE/standalone viewport window in Phase C).
    static void ArsNativeCaptureCommand(const TArray<FString>& Args)
    {
        const FString RunId = Args.Num() > 0 ? Args[0] : TEXT("run-unknown");
        const double WarmupS = Args.Num() > 1 ? FCString::Atod(*Args[1]) : 30.0;
        const double CaptureS = Args.Num() > 2 ? FCString::Atod(*Args[2]) : 60.0;
        const FString OutDir = Args.Num() > 3 ? Args[3] : (FPaths::ProjectSavedDir() / TEXT("ARS"));
        if (WarmupS < 0.0 || CaptureS <= 0.0)
        {
            UE_LOG(LogTemp, Error, TEXT("ARS_NATIVE_CAPTURE invalid duration warmup=%.3f capture=%.3f"), WarmupS, CaptureS);
            return;
        }
        IFileManager::Get().MakeDirectory(*OutDir, true);
        const FString OutCsv = OutDir / (RunId + TEXT(".frame_ms.csv"));
        TArray<FString> Lines;
        Lines.Add(TEXT("run_id,frame_index,timestamp_monotonic_ms,frame_ms"));
        struct FCaptureState
        {
            FString RunId;
            FString OutCsv;
            FString OutDir;
            double WarmupS = 0.0;
            double CaptureS = 0.0;
            double FirstWallS = 0.0;
            double LastWallS = 0.0;
            double CaptureElapsedS = 0.0;
            int64 FrameIndex = 0;
            int64 CapturedFrames = 0;
            TArray<FString> Lines;
            FTSTicker::FDelegateHandle TickerHandle;
        };
        TSharedPtr<FCaptureState> State = MakeShared<FCaptureState>();
        State->RunId = RunId;
        State->OutCsv = OutCsv;
        State->OutDir = OutDir;
        State->WarmupS = WarmupS;
        State->CaptureS = CaptureS;
        State->Lines = Lines;
        FScreenshotRequest::RequestScreenshot(OutDir / (RunId + TEXT(".begin.png")), false, false);
        State->TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float) -> bool
        {
            const double NowS = FPlatformTime::Seconds();
            const double NowMs = NowS * 1000.0;
            double DeltaMs = 0.0;
            if (State->LastWallS > 0.0)
            {
                DeltaMs = (NowS - State->LastWallS) * 1000.0;
            }
            State->LastWallS = NowS;
            if (State->FirstWallS <= 0.0)
            {
                State->FirstWallS = NowS;
                DeltaMs = 0.0;
            }
            const double ElapsedWallS = NowS - State->FirstWallS;
            State->FrameIndex++;
            if (ElapsedWallS >= State->WarmupS && State->CaptureElapsedS < State->CaptureS)
            {
                if (DeltaMs > 0.0)
                {
                    State->Lines.Add(FString::Printf(TEXT("%s,%d,%.4f,%.4f"), *State->RunId, static_cast<int32>(State->FrameIndex), NowMs, DeltaMs));
                    State->CapturedFrames++;
                    State->CaptureElapsedS += DeltaMs / 1000.0;
                }
            }
            if (State->CaptureElapsedS >= State->CaptureS)
            {
                FScreenshotRequest::RequestScreenshot(State->OutDir / (State->RunId + TEXT(".end.png")), false, false);
                FString CsvText;
                for (const FString& Line : State->Lines)
                {
                    CsvText += Line;
                    CsvText += TEXT("\n");
                }
                FFileHelper::SaveStringToFile(CsvText, *State->OutCsv);
                UE_LOG(LogTemp, Warning, TEXT("ARS_NATIVE_CAPTURE_DONE run=%s frames=%d csv=%s"), *State->RunId, static_cast<int32>(State->CapturedFrames), *State->OutCsv);
                FTSTicker::GetCoreTicker().RemoveTicker(State->TickerHandle);
                return false;
            }
            return true;
        }));
        UE_LOG(LogTemp, Warning, TEXT("ARS_NATIVE_CAPTURE_STARTED run=%s warmup=%.1f capture=%.1f out=%s"), *RunId, WarmupS, CaptureS, *OutCsv);
    }

    static FAutoConsoleCommand ArsNativeCaptureCmd(
        TEXT("Ars.Native.Capture"),
        TEXT("Test-only: sample real frame deltas into CSV after warmup (dev automation builds only). Args: RunId WarmupS CaptureS OutDir"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&ArsNativeCaptureCommand));

    static FString GetPrimaryAdapterString()
    {
        // Actual chosen RHI adapter, not the OS primary/display adapter brand.
        const FString RhiAdapter = GRHIGlobals.GpuInfo.AdapterName;
        return RhiAdapter.IsEmpty() ? FPlatformMisc::GetPrimaryGPUBrand() : RhiAdapter;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeIdentityLifecycleTest,
    "Game.ARS.Native.IdentityLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeIdentityLifecycleTest::RunTest(const FString& Parameters)
{
    using namespace ArsNative;
    using namespace ArsNativeHarness;

    // Deterministic sorted admission.
    FNativeFixtureManager Manager(TEXT("asset://ars/native-world"), 1, 16, 16);
    FNativeSnapshot Snapshot;
    Snapshot.WorldId = Manager.WorldId;
    Snapshot.Epoch = 1;
    Snapshot.Sequence = 1;
    Snapshot.Entities.Add(MakeEntity(TEXT("e2"), 1, 1, false, { ERepresentationMode::Near }));
    Snapshot.Entities.Add(MakeEntity(TEXT("e1"), 1, 1, false, { ERepresentationMode::Near }));
    FString Reason;
    TestTrue(TEXT("snapshot applied"), Manager.ApplySnapshot(Snapshot, Reason));
    TestEqual(TEXT("two proxies"), Manager.Proxies.Num(), 2);
    TestTrue(TEXT("proxy e1 exists"), Manager.FindProxy(TEXT("e1")) != nullptr);
    TestTrue(TEXT("proxy e2 exists"), Manager.FindProxy(TEXT("e2")) != nullptr);
    TArray<FString> Keys = Manager.SortedProxyKeys();
    TestEqual(TEXT("deterministic key order first"), Keys.Num() > 0 ? Keys[0] : FString(), FString(TEXT("asset://ars/native-world|e1")));
    TestEqual(TEXT("deterministic key order second"), Keys.Num() > 1 ? Keys[1] : FString(), FString(TEXT("asset://ars/native-world|e2")));

    // Stable logical identity vs compacted slot indices.
    FNativeStableSlots Slots;
    TestEqual(TEXT("slot a"), Slots.Add(TEXT("w|a")), 0);
    TestEqual(TEXT("slot b"), Slots.Add(TEXT("w|b")), 1);
    TestEqual(TEXT("slot c"), Slots.Add(TEXT("w|c")), 2);
    Slots.Remove(TEXT("w|a"));
    TestEqual(TEXT("c compacted to slot 0"), Slots.SlotOf(TEXT("w|c")), 0);
    TestEqual(TEXT("b remains slot 1"), Slots.SlotOf(TEXT("w|b")), 1);
    TestEqual(TEXT("a absent"), Slots.SlotOf(TEXT("w|a")), INDEX_NONE);
    TestEqual(TEXT("reinsert new slot"), Slots.Add(TEXT("w|a")), 2);
    TestEqual(TEXT("key at new slot"), Slots.KeyAt(2), FString(TEXT("w|a")));
    TestEqual(TEXT("b key at 1"), Slots.KeyAt(1), FString(TEXT("w|b")));
    TestEqual(TEXT("c key at 0"), Slots.KeyAt(0), FString(TEXT("w|c")));

    // Revision invalidation cancels old token; late completion dropped.
    FString TokenId = Manager.Queue.Num() > 0 ? Manager.Queue[0].TokenId : FString();
    TestTrue(TEXT("token queued"), !TokenId.IsEmpty());
    Snapshot.Sequence = 2;
    Snapshot.Entities[1].Revision = 2; // e1
    Snapshot.Entities[1].Generation = 3;
    TestTrue(TEXT("revision snapshot applied"), Manager.ApplySnapshot(Snapshot, Reason));
    const FNativeProxy* Updated = Manager.FindProxy(TEXT("e1"));
    TestNotNull(TEXT("updated proxy exists"), Updated);
    if (Updated)
    {
        TestEqual(TEXT("generation updated"), Updated->Generation, 3);
        TestEqual(TEXT("revision updated"), Updated->Revision, 2);
    }
    FString Result;
    TestFalse(TEXT("old token dropped"), Manager.CompleteTransition(TokenId, Result));
    TestTrue(TEXT("old token dropped reason"), Result.StartsWith(TEXT("DROPPED_")));

    // Tombstone remove and no regeneration.
    Snapshot.Sequence = 3;
    Snapshot.Tombstones.Add(TEXT("e2"));
    TestTrue(TEXT("tombstone snapshot applied"), Manager.ApplySnapshot(Snapshot, Reason));
    TestTrue(TEXT("tombstoned proxy removed"), Manager.FindProxy(TEXT("e2")) == nullptr);
    FNativeEvent RegenEvent;
    RegenEvent.WorldId = Manager.WorldId;
    RegenEvent.Epoch = 1;
    RegenEvent.Sequence = 1;
    RegenEvent.Type = TEXT("REMOVE");
    RegenEvent.EntityId = TEXT("e2");
    TestTrue(TEXT("remove event accepted"), Manager.ApplyEvent(RegenEvent, Reason));
    FNativeEvent UpsertAfterTombstone;
    UpsertAfterTombstone.WorldId = Manager.WorldId;
    UpsertAfterTombstone.Epoch = 1;
    UpsertAfterTombstone.Sequence = 2;
    UpsertAfterTombstone.Type = TEXT("UPSERT");
    UpsertAfterTombstone.EntityId = TEXT("e2");
    TestFalse(TEXT("tombstoned upsert rejected"), Manager.ApplyEvent(UpsertAfterTombstone, Reason));
    TestEqual(TEXT("tombstoned reason"), Reason, FString(TEXT("TOMBSTONED_NO_REGEN")));

    // Out-of-order/duplicate/malformed/stale/world/epoch/schema filtering.
    FNativeEvent DuplicateEvent;
    DuplicateEvent.WorldId = Manager.WorldId;
    DuplicateEvent.Epoch = 1;
    DuplicateEvent.Sequence = 1;
    DuplicateEvent.Type = TEXT("UPSERT");
    DuplicateEvent.EntityId = TEXT("e9");
    TestFalse(TEXT("duplicate sequence rejected"), Manager.ApplyEvent(DuplicateEvent, Reason));
    TestEqual(TEXT("duplicate reason"), Reason, FString(TEXT("OUT_OF_ORDER_EVENT")));
    FNativeEvent Malformed;
    Malformed.WorldId = Manager.WorldId;
    Malformed.Epoch = 1;
    Malformed.Sequence = 9;
    Malformed.Type = TEXT("UPSERT");
    TestFalse(TEXT("malformed event rejected"), Manager.ApplyEvent(Malformed, Reason));
    TestEqual(TEXT("malformed reason"), Reason, FString(TEXT("MALFORMED_EVENT")));
    FNativeSnapshot WrongWorld = Snapshot;
    WrongWorld.Sequence = 10;
    WrongWorld.WorldId = TEXT("other-world");
    TestFalse(TEXT("wrong world rejected"), Manager.ApplySnapshot(WrongWorld, Reason));
    TestEqual(TEXT("wrong world reason"), Reason, FString(TEXT("WRONG_WORLD_OR_EPOCH")));
    FNativeSnapshot WrongEpoch = Snapshot;
    WrongEpoch.Sequence = 11;
    WrongEpoch.Epoch = 99;
    TestFalse(TEXT("wrong epoch rejected"), Manager.ApplySnapshot(WrongEpoch, Reason));
    TestEqual(TEXT("wrong epoch reason"), Reason, FString(TEXT("WRONG_WORLD_OR_EPOCH")));
    FNativeSnapshot WrongSchema = Snapshot;
    WrongSchema.Sequence = 12;
    WrongSchema.SchemaVersion = TEXT("bad-schema");
    TestFalse(TEXT("wrong schema rejected"), Manager.ApplySnapshot(WrongSchema, Reason));
    TestEqual(TEXT("wrong schema reason"), Reason, FString(TEXT("WRONG_SCHEMA")));
    FNativeSnapshot Stale = Snapshot;
    TestFalse(TEXT("stale sequence rejected"), Manager.ApplySnapshot(Stale, Reason));
    TestEqual(TEXT("stale reason"), Reason, FString(TEXT("STALE_SEQUENCE")));

    // F7: malformed snapshot duplicate/empty entity IDs rejected explicitly.
    FNativeFixtureManager MalformedManager(TEXT("asset://ars/native-malformed"), 1, 8, 8);
    FNativeSnapshot DuplicateSnapshot;
    DuplicateSnapshot.WorldId = MalformedManager.WorldId;
    DuplicateSnapshot.Sequence = 1;
    DuplicateSnapshot.Entities.Add(MakeEntity(TEXT("dup"), 1, 1, false, { ERepresentationMode::Near }));
    DuplicateSnapshot.Entities.Add(MakeEntity(TEXT("dup"), 2, 1, false, { ERepresentationMode::Near }));
    TestFalse(TEXT("duplicate entity snapshot rejected"), MalformedManager.ApplySnapshot(DuplicateSnapshot, Reason));
    TestEqual(TEXT("duplicate entity reason"), Reason, FString(TEXT("DUPLICATE_ENTITY_ID")));
    FNativeSnapshot EmptyIdSnapshot;
    EmptyIdSnapshot.WorldId = MalformedManager.WorldId;
    EmptyIdSnapshot.Sequence = 2;
    EmptyIdSnapshot.Entities.Add(MakeEntity(TEXT(""), 1, 1, false, { ERepresentationMode::Near }));
    TestFalse(TEXT("empty entity id snapshot rejected"), MalformedManager.ApplySnapshot(EmptyIdSnapshot, Reason));
    TestEqual(TEXT("empty entity reason"), Reason, FString(TEXT("MALFORMED_ENTITY_ID")));

    // F7: manual override cleared when authority removes the allowed mode on revision update.
    FNativeFixtureManager OverrideManager(TEXT("asset://ars/native-override"), 1, 8, 8);
    FNativeSnapshot OverrideSnapshot;
    OverrideSnapshot.WorldId = OverrideManager.WorldId;
    OverrideSnapshot.Sequence = 1;
    OverrideSnapshot.Entities.Add(MakeEntity(TEXT("e_manual"), 1, 1, false, { ERepresentationMode::Near, ERepresentationMode::Fallback }));
    TestTrue(TEXT("override initial snapshot"), OverrideManager.ApplySnapshot(OverrideSnapshot, Reason));
    TestTrue(TEXT("manual fallback selected"), OverrideManager.SelectRepresentation(TEXT("e_manual"), ERepresentationMode::Fallback, Reason));
    OverrideSnapshot.Sequence = 2;
    OverrideSnapshot.Entities[0].Revision = 2;
    OverrideSnapshot.Entities[0].AllowedModes.Reset();
    OverrideSnapshot.Entities[0].AllowedModes.Add(ERepresentationMode::Near);
    TestTrue(TEXT("override revision snapshot"), OverrideManager.ApplySnapshot(OverrideSnapshot, Reason));
    TestTrue(TEXT("stale manual override removed"), !OverrideManager.ManualOverrides.Contains(TEXT("asset://ars/native-override|e_manual")));
    const FNativeProxy* ResetProxy = OverrideManager.FindProxy(TEXT("e_manual"));
    TestTrue(TEXT("override mode reset to allowed near"), ResetProxy && ResetProxy->Mode == ERepresentationMode::Near && !ResetProxy->bManual);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeProtectedCapsSafetyTest,
    "Game.ARS.Native.ProtectedCapsSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeProtectedCapsSafetyTest::RunTest(const FString& Parameters)
{
    using namespace ArsNative;
    using namespace ArsNativeHarness;

    // Protected priority over optional under hard cap with deterministic eviction.
    FNativeFixtureManager ProtectedManager(TEXT("asset://ars/native-protected"), 1, 2, 8);
    FNativeSnapshot ProtectedSnapshot;
    ProtectedSnapshot.WorldId = ProtectedManager.WorldId;
    ProtectedSnapshot.Sequence = 1;
    ProtectedSnapshot.Entities.Add(MakeEntity(TEXT("a_opt"), 1, 1, false, { ERepresentationMode::Near }));
    ProtectedSnapshot.Entities.Add(MakeEntity(TEXT("b_opt"), 1, 1, false, { ERepresentationMode::Near }));
    ProtectedSnapshot.Entities.Add(MakeEntity(TEXT("c_prot"), 1, 1, true, { ERepresentationMode::Near }));
    FString Reason;
    TestTrue(TEXT("protected snapshot applied"), ProtectedManager.ApplySnapshot(ProtectedSnapshot, Reason));
    TestEqual(TEXT("cap respected"), ProtectedManager.Proxies.Num(), 2);
    TestNotNull(TEXT("protected admitted"), ProtectedManager.FindProxy(TEXT("c_prot")));
    TestEqual(TEXT("no protected unsatisfied"), ProtectedManager.ProtectedUnsatisfied.Num(), 0);
    TestEqual(TEXT("one deferred optional"), ProtectedManager.Deferred.Num(), 1);
    TestNotNull(TEXT("protected proxy is visible"), ProtectedManager.FindProxy(TEXT("c_prot")));

    // Protected over cap is explicit, never silently dropped.
    FNativeFixtureManager OverCap(TEXT("asset://ars/native-overcap"), 1, 1, 8);
    FNativeSnapshot OverCapSnapshot;
    OverCapSnapshot.WorldId = OverCap.WorldId;
    OverCapSnapshot.Sequence = 1;
    OverCapSnapshot.Entities.Add(MakeEntity(TEXT("p1"), 1, 1, true, { ERepresentationMode::Near }));
    OverCapSnapshot.Entities.Add(MakeEntity(TEXT("p2"), 1, 1, true, { ERepresentationMode::Near }));
    TestTrue(TEXT("overcap snapshot applied"), OverCap.ApplySnapshot(OverCapSnapshot, Reason));
    TestEqual(TEXT("overcap proxies"), OverCap.Proxies.Num(), 1);
    TestEqual(TEXT("explicit unsatisfied"), OverCap.ProtectedUnsatisfied.Num(), 1);
    TestTrue(TEXT("protected over cap counter"), OverCap.GetCounter(TEXT("protected_over_cap")) == 1);

    // allowed_modes is a hard contract: FAR-only entity never gets NEAR default.
    FNativeFixtureManager AllowedManager(TEXT("asset://ars/native-allowed"), 1, 8, 8);
    FNativeSnapshot AllowedSnapshot;
    AllowedSnapshot.WorldId = AllowedManager.WorldId;
    AllowedSnapshot.Sequence = 1;
    AllowedSnapshot.Entities.Add(MakeEntity(TEXT("far_only"), 1, 1, false, { ERepresentationMode::Far }));
    TestTrue(TEXT("allowed snapshot applied"), AllowedManager.ApplySnapshot(AllowedSnapshot, Reason));
    const FNativeProxy* FarOnly = AllowedManager.FindProxy(TEXT("far_only"));
    TestNotNull(TEXT("far_only proxy"), FarOnly);
    if (FarOnly)
    {
        TestTrue(TEXT("mode stays in allowed set"), FarOnly->Mode == ERepresentationMode::Unavailable || FarOnly->Mode == ERepresentationMode::Far);
        TestFalse(TEXT("NEAR not projected"), FarOnly->Mode == ERepresentationMode::Near);
    }

    // Bounded queue + explicit malformed/stale inputs + actuator denial.
    FNativeFixtureManager Bounded(TEXT("asset://ars/native-bounded"), 1, 8, 2);
    FNativeSnapshot BoundedSnapshot;
    BoundedSnapshot.WorldId = Bounded.WorldId;
    BoundedSnapshot.Sequence = 1;
    for (int32 Index = 0; Index < 6; ++Index)
    {
        BoundedSnapshot.Entities.Add(MakeEntity(FString::Printf(TEXT("e%d"), Index), 1, 1, false, { ERepresentationMode::Near }));
    }
    TestTrue(TEXT("bounded snapshot applied"), Bounded.ApplySnapshot(BoundedSnapshot, Reason));
    TestEqual(TEXT("bounded queue cap"), Bounded.Queue.Num(), 2);
    TestTrue(TEXT("queue drop counter"), Bounded.GetCounter(TEXT("queue_dropped")) == 4);
    FString ActuatorReason;
    TestFalse(TEXT("actuator denied"), Bounded.RequestActuator(TEXT("r.Lumen"), ActuatorReason));
    TestEqual(TEXT("actuator reason"), ActuatorReason, FString(TEXT("ACTUATOR_DENIED")));
    TestFalse(TEXT("automatic actuator false"), Bounded.bAutomaticActuator);
    TestEqual(TEXT("actuator grant none"), Bounded.ActuatorGrant, FString(TEXT("NONE_IN_THIS_GATE")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeRenderSwitchCollisionOracleTest,
    "Game.ARS.Native.RenderSwitchCollisionOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeRenderSwitchCollisionOracleTest::RunTest(const FString& Parameters)
{
    using namespace ArsNativeHarness;
    FWorldFixture* Fixture = CreateWorldFixture();
    if (!TestNotNull(TEXT("test world created"), Fixture) || !TestNotNull(TEXT("test world pointer"), Fixture->World))
    {
        DestroyWorldFixture(Fixture);
        return false;
    }
    if (!TestNotNull(TEXT("base cube mesh"), Fixture->Cube) || !TestNotNull(TEXT("fixture actor"), Fixture->FixtureActor))
    {
        DestroyWorldFixture(Fixture);
        return false;
    }

    // Predeclared expectation: root box is the only collision provider; visuals no-collision.
    const FOracleSnapshot Before = QueryOracle(*Fixture);
    TestTrue(TEXT("oracle intact before switch"), OracleIsIntact(Before));

    // Render-only switch: hide individual visual, move to shared ISM instance.
    const FVector Location = Fixture->FixtureActor->GetActorLocation();
    Fixture->IndividualVisual->SetVisibility(false);
    const int32 InstanceIndex = Fixture->SharedIsm ? Fixture->SharedIsm->AddInstance(FTransform(Location), false) : INDEX_NONE;
    TestTrue(TEXT("ISM instance added"), InstanceIndex != INDEX_NONE);
    const FOracleSnapshot After = QueryOracle(*Fixture);
    TestTrue(TEXT("oracle intact after switch"), OracleIsIntact(After));
    TestTrue(TEXT("transform unchanged"), After.RootLocation.Equals(Before.RootLocation, 0.001));
    TestEqual(TEXT("collision enabled unchanged"), static_cast<int32>(After.RootCollisionEnabled), static_cast<int32>(Before.RootCollisionEnabled));
    TestEqual(TEXT("visibility response unchanged"), static_cast<int32>(After.RootVisibilityResponse), static_cast<int32>(Before.RootVisibilityResponse));

    // Remove/reinsert instance must not alter stable logical identity or collision.
    if (Fixture->SharedIsm && InstanceIndex != INDEX_NONE)
    {
        Fixture->SharedIsm->RemoveInstance(InstanceIndex);
        const int32 Reinserted = Fixture->SharedIsm->AddInstance(FTransform(Location), false);
        TestTrue(TEXT("instance reinserted"), Reinserted != INDEX_NONE);
        const FOracleSnapshot ReinsertedOracle = QueryOracle(*Fixture);
        TestTrue(TEXT("oracle intact after remove/reinsert"), OracleIsIntact(ReinsertedOracle));
    }

    // Negative control: if a render visual is given collision, the oracle must detect it.
    Fixture->IndividualVisual->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Fixture->IndividualVisual->SetCollisionResponseToAllChannels(ECR_Ignore);
    Fixture->IndividualVisual->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    const FOracleSnapshot BadOracle = QueryOracle(*Fixture);
    const bool bNegativeDetected = !OracleIsIntact(BadOracle);
    TestTrue(TEXT("negative control detected duplicate/visual collision"), bNegativeDetected);
    Fixture->IndividualVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestTrue(TEXT("oracle restored after negative control"), OracleIsIntact(QueryOracle(*Fixture)));

    DestroyWorldFixture(Fixture);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsNativeD3D12CaptureGateTest,
    "Game.ARS.Native.D3D12CaptureGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsNativeD3D12CaptureGateTest::RunTest(const FString& Parameters)
{
    using namespace ArsNativeHarness;
    // Deliberately opt-in: this test must only be run in Phase C with a real D3D12 viewport/window.
    if (!FParse::Param(FCommandLine::Get(), TEXT("ARSBenchCapture")))
    {
        AddError(TEXT("ARS_NATIVE_OPT_IN_NOT_SET: pass -ARSBenchCapture only in an approved real D3D12 window"));
        return false;
    }
    if (!GDynamicRHI)
    {
        AddError(TEXT("D3D12_ADAPTER_FAIL: GDynamicRHI is null"));
        return false;
    }
    const ERHIInterfaceType InterfaceType = RHIGetInterfaceType();
    const FString RhiName = FString(GDynamicRHI->GetName());
    const FString Adapter = GetPrimaryAdapterString();
    AddInfo(FString::Printf(TEXT("ARS_NATIVE_RHI=%s TYPE=%d ADAPTER=%s"), *RhiName, static_cast<int32>(InterfaceType), *Adapter));
    TestTrue(TEXT("real D3D12 RHI interface"), InterfaceType == ERHIInterfaceType::D3D12);
    TestTrue(TEXT("real D3D12 RHI name"), RhiName.Contains(TEXT("D3D12")));
    TestTrue(TEXT("adapter is not software/Null"), !Adapter.Contains(TEXT("Basic Render")) && !Adapter.Contains(TEXT("WARP")) && !Adapter.Contains(TEXT("Microsoft")));
    TestTrue(TEXT("adapter is not iGPU"), !Adapter.Contains(TEXT("Intel")));
    TestTrue(TEXT("target adapter family RTX 3060 Laptop present"), Adapter.Contains(TEXT("3060")));

    FString CaseId;
    FParse::Value(FCommandLine::Get(), TEXT("ARSCase="), CaseId);
    FString OutDir;
    if (!FParse::Value(FCommandLine::Get(), TEXT("ARSOutDir="), OutDir))
    {
        OutDir = FPaths::ProjectSavedDir() / TEXT("ARS");
    }
    IFileManager::Get().MakeDirectory(*OutDir, true);
    const FString GateFile = OutDir / TEXT("D3D12-GATE.json");
    const FString Json = FString::Printf(
        TEXT("{\"rhi\":\"%s\",\"interface_type\":%d,\"adapter\":\"%s\",\"case\":\"%s\"}\n"),
        *RhiName, static_cast<int32>(InterfaceType), *Adapter, *CaseId);
    TestTrue(TEXT("gate evidence written"), FFileHelper::SaveStringToFile(Json, *GateFile));
    AddInfo(FString::Printf(TEXT("ARS_NATIVE_GATE_WRITTEN=%s"), *GateFile));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
