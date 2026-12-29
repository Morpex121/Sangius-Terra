#include "Misc/AutomationTest.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsTestItem.h"
#include "RuneRoomGeneratedLifecycle.h"
#include "RunePhysicsRoomSI.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "HAL/IConsoleManager.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomExtendedBoundaryAuthoritySlice,
    "Game.Runes.Physics.FullRoom.ExtendedBoundaryAuthoritySlice",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomExtendedBoundaryAuthoritySlice::RunTest(const FString&)
{
    IConsoleVariable* RockProbe=IConsoleManager::Get().FindConsoleVariable(TEXT("r.PhysicsRoom.RockProbe"));
    if(!RockProbe) { AddError(TEXT("P5 RockProbe console variable unavailable")); return false; }
    const int32 PreviousRockProbe=RockProbe->GetInt();
    RockProbe->Set(1,ECVF_SetByCode);

    auto& Lifecycle=RuneRoomGeneratedLifecycle::Bank();
    const int32 InitialOccupied=Lifecycle.Occupied();
    const uint64 InitialEpoch=Lifecycle.Epoch();
    const RuneRoomGeneratedLifecycle::EPhase InitialState=Lifecycle.State();
    AddInfo(FString::Printf(TEXT("P5_LIFECYCLE_INITIAL epoch=%llu state=%d occupied=%d"),
        static_cast<unsigned long long>(InitialEpoch),int32(InitialState),InitialOccupied));

    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game,false));
    ARunePhysicsTestRoom* Room=World.IsValid()?World->SpawnActor<ARunePhysicsTestRoom>():nullptr;
    TSharedPtr<FStreamableHandle> RockMeshLoadHandle;
    bool Result=false;
    int32 P5BoundaryOwnerSlot=INDEX_NONE;
    RuneRoomGeneratedLifecycle::IOwner* P5BoundaryOwner=nullptr;

    if(!Room)
    {
        AddError(TEXT("P5 isolated world or normal room actor allocation failed"));
    }
    else
    {
        const FSoftObjectPath RockMeshPath(TEXT("/Game/Rock_Collection_04/Meshes/Rock_01/StaticMeshes/SM_Rock_01"));
        auto IsExactRockIdentity=[&](const ARunePhysicsTestItem* Candidate)->bool
        {
            return Room->P4TestItemCount()==1 && IsValid(Candidate) &&
                Candidate->GetStableItemId()==TEXT("stone-01") &&
                Candidate->Material==EMaterialType::Stone && Candidate->VisualVariant==0 &&
                !Candidate->bFragment && Candidate->Room==Room && Candidate->GetOwner()==Room &&
                Candidate->VisualMesh==RockMeshPath;
        };
        auto RockIdentityDiagnostic=[&](const ARunePhysicsTestItem* Candidate)->FString
        {
            if(!IsValid(Candidate))
                return FString::Printf(TEXT("items=%d rock=missing expected-id=stone-01 expected-material=Stone expected-variant=0 expected-fragment=0 expected-room-owner=Room expected-visual=%s"),
                    Room->P4TestItemCount(),*RockMeshPath.ToString());
            return FString::Printf(TEXT("items=%d id=%s material=%d variant=%d fragment=%d room-match=%d owner-match=%d visual=%s expected-visual=%s"),
                Room->P4TestItemCount(),*Candidate->GetStableItemId(),int32(Candidate->Material),Candidate->VisualVariant,
                Candidate->bFragment?1:0,Candidate->Room==Room?1:0,Candidate->GetOwner()==Room?1:0,
                *Candidate->VisualMesh.ToString(),*RockMeshPath.ToString());
        };

        RockMeshLoadHandle=UAssetManager::GetStreamableManager().RequestAsyncLoad(RockMeshPath,FStreamableDelegate());
        if(!RockMeshLoadHandle)
        {
            AddError(TEXT("P5 Rock_01 mesh async load request failed"));
        }
        else
        {
            FlushAsyncLoading();
            Room->DispatchBeginPlay();
            for(int32 Turn=0;Turn<256 && Lifecycle.ClockStopped();++Turn) Lifecycle.Advance();
            if(Lifecycle.ClockStopped())
            {
                AddError(FString::Printf(TEXT("P5 lifecycle bootstrap remained stopped after 256 turns state=%d occupied=%d"),
                    int32(Lifecycle.State()),Lifecycle.Occupied()));
            }
            else
            {
                ARunePhysicsTestItem* Rock=Room->P4TestRock();
                const bool PrePumpIdentity=IsExactRockIdentity(Rock);
                AddInfo(FString::Printf(TEXT("P5_PREPUMP_EXACT_ROCK valid=%d %s"),
                    PrePumpIdentity?1:0,*RockIdentityDiagnostic(Rock)));
                if(!PrePumpIdentity)
                    AddError(FString::Printf(TEXT("P5 pre-pump identity predicate failed: expected exactly stone-01 Rock_01 with exact room ownership; %s"),
                        *RockIdentityDiagnostic(Rock)));

                int32 SourceTicks=0;
                if(PrePumpIdentity)
                {
                    for(;SourceTicks<32768 && !Room->P4TestSourcesReady();++SourceTicks)
                    {
                        Room->Tick(float(RuneRoomSI::Step));
                        if(RockMeshLoadHandle.IsValid() && !RockMeshLoadHandle->HasLoadCompleted()) FlushAsyncLoading();
                    }
                }
                const bool SourceIdentity=IsExactRockIdentity(Rock);
                const bool RockReady=IsValid(Rock) && Rock->IsRoomSourceReady();
                const bool SourcesReady=Room->P4TestSourcesReady();
                const bool SourceCertificatePresent=IsValid(Rock) && Rock->CertifiedSource;
                const bool SourceCertificateIssuedForExactRoomAndItem=SourceCertificatePresent && Rock->CertifiedSource->IsIssuedFor(*Room,*Rock);
                const bool SourceCertificateHasCurrentMassProperties=SourceCertificatePresent && Rock->CertifiedSource->HasCurrentMassProperties();
                const FString SourceDiagnostic=IsValid(Rock)?Rock->SourceReadinessDiagnosticForTest():TEXT("no Rock item");
                AddInfo(FString::Printf(TEXT("P5_SOURCE_CERTIFIED ticks=%d exact-rock=%d rock-ready=%d room-sources-ready=%d certificate=%d certificate-exact-issuance=%d certificate-current-mass=%d identity={%s} source-diagnostic={%s}"),
                    SourceTicks,SourceIdentity?1:0,RockReady?1:0,SourcesReady?1:0,
                    SourceCertificatePresent?1:0,SourceCertificateIssuedForExactRoomAndItem?1:0,
                    SourceCertificateHasCurrentMassProperties?1:0,*RockIdentityDiagnostic(Rock),*SourceDiagnostic));
                if(SourceTicks>=32768 && !SourcesReady)
                    AddError(TEXT("P5 source tick cap exhausted: room sources did not become ready within 32768 ticks"));
                if(!SourceIdentity)
                    AddError(FString::Printf(TEXT("P5 certified source identity failed: %s"),*RockIdentityDiagnostic(Rock)));
                if(!RockReady)
                    AddError(FString::Printf(TEXT("P5 source predicate failed: Rock source not certified ready; diagnostic=%s"),*SourceDiagnostic));
                if(!SourcesReady) AddError(TEXT("P5 source predicate failed: room sources not ready"));
                if(!SourceCertificatePresent || !SourceCertificateIssuedForExactRoomAndItem || !SourceCertificateHasCurrentMassProperties)
                    AddError(TEXT("P5 source predicate failed: Rock source certificate is missing, not issued for the exact Room and Rock, or has stale mass properties"));

                bool BoundaryReady=false;
                int32 BoundaryTicks=0;
                if(SourceIdentity && RockReady && SourcesReady && SourceCertificatePresent &&
                    SourceCertificateIssuedForExactRoomAndItem && SourceCertificateHasCurrentMassProperties)
                {
                    for(;BoundaryTicks<8192 && !(Room->P4TestBoundaryAttempted() && Room->P4TestPublishedBoundary());++BoundaryTicks)
                        Room->Tick(float(RuneRoomSI::Step));
                    const bool Attempted=Room->P4TestBoundaryAttempted();
                    const bool OwnerSlot=Room->P4TestOwnerSlotValid();
                    const bool Published=Room->P4TestPublishedBoundary();
                    const bool Bound=Room->P4TestBoundaryBoundTo(*Rock);
                    if(Attempted && OwnerSlot && Published && Bound)
                    {
                        P5BoundaryOwnerSlot=Room->BoundaryOwnerSlot;
                        P5BoundaryOwner=Lifecycle.Get(P5BoundaryOwnerSlot);
                    }
                    AddInfo(FString::Printf(TEXT("P5_BOUNDARY_READY ticks=%d attempted=%d owner-slot=%d published=%d bound-rock=%d captured-owner-slot=%d captured-owner=%d"),
                        BoundaryTicks,Attempted,OwnerSlot,Published,Bound,P5BoundaryOwnerSlot,P5BoundaryOwner?1:0));
                    if(BoundaryTicks>=8192 && !(Attempted && Published))
                        AddError(TEXT("P5 boundary tick cap exhausted: attempted and published boundary was not ready within 8192 ticks"));
                    if(!Attempted) AddError(TEXT("P5 boundary predicate failed: boundary was not attempted"));
                    if(!OwnerSlot) AddError(TEXT("P5 boundary predicate failed: retained lifecycle owner slot is invalid"));
                    if(!Published) AddError(TEXT("P5 boundary predicate failed: boundary was not published"));
                    if(!Bound) AddError(TEXT("P5 boundary predicate failed: published boundary is not bound to the exact Rock"));
                    BoundaryReady=Attempted && OwnerSlot && Published && Bound;
                }

                if(SourceIdentity && RockReady && SourcesReady && BoundaryReady)
                {
                    Room->P4TestResetAuthorityRecheck();
                    Room->Step(RuneRoomSI::Step);
                    const bool Ran=Room->P4TestAuthorityRecheckRan();
                    const bool Accepted=Room->P4TestAuthorityAccepted();
                    const FString Failure=Room->P4TestAuthorityFailure();
                    const bool Authority=Ran && Accepted && Failure==TEXT("None");
                    AddInfo(FString::Printf(TEXT("P5_AUTHORITY_RECHECK ran=%d accepted=%d failure=%s"),Ran,Accepted,*Failure));
                    if(!Ran) AddError(TEXT("P5 authority predicate failed: recheck did not run"));
                    if(!Accepted) AddError(FString::Printf(TEXT("P5 authority predicate failed: recheck rejected failure=%s"),*Failure));
                    if(Failure!=TEXT("None")) AddError(FString::Printf(TEXT("P5 authority predicate failed: failure was %s, expected None"),*Failure));

                    const bool TerminalIdentity=IsExactRockIdentity(Rock);
                    const bool TerminalRockReady=IsValid(Rock) && Rock->IsRoomSourceReady();
                    const bool TerminalSourcesReady=Room->P4TestSourcesReady();
                    const bool TerminalCertificatePresent=IsValid(Rock) && Rock->CertifiedSource;
                    const bool TerminalCertificateIssuedForExactRoomAndItem=TerminalCertificatePresent && Rock->CertifiedSource->IsIssuedFor(*Room,*Rock);
                    const bool TerminalCertificateHasCurrentMassProperties=TerminalCertificatePresent && Rock->CertifiedSource->HasCurrentMassProperties();
                    const bool TerminalAttempted=Room->P4TestBoundaryAttempted();
                    const bool TerminalOwnerSlot=Room->P4TestOwnerSlotValid();
                    const bool TerminalPublished=Room->P4TestPublishedBoundary();
                    const bool TerminalBound=IsValid(Rock) && Room->P4TestBoundaryBoundTo(*Rock);
                    const bool TerminalCapturedOwnerSlot=Room->BoundaryOwnerSlot==P5BoundaryOwnerSlot &&
                        P5BoundaryOwnerSlot!=INDEX_NONE && Lifecycle.Get(P5BoundaryOwnerSlot)==P5BoundaryOwner;
                    const FString TerminalSourceDiagnostic=IsValid(Rock)?Rock->SourceReadinessDiagnosticForTest():TEXT("no Rock item");
                    AddInfo(FString::Printf(TEXT("P5_EXTENDED_BOUNDARY_AUTHORITY_TERMINAL exact-rock=%d rock-ready=%d room-sources-ready=%d certificate=%d certificate-exact-issuance=%d certificate-current-mass=%d boundary-attempted=%d owner-slot=%d published=%d bound-rock=%d captured-owner-slot=%d authority-ran=%d authority-accepted=%d authority-failure=%s identity={%s} source-diagnostic={%s}"),
                        TerminalIdentity,TerminalRockReady,TerminalSourcesReady,TerminalCertificatePresent,
                        TerminalCertificateIssuedForExactRoomAndItem,TerminalCertificateHasCurrentMassProperties,
                        TerminalAttempted,TerminalOwnerSlot,TerminalPublished,TerminalBound,TerminalCapturedOwnerSlot,
                        Ran,Accepted,*Failure,*RockIdentityDiagnostic(Rock),*TerminalSourceDiagnostic));
                    if(!TerminalIdentity)
                        AddError(FString::Printf(TEXT("P5 terminal identity predicate failed: %s"),*RockIdentityDiagnostic(Rock)));
                    if(!TerminalRockReady)
                        AddError(FString::Printf(TEXT("P5 terminal source predicate failed: Rock is not source-ready; diagnostic=%s"),*TerminalSourceDiagnostic));
                    if(!TerminalSourcesReady) AddError(TEXT("P5 terminal source predicate failed: room sources are not ready"));
                    if(!TerminalCertificatePresent || !TerminalCertificateIssuedForExactRoomAndItem || !TerminalCertificateHasCurrentMassProperties)
                        AddError(TEXT("P5 terminal source predicate failed: Rock certificate is missing, not issued for the exact Room and Rock, or has stale mass properties"));
                    if(!TerminalAttempted || !TerminalOwnerSlot || !TerminalPublished || !TerminalBound || !TerminalCapturedOwnerSlot)
                        AddError(TEXT("P5 terminal boundary predicate failed: published boundary is not currently owner-bound to the exact Rock and captured lifecycle slot"));
                    Result=TerminalIdentity && TerminalRockReady && TerminalSourcesReady &&
                        TerminalCertificatePresent && TerminalCertificateIssuedForExactRoomAndItem &&
                        TerminalCertificateHasCurrentMassProperties && TerminalAttempted && TerminalOwnerSlot &&
                        TerminalPublished && TerminalBound && TerminalCapturedOwnerSlot && Authority;
                }
            }
        }
    }

    TWeakObjectPtr<ARunePhysicsTestRoom> RoomWeak=Room;
    Room=nullptr;
    const bool WorldTeardownRequested=World.IsValid();
    if(WorldTeardownRequested) World->DestroyWorld(false);
    const bool RoomInvalidated=!RoomWeak.IsValid();
    const bool WorldObjectValidAfterTeardown=World.IsValid();
    if(!RoomInvalidated)
    {
        AddError(TEXT("P5 cleanup failed: room remained valid after world teardown"));
        Result=false;
    }

    for(int32 Turn=0;Turn<RuneRoomGeneratedLifecycle::Capacity+2 && Lifecycle.ClockStopped();++Turn) Lifecycle.Advance();
    const uint64 TerminalEpoch=Lifecycle.Epoch();
    const RuneRoomGeneratedLifecycle::EPhase TerminalState=Lifecycle.State();
    const int32 TerminalOccupied=Lifecycle.Occupied();
    const bool CapturedBoundaryOwnerReleased=P5BoundaryOwnerSlot!=INDEX_NONE && P5BoundaryOwner &&
        Lifecycle.Get(P5BoundaryOwnerSlot)!=P5BoundaryOwner;
    AddInfo(FString::Printf(TEXT("P5_BOUNDARY_OWNER_CLEANUP captured-slot=%d released=%d"),
        P5BoundaryOwnerSlot,CapturedBoundaryOwnerReleased?1:0));
    if(P5BoundaryOwnerSlot!=INDEX_NONE && !CapturedBoundaryOwnerReleased)
    {
        AddError(TEXT("P5 boundary owner cleanup failed: captured published-owner slot remains occupied after world teardown"));
        Result=false;
    }

    if(RockMeshLoadHandle.IsValid()) RockMeshLoadHandle->ReleaseHandle();
    RockMeshLoadHandle.Reset();
    const bool HandleReset=!RockMeshLoadHandle.IsValid();
    RockProbe->Set(PreviousRockProbe,ECVF_SetByCode);
    const int32 EffectiveRockProbe=RockProbe->GetInt();
    const bool CVarRestored=EffectiveRockProbe==PreviousRockProbe;

    const bool CleanupPass=WorldTeardownRequested && RoomInvalidated && HandleReset && CVarRestored;
    AddInfo(FString::Printf(TEXT("P5_CLEANUP cleanup-pass=%d world-teardown-requested=%d room-invalidated=%d handle-reset=%d cvar-restored=%d captured-boundary-owner-released=%d predicate=WorldTeardownRequested&&RoomInvalidated&&HandleReset&&CVarRestored world-object-valid-after-teardown=%d cvar-effective=%d cvar-saved=%d lifecycle-phase=%d lifecycle-epoch=%llu lifecycle-occupied=%d baseline-phase=%d baseline-epoch=%llu baseline-occupied=%d"),
        CleanupPass?1:0,WorldTeardownRequested?1:0,RoomInvalidated?1:0,
        HandleReset?1:0,CVarRestored?1:0,CapturedBoundaryOwnerReleased?1:0,WorldObjectValidAfterTeardown?1:0,
        EffectiveRockProbe,PreviousRockProbe,int32(TerminalState),
        static_cast<unsigned long long>(TerminalEpoch),TerminalOccupied,int32(InitialState),
        static_cast<unsigned long long>(InitialEpoch),InitialOccupied));
    if(!HandleReset)
    {
        AddError(TEXT("P5 cleanup failed: streamable handle was not reset"));
        Result=false;
    }
    if(!CVarRestored)
    {
        AddError(FString::Printf(TEXT("P5 cleanup failed: effective RockProbe=%d, saved value=%d"),EffectiveRockProbe,PreviousRockProbe));
        Result=false;
    }
    if(!CleanupPass) Result=false;
    return Result;
}

#endif
