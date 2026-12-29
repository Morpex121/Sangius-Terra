IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraGroupLifecycle,"WMS.Continuation.CutGroup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraGroupLifecycle::RunTest(const FString&)
{
    using namespace Wms01C;
    const FName Zone=MakeZone(TEXT("GroupZone"));
    const auto Store=MakeRoot(TEXT("CutGroup"));
    const auto Id=MakeWorld(TEXT("GroupWorld"));
    FScopedWmsConfig Configuration(Store,Id);
    CreatureFightFixture::FWorld Fixture(TEXT("WmsGroup"));
    auto* W=Fixture.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(Fixture,Zone,S,*this);
    if (!Mode || !WaitUntil(W,Mode,S,[&](){return !S->GetTestOutstanding();})) return false;
    auto* Source=FindBody(W,TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("source"),Source)) return false;
    SetNonZeroLiveState(Source);
    auto* ParentRune=Source->FindComponentByClass<URunePhysicsComponent>();
    auto* ParentMatter=Source->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("source material"),ParentMatter)) return false;
    const auto BeforeHistory=ParentMatter->Profile.InternalEnergy_J;
    ParentRune->AddMagicInjectionJ(TEXT("Zero"),0.f);
    ParentRune->AddMagicInjectionJ(TEXT("Cooling"),-17.25f);
    TestTrue(TEXT("history has no thermal side effect"),BeforeHistory==ParentMatter->Profile.InternalEnergy_J);
    TestFalse(TEXT("zero input creates no channel"),ParentRune->GetMagicInjectionJBySource().Contains(TEXT("Zero")));
    const auto SourceLedger=ParentRune->GetMagicInjectionJBySource();
    if (!TestTrue(TEXT("signed history"),SourceLedger.FindRef(TEXT("Cast"))==2500.f &&
        SourceLedger.FindRef(TEXT("Contact"))==125.5f && SourceLedger.FindRef(TEXT("Cooling"))==-17.25f)) return false;
    MaterialLabSliceBody::FSliceCutLedger Cut;
    TArray<AActor*> Pieces;
    if (!TestTrue(TEXT("real copper cut"),SliceRouter::TrySlice(Source,Source->GetActorLocation(),FVector::UpVector,11.f,&Cut,&Pieces)) ||
        !TestTrue(TEXT("initial receipt"),WaitCommit(W,Mode,S,1))) return false;
    const FName Left(TEXT("TT5_Copper.c1.s0")), Right(TEXT("TT5_Copper.c1.s1"));
    AActor* A=FindBody(W,Left);
    AActor* B=FindBody(W,Right);
    if (!TestTrue(TEXT("two sides"),A && B && A!=B)) return false;
    auto* MA=A->FindComponentByClass<UMaterialStateComponent>();
    auto* MB=B->FindComponentByClass<UMaterialStateComponent>();
    if (!TestTrue(TEXT("distinct masses"),MA && MB && MA->GetMassKg()!=MB->GetMassKg())) return false;
    B->SetActorHiddenInGame(true);
    TestFalse(TEXT("missing member refused"),S->RequestCaptureCommit(W,Zone));
    B->SetActorHiddenInGame(false);
    B->Tags.Remove(FName(TEXT("ZBID:TT5_Copper.c1.s1")));
    B->Tags.AddUnique(FName(TEXT("ZBID:TT5_Copper.c1.s0")));
    TestTrue(TEXT("duplicate injected"),ZoneBodyPersistence::FindBodyId(B)==Left);
    TestFalse(TEXT("duplicate refused"),S->RequestCaptureCommit(W,Zone));
    B->Tags.Remove(FName(TEXT("ZBID:TT5_Copper.c1.s0")));
    B->Tags.AddUnique(FName(TEXT("ZBID:TT5_Copper.c1.s1")));
    struct FSample
    {
        FTransform Pose;
        FVector V,Omega,Inertia;
        float M,T,E;
        TMap<FName,float> Ledger;
    };
    TMap<FName,FSample> Expected;
    auto Read=[&](AActor* Body,FSample& Out)
    {
        auto* P=Cast<UPrimitiveComponent>(Body->GetRootComponent());
        auto* M=Body->FindComponentByClass<UMaterialStateComponent>();
        auto* R=Body->FindComponentByClass<URunePhysicsComponent>();
        if(!P || !M || !R || !P->IsSimulatingPhysics()) return false;
        Out={Body->GetActorTransform(),P->GetPhysicsLinearVelocity(),P->GetPhysicsAngularVelocityInRadians(),
             P->GetInertiaTensor(),M->GetMassKg(),M->Profile.Temperature_K,M->Profile.InternalEnergy_J,R->GetMagicInjectionJBySource()};
        return Out.M>0 && Out.E>0 && FMath::IsFinite(Out.T) && !Out.Pose.ContainsNaN();
    };
    MB->ApplyHeatEnergy(MB->GetMassKg()*10000.f);
    TestTrue(TEXT("separate temperatures"),MB->Profile.Temperature_K>MA->Profile.Temperature_K);
    for(auto* Body:Pieces)
    {
        const auto Key=ZoneBodyPersistence::FindBodyId(Body);
        if (!TestTrue(TEXT("unique birth"),!Key.IsNone() && !Expected.Contains(Key))) return false;
        auto* P=CastChecked<UPrimitiveComponent>(Body->GetRootComponent());
        if (Key==Left || Key==Right)
        {
            const double Sign=Key==Left?1.:-1.;
            P->SetPhysicsLinearVelocity(FVector(37.*Sign,5.,-4.));
            P->SetPhysicsAngularVelocityInRadians(FVector(0.,0.,0.4*Sign));
        }
        if (!TestTrue(TEXT("physical member"),Read(Body,Expected.Add(Key)))) return false;
    }
    if (!TestTrue(TEXT("both sides tracked"),Expected.Contains(Left) && Expected.Contains(Right))) return false;
    double LiveMass=0.;
    for (const auto& K:Expected) LiveMass+=K.Value.M;
    for (const auto& Entry:SourceLedger)
    {
        double Sum=0.;
        for (const auto& K:Expected)
        {
            const float* J=K.Value.Ledger.Find(Entry.Key);
            const double Wanted=double(Entry.Value)*K.Value.M/LiveMass;
            if (!TestTrue(TEXT("share on each side and chip"),J && FMath::IsFinite(*J) &&
                FMath::Abs(double(*J)-Wanted)<=1.e-6+1.e-6*FMath::Abs(Wanted))) return false;
            Sum+=*J;
        }
        const float Magnitude=FMath::Abs(Entry.Value);
        TestTrue(TEXT("ledger conserved"),FMath::Abs(Sum-Entry.Value)<=2.*(std::nextafter(Magnitude,INFINITY)-Magnitude));
        AddInfo(FString::Printf(TEXT("CUT_LEDGER source=%s parent=%.9g sum=%.17g mass=%.17g count=%d"),
            *Entry.Key.ToString(),Entry.Value,Sum,LiveMass,Expected.Num()));
    }
    const int32 Cycles=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_GROUP_STRESS"))==TEXT("1")?10:3;
    for(int32 N=0;N<Cycles;++N)
    {
        const int64 Rev=S->GetRevision()+1;
        if(!TestTrue(TEXT("commit complete group"),S->RequestCaptureCommit(W,Zone) && WaitCommit(W,Mode,S,Rev))) return false;
        if(!TestTrue(TEXT("evict verified group"),S->RequestEvict(W) && WaitEvicted(W,Mode,S))) return false;
        TestEqual(TEXT("empty after detach"),CountAllCopperActors(W),0);
        if(!TestTrue(TEXT("restore group"),S->RequestRestore(W) && WaitRestoredActive(W,Mode,S) &&
           WaitUntil(W,Mode,S,[&](){return !S->GetTestOutstanding();}))) return false;
        TestEqual(TEXT("revision unchanged"),S->GetRevision(),Rev);
        TestEqual(TEXT("matched cardinality"),CountAllCopperActors(W),Expected.Num());
        TestNull(TEXT("parent not resurrected"),FindBody(W,TEXT("TT5_Copper")));
        for(const auto& KV:Expected)
        {
            auto* Member=FindBody(W,KV.Key);
            FSample Now;
            if(!TestTrue(TEXT("member restored"),Member && Read(Member,Now))) return false;
            const auto& X=KV.Value;
            const bool Same=Now.Pose.Equals(X.Pose,1.e-6) && Now.V.Equals(X.V,1.e-6) && Now.Omega.Equals(X.Omega,1.e-6) &&
                (Now.Inertia-X.Inertia).Size()<=X.Inertia.Size()*1.e-5 && FMath::Abs(Now.M-X.M)<=X.M*1.e-6 &&
                FMath::Abs(Now.T-X.T)<=1.e-4 && FMath::Abs(Now.E-X.E)<=2.*(std::nextafter(X.E,INFINITY)-X.E) &&
                Now.Ledger.OrderIndependentCompareEqual(X.Ledger);
            if(!TestTrue(FString::Printf(TEXT("cycle=%d ID=%s m=%g T=%g E=%g deltaI=%g"),N,*KV.Key.ToString(),Now.M,Now.T,Now.E,(Now.Inertia-X.Inertia).Size()),Same)) return false;
        }
        AddInfo(FString::Printf(TEXT("CUT_GROUP cycle=%d count=%d revision=%lld"),N+1,Expected.Num(),(long long)Rev));
    }
    if(FPlatformMisc::GetEnvironmentVariable(TEXT("TL_GROUP_BYPASS"))==TEXT("1"))
    {
        bool Injected=false;
        S->SetTestDetachProbe([&](int32 Index)
        {
            if(Index!=1) return;
            auto* Side=FindBody(W,Left);
            if(!Side) Side=FindBody(W,Right);
            if(!Side) return;
            CastChecked<UPrimitiveComponent>(Side->GetRootComponent())->AddImpulse(FVector(0,23.,0),NAME_None,true);
            Injected=true;
        });
        const bool Stopped=S->RequestManagedClose(W) && WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && !S->GetTestOutstanding();});
        S->SetTestDetachProbe({});
        TestTrue(TEXT("partial raw bypass cannot certify"),Stopped && Injected && !S->IsReadyToClose() &&
            S->GetStateName()==TEXT("QUARANTINED") && S->IsSessionHeld() && CountAllCopperActors(W)>0);
        return true;
    }
    bool Called=false,Allowed=false,Cancelled=false;
    S->SetTestDetachProbe([&](int32 Index)
    {
        if(Index!=0)return;
        Called=true;
        auto* Side=FindBody(W,Right);
        if(!Side){Allowed=true;return;}
        FWmsWriteScope Scope(Side);
        Allowed=Scope.Allowed() || S->QueueVelocityChange(Side,FVector(1.,0.,0.)).IsValid();
        Cancelled=S->CancelManagedClose();
    });
    const bool Closed=S->RequestManagedClose(W) && WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();});
    S->SetTestDetachProbe({});
    TestTrue(TEXT("no reentrant writer or late cancellation"),Called && !Allowed && !Cancelled);
    TestTrue(TEXT("whole group detached"),Closed && !S->IsSessionHeld() && CountAllCopperActors(W)==0);
    return true;
}
