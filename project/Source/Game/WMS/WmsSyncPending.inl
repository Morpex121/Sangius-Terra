IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSyncPending,"WMS.Sync.Pending",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraSyncPending::RunTest(const FString&)
{
    using namespace Wms01C;
    const auto Zone=MakeZone(TEXT("QueuedZone"));
    FScopedWmsConfig Configuration(MakeRoot(TEXT("Queued")),MakeWorld(TEXT("QueuedWorld")));
    WmsSyncFixture::FMovingFixture Fixture(TEXT("SyncQueued"));
    auto* W=Fixture.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(Fixture,Zone,S,*this);
    if(!Mode || !WaitUntil(W,Mode,S,[&](){return S->GetTestOutstanding()==0;})) return false;
    auto* A=FindBody(W,TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("queue source"),A)) return false;
    auto* P=Cast<UPrimitiveComponent>(A->GetRootComponent());
    if (!TestTrue(TEXT("dynamic root"),P && P->IsSimulatingPhysics())) return false;
    const FVector Origin(22000.,0.,5000.);
    A->SetActorLocation(Origin,false,nullptr,ETeleportType::TeleportPhysics);
    struct FDelivery { int32 Calls=0; bool Admitted=false; bool Closed=false; };
    const auto Result=MakeShared<FDelivery>();
    W->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(P,[P,Result]()
    {
        ++Result->Calls;
        auto* Owner=UWmsCopperRuntimeSubsystem::Get(P->GetWorld());
        Result->Closed=Owner && Owner->IsClosePending() && Owner->IsHandoffPausedWithLease();
        FWmsWriteScope Ticket(P->GetOwner());
        Result->Admitted=Ticket.Allowed();
        // Negative control only: exercise a real engine API bypassing the application barrier.
        if (Result->Closed && !Result->Admitted) P->AddImpulse(FVector(37.,0.,0.),NAME_None,true);
    }));
    S->SetTestPauseHandoffBeforeDetach(true);
    if(!TestTrue(TEXT("pre-proxy close submitted"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("verified before delivery"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
    TestEqual(TEXT("delivery still queued"),Result->Calls,0);
    const auto Revision=S->GetRevision();
    ++GFrameCounter;
    W->GetTimerManager().Tick(1.f/60.f);
    TestTrue(TEXT("admission rejected before proxy"),Result->Calls==1 && Result->Closed && !Result->Admitted);
    S->SetTestPauseHandoffBeforeDetach(false);
    if(!TestTrue(TEXT("deny and drain"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && !S->GetTestOutstanding();}))) return false;
    TestEqual(TEXT("external input refusal"),S->GetLastError(),FString(TEXT("EVICTION_REFUSED_LIVE_CAPTURE:CHAOS_INPUT_PENDING")));
    if(!TestTrue(TEXT("queued mutation retained"),S->IsSessionHeld() && S->IsAuthorityActive() && S->GetRevision()==Revision &&
        W->GetSubsystem<UZoneStateSubsystem>()->IsSnapshotApplied(Zone) && FindBody(W,TEXT("TT5_Copper"))==A)) return false;
    for(int32 N=0;N<3;++N) {++GFrameCounter; W->Tick(LEVELTICK_All,1.f/60.f);}
    TestTrue(TEXT("delivered exactly once"),Result->Calls==1 && A->GetActorLocation().X>Origin.X+0.1 &&
        P->GetPhysicsLinearVelocity().X>0 && P->GetPhysicsLinearVelocity().Z<0);
    if(!TestTrue(TEXT("retry admitted"),S->RequestManagedClose(W)) ||
       !TestTrue(TEXT("retry retired"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
    TestTrue(TEXT("retry advanced revision"),S->GetRevision()==Revision+1 && CountAllCopperActors(W)==0 && !S->IsSessionHeld());
    return true;
}
