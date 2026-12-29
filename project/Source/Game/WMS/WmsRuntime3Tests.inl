#include "Materials/ThermalPropagationSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntime3PairTest,"WMS.Runtime3.PairedAdmission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuntime3PairTest::RunTest(const FString&)
{
    using namespace Wms01C;
    const auto Zone=MakeZone(TEXT("PairZone"));
    FScopedWmsConfig Configuration(MakeRoot(TEXT("Pair")),MakeWorld(TEXT("PairWorld")));
    WmsSyncFixture::FMovingFixture Fixture(TEXT("SyncPair"));
    auto* W=Fixture.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(Fixture,Zone,S,*this);
    if (!Mode || !WaitUntil(W,Mode,S,[&](){return !S->GetTestOutstanding();})) return false;
    auto* A=FindBody(W,TEXT("TT5_Copper"));
    auto* B=TerraSyncSpawnTT5(*W,FVector(22000.,0.,5000.));
    auto* Thermal=W->GetSubsystem<UThermalPropagationSubsystem>();
    if (!TestTrue(TEXT("isolated pair"),A && B && Thermal && ZoneBodyPersistence::FindBodyId(B).IsNone())) return false;
    auto* Cold=A->FindComponentByClass<UMaterialStateComponent>();
    auto* Hot=B->FindComponentByClass<UMaterialStateComponent>();
    if (!TestTrue(TEXT("pair materials"),Cold && Hot)) return false;
    Hot->ApplyHeatEnergy(10000000.f);
    const auto Fence=S->GetProviderFence();
    const float C0=Cold->Profile.InternalEnergy_J, H0=Hot->Profile.InternalEnergy_J;
    if (!TestTrue(TEXT("positive gradient"),Hot->Profile.Temperature_K>Cold->Profile.Temperature_K)) return false;
    S->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("close source"),S->RequestManagedClose(W))) return false;
    Thermal->ApplyPair(Hot,Cold,0.01f,0.05f);
    TestEqual(TEXT("sender not debited"),Hot->Profile.InternalEnergy_J,H0);
    TestEqual(TEXT("receiver unchanged"),Cold->Profile.InternalEnergy_J,C0);
    if (!TestTrue(TEXT("pause with lease"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
    Thermal->ApplyPair(Cold,Hot,0.01f,0.05f);
    TestEqual(TEXT("reverse sender retained"),Hot->Profile.InternalEnergy_J,H0);
    TestEqual(TEXT("reverse receiver retained"),Cold->Profile.InternalEnergy_J,C0);
    TestEqual(TEXT("no partial writes"),S->GetProviderFence(),Fence);
    if (!TestTrue(TEXT("cancel"),S->CancelManagedClose())) return false;
    S->SetTestPauseHandoffBeforeDetach(false);
    if (!TestTrue(TEXT("readmitted"),WaitUntil(W,nullptr,S,[&](){return S->IsAuthorityActive() && !S->GetTestOutstanding();}))) return false;
    Thermal->ApplyPair(Hot,Cold,0.01f,0.05f);
    const float H1=Hot->Profile.InternalEnergy_J, C1=Cold->Profile.InternalEnergy_J;
    TestTrue(TEXT("positive transfer after cancellation"),H1<H0 && C1>C0 && S->GetProviderFence()>Fence);
    TestTrue(TEXT("pair conserved within float rounding"),FMath::Abs((double(H1)-H0)+(double(C1)-C0))<=
        (std::nextafter(H1,INFINITY)-H1)+(std::nextafter(C1,INFINITY)-C1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntime3ReserveTest,"WMS.Runtime3.ReservedImpulse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuntime3ReserveTest::RunTest(const FString&)
{
    using namespace Wms01C;
    const auto Zone=MakeZone(TEXT("QueueZone"));
    FScopedWmsConfig Configuration(MakeRoot(TEXT("Reservation")),MakeWorld(TEXT("ReservationWorld")));
    WmsSyncFixture::FMovingFixture Fixture(TEXT("SyncReservation"));
    auto* W=Fixture.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(Fixture,Zone,S,*this);
    if (!Mode || !WaitUntil(W,Mode,S,[&](){return !S->GetTestOutstanding();})) return false;
    auto* A=FindBody(W,TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("source"),A)) return false;
    auto* P=Cast<UPrimitiveComponent>(A->GetRootComponent());
    if (!TestTrue(TEXT("simulated"),P && P->IsSimulatingPhysics())) return false;
    A->SetActorLocation(FVector(22000.,0.,5000.),false,nullptr,ETeleportType::TeleportPhysics);
    if (!TestTrue(TEXT("initial capture"),S->RequestCaptureCommit(W,Zone)) ||
        !TestTrue(TEXT("durable"),WaitUntil(W,nullptr,S,[&](){return S->GetStateName()==TEXT("DURABLE_VERIFIED");}))) return false;
    const auto Before=S->GetProviderFence();
    const FVector Velocity(37.,0.,0.);
    TestFalse(TEXT("zero delta refused"),S->QueueVelocityChange(A,FVector::ZeroVector).IsValid());
    const auto Stale=S->QueueVelocityChange(A,Velocity);
    if (!TestTrue(TEXT("reserve before identity change"),Stale.IsValid())) return false;
    A->SetActorHiddenInGame(true);
    ++GFrameCounter;
    W->GetTimerManager().Tick(1.f/60.f);
    A->SetActorHiddenInGame(false);
    TestEqual(TEXT("hidden delivery refused"),S->GetLastError(),FString(TEXT("QUEUED_VELOCITY_STALE")));
    TestEqual(TEXT("failed delivery preserves fence"),S->GetProviderFence(),Before);
    TestFalse(TEXT("unresolved delivery blocks close"),S->RequestManagedClose(W));
    TestTrue(TEXT("owner cancels failed delivery"),S->CancelVelocityChange(Stale));
    const auto Cancel=S->QueueVelocityChange(A,-Velocity);
    const auto Live=S->QueueVelocityChange(A,Velocity);
    if (!TestTrue(TEXT("unique tickets"),Cancel.IsValid() && Live.IsValid() && Live!=Cancel)) return false;
    TestTrue(TEXT("cancel once"),S->CancelVelocityChange(Cancel));
    TestFalse(TEXT("cancel cannot replay"),S->CancelVelocityChange(Cancel));
    TestFalse(TEXT("pre proxy eviction blocked"),S->RequestEvict(W));
    TestFalse(TEXT("pre proxy capture blocked"),S->RequestCaptureCommit(W,Zone));
    TestEqual(TEXT("pre proxy capture reason"),S->GetLastError(),FString(TEXT("QUEUED_VELOCITY_PENDING")));
    TestFalse(TEXT("pre proxy close blocked"),S->RequestManagedClose(W));
    ++GFrameCounter;
    W->GetTimerManager().Tick(1.f/60.f);
    TestFalse(TEXT("consumed ticket cannot cancel"),S->CancelVelocityChange(Live));
    TestEqual(TEXT("one delivery"),S->GetProviderFence(),Before+1);
    TestFalse(TEXT("post proxy capture blocked"),S->RequestCaptureCommit(W,Zone));
    TestEqual(TEXT("input pending"),S->GetLastError(),FString(TEXT("CHAOS_INPUT_PENDING")));
    TestFalse(TEXT("post proxy close blocked"),S->RequestManagedClose(W));
    for (int32 N=0;N<3;++N) {++GFrameCounter; W->Tick(LEVELTICK_All,1.f/60.f);}
    const auto Speed=P->GetPhysicsLinearVelocity();
    TestTrue(TEXT("only one impulse, with gravity"),Speed.X>36. && Speed.X<=37. && Speed.Z<0.);
    if (!TestTrue(TEXT("retry close"),S->RequestManagedClose(W))) return false;
    TestFalse(TEXT("closed queue"),S->QueueVelocityChange(A,Velocity).IsValid());
    if (!TestTrue(TEXT("close completed"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
    TestTrue(TEXT("detached once"),S->GetRevision()==2 && CountAllCopperActors(W)==0 && !S->IsSessionHeld());
    return true;
}
