#include "RunePhysicsSceneSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
struct FLinkFixtureBinding final : RunePhysicsSceneIdentity::IBodySourceBinding
{
    RunePhysicsSceneIdentity::FBodyDescriptor Value;
    TWeakObjectPtr<UStaticMeshComponent> Component;
    bool Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out, FString&) const override
    { Out = Value; return true; }
    bool Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& In, FString&) const override
    { return In == Value && Component.IsValid(); }
    bool RevalidateComponent(const UStaticMeshComponent& In,
        const RunePhysicsSceneIdentity::FBodyDescriptor& Desc, FString& Error) const override
    { return Component.Get() == &In && Revalidate(Desc, Error); }
};
struct FLinkFixturePolicy final : RunePhysicsSceneIdentity::ICaptureFieldEligibility
{
    bool Evaluate(const RunePhysicsSceneIdentity::FSourceAuthority&, bool& Eligible, FString&) const override
    { Eligible = true; return true; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneCaptureLinkOwnerTest, "Game.Runes.Capture.LinkOwnerRegistry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneCaptureLinkOwnerTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    URunePhysicsSceneSubsystem* Scene = World->GetSubsystem<URunePhysicsSceneSubsystem>();
    if (!TestNotNull(TEXT("subsystem"), Scene)) { World->DestroyWorld(false); return false; }
    AActor* Actor = World->SpawnActor<AActor>();
    UStaticMeshComponent* A = NewObject<UStaticMeshComponent>(Actor);
    UStaticMeshComponent* B = NewObject<UStaticMeshComponent>(Actor);
    UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Actor);
    UPhysicsConstraintComponent* Joint = NewObject<UPhysicsConstraintComponent>(Actor);
    Joint->SetConstrainedComponents(A, NAME_None, B, NAME_None);
    RunePhysicsSceneIdentity::FSourceAuthority SA, SB;
    FString Error;
    auto Enroll = [&](UStaticMeshComponent* Component, uint64 Id,
        RunePhysicsSceneIdentity::FSourceAuthority& Out)
    {
        auto Binding = MakeShared<FLinkFixtureBinding>();
        Binding->Component = Component;
        Binding->Value = {FGuid::NewGuid(), Id, Id, 0, 1, 1, Id};
        return Scene->Enroll(Binding, Out, Error);
    };
    TestTrue(TEXT("enroll A"), Enroll(A, 1, SA));
    TestTrue(TEXT("enroll B"), Enroll(B, 2, SB));
    TestFalse(TEXT("swapped certificates refused"), Scene->RegisterCaptureLink(1, Joint, SB.Handle, SA.Handle, Error));
    TestTrue(TEXT("register owner"), Scene->RegisterCaptureLink(1, Joint, SA.Handle, SB.Handle, Error));
    TestFalse(TEXT("duplicate owner refused"), Scene->RegisterCaptureLink(2, Joint, SA.Handle, SB.Handle, Error));
    TestTrue(TEXT("field"), Scene->RegisterCaptureField(1, MakeShared<FLinkFixturePolicy>(), Error));
    RunePhysicsSceneIdentity::FCapturePermit Permit;
    RuneCaptureOwnerBridge::FReservation Reservation;
    TestTrue(TEXT("prepare"), Scene->PrepareCapture(SA.Handle, Permit, Error));
    TestTrue(TEXT("reserve"), Scene->ReserveCaptureOwner(Permit, 42, Reservation, Error));
    RunePhysicsSceneIdentity::FCapturePermit OutsidePermit;
    RuneCaptureOwnerBridge::FReservation OutsideReservation;
    TestTrue(TEXT("outside endpoint remains independently eligible"), Scene->PrepareCapture(SB.Handle, OutsidePermit, Error));
    TestFalse(TEXT("opposite endpoint cannot acquire shared joint"),
        Scene->ReserveCaptureOwner(OutsidePermit, 43, OutsideReservation, Error));
    TestEqual(TEXT("boundary conflict diagnostic"), Error, FString(TEXT("CaptureBoundaryLinkReserved")));
    TestEqual(TEXT("failed reserve preserves output"), OutsideReservation.Operation, uint64(0));
    TestTrue(TEXT("first reservation survives conflict"), Scene->IsCaptureOwnerCurrent(Reservation));
    TestTrue(TEXT("release first reservation"), Scene->ReleaseCaptureOwner(Reservation));
    TestTrue(TEXT("outside may reserve after release"),
        Scene->ReserveCaptureOwner(OutsidePermit, 43, OutsideReservation, Error));
    TestFalse(TEXT("reverse direction also excludes shared joint"),
        Scene->ReserveCaptureOwner(Permit, 44, Reservation, Error));
    TestTrue(TEXT("release outside reservation"), Scene->ReleaseCaptureOwner(OutsideReservation));
    TestTrue(TEXT("restore source reservation"), Scene->ReserveCaptureOwner(Permit, 42, Reservation, Error));
    TestFalse(TEXT("reserved mutation refused"), Scene->UnregisterCaptureLink(1, Error));
    TArray<uint64> Links;
    TestTrue(TEXT("validate owner snapshot"), Scene->ValidateCaptureLinks(Reservation, Links, Error));
    TestEqual(TEXT("one link"), Links.Num(), 1);
    RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
    const bool bSnapshotCreated = Scene->SnapshotCaptureLinks(Reservation, Snapshot, Error);
    TestTrue(TEXT("snapshot reserved links"), bSnapshotCreated);
    TestEqual(TEXT("one linear reaction sample"), Snapshot.LastLinearForceUE.Num(), 1);
    TestEqual(TEXT("one angular reaction sample"), Snapshot.LastAngularForceUE.Num(), 1);
    
    TestTrue(TEXT("uninitialized joint linear reaction is zero"), Snapshot.LastLinearForceUE[0].IsZero());
    TestTrue(TEXT("uninitialized joint angular reaction is zero"), Snapshot.LastAngularForceUE[0].IsZero());
    TestTrue(TEXT("unchanged snapshot"), Scene->RevalidateCaptureLinkSnapshot(Snapshot, Error));
    auto MissingReaction = Snapshot;
    MissingReaction.LastLinearForceUE.Reset();
    TestFalse(TEXT("missing linear reaction certificate refused"), Scene->RevalidateCaptureLinkSnapshot(MissingReaction, Error));
    TestEqual(TEXT("missing reaction diagnostic"), Error, FString(TEXT("CaptureLinkSnapshotChanged")));
    MissingReaction = Snapshot;
    MissingReaction.LastAngularForceUE.Reset();
    TestFalse(TEXT("missing angular reaction certificate refused"), Scene->RevalidateCaptureLinkSnapshot(MissingReaction, Error));
    auto LivenessTampered = Snapshot;
    LivenessTampered.LiveJoints[0] = !LivenessTampered.LiveJoints[0];
    TestFalse(TEXT("joint liveness mismatch refused"), Scene->RevalidateCaptureLinkSnapshot(LivenessTampered, Error));
    LivenessTampered.LiveJoints.Reset();
    TestFalse(TEXT("missing liveness certificate refused"), Scene->RevalidateCaptureLinkSnapshot(LivenessTampered, Error));
    auto Tampered = Snapshot;
    Tampered.Links.Reset();
    TestFalse(TEXT("incomplete certificate refused"), Scene->RevalidateCaptureLinkSnapshot(Tampered, Error));
    ++Tampered.Reservation.Generation;
    TestFalse(TEXT("stale certificate refused"), Scene->RevalidateCaptureLinkSnapshot(Tampered, Error));
    TestTrue(TEXT("GT release accepts validated certificate"), Scene->ReleaseCaptureLinksOnGameThread(Snapshot, Error));
    TestTrue(TEXT("release record retained"), Scene->HasReleasedCaptureLinks(Reservation));
    TestTrue(TEXT("duplicate GT release idempotent"), Scene->ReleaseCaptureLinksOnGameThread(Snapshot, Error));
    auto ChangedRetry = Snapshot;
    ChangedRetry.Links.Reset();
    TestFalse(TEXT("completed retry rejects missing links"), Scene->ReleaseCaptureLinksOnGameThread(ChangedRetry, Error));
    TestEqual(TEXT("retry certificate diagnostic"), Error, FString(TEXT("CaptureReleaseRetryCertificateChanged")));
    ChangedRetry = Snapshot;
    ChangedRetry.LastLinearForceUE[0].X += 1.0;
    TestFalse(TEXT("completed retry rejects changed reaction"), Scene->ReleaseCaptureLinksOnGameThread(ChangedRetry, Error));
    TestTrue(TEXT("rejected retry preserves recovery"), Scene->HasReleasedCaptureLinks(Reservation));
    TestTrue(TEXT("original certificate still retries"), Scene->ReleaseCaptureLinksOnGameThread(Snapshot, Error));
    TestFalse(TEXT("irreversible release cannot abort reservation"), Scene->ReleaseCaptureOwner(Reservation));
    auto StaleRelease = Snapshot;
    ++StaleRelease.Reservation.Generation;
    TestFalse(TEXT("stale generation cannot retry release"), Scene->ReleaseCaptureLinksOnGameThread(StaleRelease, Error));
    Joint->SetConstrainedComponents(A, NAME_None, C, NAME_None);
    TestFalse(TEXT("completed release retry detects endpoint mutation"),
        Scene->ReleaseCaptureLinksOnGameThread(Snapshot, Error));
    TestEqual(TEXT("retry endpoint mutation diagnostic"), Error, FString(TEXT("CaptureLinkEndpointsChanged")));
    TestTrue(TEXT("endpoint mutation retains recovery"), Scene->HasReleasedCaptureLinks(Reservation));
    TestFalse(TEXT("snapshot detects endpoint mutation"), Scene->RevalidateCaptureLinkSnapshot(Snapshot, Error));
    TestFalse(TEXT("external endpoint mutation detected"), Scene->ValidateCaptureLinks(Reservation, Links, Error));
    TestEqual(TEXT("failure preserves output"), Links.Num(), 1);
    Joint->SetConstrainedComponents(A, NAME_None, B, NAME_None);
    Joint->MarkAsGarbage();
    TestFalse(TEXT("owner deletion detected"), Scene->ValidateCaptureLinks(Reservation, Links, Error));
    TestFalse(TEXT("completed release retry detects owner deletion"),
        Scene->ReleaseCaptureLinksOnGameThread(Snapshot, Error));
    TestEqual(TEXT("retry owner deletion diagnostic"), Error, FString(TEXT("CaptureLinkOwnerOrEndpointExpired")));
    TestTrue(TEXT("owner deletion retains recovery"), Scene->HasReleasedCaptureLinks(Reservation));
    TestTrue(TEXT("outside endpoint revoke"), Scene->Revoke(SB.Handle, Error));
    TestFalse(TEXT("outside revoke invalidates source reservation"), Scene->IsCaptureOwnerCurrent(Reservation));
    TestTrue(TEXT("release recovery survives endpoint invalidation"), Scene->HasReleasedCaptureLinks(Reservation));
    TestFalse(TEXT("invalidated source still cannot acquire duplicate ownership"),
        Scene->ReserveCaptureOwner(Permit, 99, Reservation, Error));
    TestEqual(TEXT("recovery quarantine diagnostic"), Error, FString(TEXT("CaptureReleaseAwaitingRecovery")));
    UPhysicsConstraintComponent* JointAC = NewObject<UPhysicsConstraintComponent>(Actor);
    UPhysicsConstraintComponent* JointBC = NewObject<UPhysicsConstraintComponent>(Actor);
    JointAC->SetConstrainedComponents(A, NAME_None, C, NAME_None);
    JointBC->SetConstrainedComponents(B, NAME_None, C, NAME_None);
    RunePhysicsSceneIdentity::FSourceAuthority SC, SB2;
    TestTrue(TEXT("enroll C for partial release"), Enroll(C, 3, SC));
    TestTrue(TEXT("reenroll outside B"), Enroll(B, 4, SB2));
    TestTrue(TEXT("register AC"), Scene->RegisterCaptureLink(3, JointAC, SA.Handle, SC.Handle, Error));
    TestTrue(TEXT("register BC"), Scene->RegisterCaptureLink(4, JointBC, SB2.Handle, SC.Handle, Error));
    RunePhysicsSceneIdentity::FCapturePermit PartialPermit;
    RuneCaptureOwnerBridge::FReservation PartialReservation;
    RuneCaptureOwnerBridge::FLinkSnapshot PartialSnapshot;
    TestTrue(TEXT("prepare partial source"), Scene->PrepareCapture(SC.Handle, PartialPermit, Error));
    TestTrue(TEXT("reserve partial source"), Scene->ReserveCaptureOwner(PartialPermit, 100, PartialReservation, Error));
    TestTrue(TEXT("snapshot partial source"), Scene->SnapshotCaptureLinks(PartialReservation, PartialSnapshot, Error));
    TestEqual(TEXT("partial release has two links"), PartialSnapshot.Links.Num(), 2);
    Scene->SetCaptureReleaseFailureAfterForTest(1);
    TestFalse(TEXT("fault between releases fails"), Scene->ReleaseCaptureLinksOnGameThread(PartialSnapshot, Error));
    TestEqual(TEXT("injected failure diagnostic"), Error, FString(TEXT("CaptureReleaseInjectedFailureRecoveryRequired")));
    TestTrue(TEXT("partial release retains recovery"), Scene->HasReleasedCaptureLinks(PartialReservation));
    TestFalse(TEXT("partial release cannot abort"), Scene->ReleaseCaptureOwner(PartialReservation));
    Scene->SetCaptureReleaseFailureAfterForTest(INDEX_NONE);
    TestFalse(TEXT("retry cannot certify incomplete release"), Scene->ReleaseCaptureLinksOnGameThread(PartialSnapshot, Error));
    TestEqual(TEXT("partial retry diagnostic"), Error, FString(TEXT("CaptureReleaseIncompleteRecoveryRequired")));
    TestTrue(TEXT("outside A survives fault"), IsValid(A));
    TestTrue(TEXT("outside B survives fault"), IsValid(B));
    World->DestroyWorld(false);
    return true;
}
#endif
