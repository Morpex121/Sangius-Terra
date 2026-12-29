#include "RuneFieldChaos.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
// Dedicated transient worlds: no map mutation, casts, capture or asset authoring.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFieldChaosScene,
 "Game.Runes.FieldChaos.SceneMatrix",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneFieldChaosScene::RunTest(const FString&)
{
 UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
 if (!TestNotNull(TEXT("engine fixture mesh"),Cube)) return false;
 // Independent continuous ODE oracle: RK4, SI, no production force/step helpers.
 // This fixture stays below the window (r < 4 m), so softened law alone applies.
 auto Reference=[](FVector& X,FVector& V,double Duration,bool Active) {
  const int32 Steps=FMath::CeilToInt(Duration/0.00001);
  if (!Steps) return;
  const double H=Duration/Steps;
  auto A=[Active](const FVector& P) { return Active ? P*(-1.0/FMath::Pow(P.SizeSquared()+.04,1.5)) : FVector::ZeroVector; };
  for (int32 I=0;I<Steps;++I) {
   const FVector K1X=V,K1V=A(X);
   const FVector K2X=V+K1V*(H/2),K2V=A(X+K1X*(H/2));
   const FVector K3X=V+K2V*(H/2),K3V=A(X+K2X*(H/2));
   const FVector K4X=V+K3V*H,K4V=A(X+K3X*H);
   X+=(K1X+2*K2X+2*K3X+K4X)*(H/6);
   V+=(K1V+2*K2V+2*K3V+K4V)*(H/6);
  }
 };
 double PreviousPositionError[3]={},PreviousVelocityError[3]={},PreviousWorkError[3]={};
 for (int32 N : {1,8,32}) for (int32 Hz : {30,60,120})
 {
  UWorld::InitializationValues IV;
  IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
   .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
  UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&IV);
  if (!TestNotNull(TEXT("fixture world"),World)) return false;
  FPhysScene_Chaos* Scene=World->GetPhysicsScene();
  if (!TestNotNull(TEXT("real Chaos scene"),Scene)) { World->DestroyWorld(false); return false; }
  // Translate the fixture to exercise world-origin support torque.
  const FVector CenterCm(70,-40,30);
  const FVector CenterM=CenterCm*.01;
  TArray<UStaticMeshComponent*> Bodies;
  for (int32 I=0;I<N;++I)
  {
   AActor* Actor=World->SpawnActor<AActor>();
   auto* Body=NewObject<UStaticMeshComponent>(Actor);
   Actor->SetRootComponent(Body);
   Body->SetStaticMesh(Cube);
   Body->SetWorldScale3D(FVector(.01));
   // Same radius and tangential speed; separated in angle to avoid contacts.
   const double Angle=2*PI*I/N;
   Body->SetWorldLocation(CenterCm+FVector(200*FMath::Cos(Angle),200*FMath::Sin(Angle),0));
   Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
   Body->SetEnableGravity(false);
   Body->SetLinearDamping(0); Body->SetAngularDamping(0);
   Body->RegisterComponent();
   Body->SetSimulatePhysics(true);
   Body->SetMassOverrideInKg(NAME_None,I+1,true);
   Body->SetPhysicsLinearVelocity(FVector(-20*FMath::Sin(Angle),20*FMath::Cos(Angle),0));
   Bodies.Add(Body);
  }
  const double Dt=1.0/Hz;
  const FVector Gravity=FVector::ZeroVector;
  auto Step=[&]() {
   Scene->SetUpForFrame(&Gravity,Dt,0,1,Dt,1,false);
   Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame();
  };
  Step(); // Publish registered proxies before candidate admission.
  {
   RuneFieldChaos::FController Controller(*Scene);
   FString Error;
   const RuneFieldSI::FProfile Profile{1,.2,4,5};
   if (TestTrue(TEXT("admit supported bodies"),Controller.Start(Profile,CenterCm,.205,Bodies,Error)))
   {
    // Refused admissions must leave the accepted generation intact.
    TArray<UStaticMeshComponent*> Duplicate{Bodies[0],Bodies[0]};
    TestFalse(TEXT("duplicate runtime refusal"),Controller.Start(Profile,CenterCm,1,Duplicate,Error));
    TestEqual(TEXT("duplicate reason"),Error,FString(TEXT("DuplicateBody")));
    TArray<UStaticMeshComponent*> OverBudget; OverBudget.Init(Bodies[0],33);
    TestFalse(TEXT("bounded runtime admission"),Controller.Start(Profile,CenterCm,1,OverBudget,Error));
    TestEqual(TEXT("budget reason"),Error,FString(TEXT("InvalidFieldOrCandidateBudget")));
    TArray<UStaticMeshComponent*> Missing{nullptr};
    TestFalse(TEXT("null runtime refusal"),Controller.Start(Profile,CenterCm,1,Missing,Error));
    TestEqual(TEXT("unsupported reason"),Error,FString(TEXT("UnsupportedBody")));
    TestFalse(TEXT("outside runtime refusal"),Controller.Start(Profile,FVector(10000,0,0),1,Bodies,Error));
    TestEqual(TEXT("radius reason"),Error,FString(TEXT("OutsideAdmissionRadius")));
    // Unsupported candidates are isolated from accepted bodies: refusal must not
    // replace the already queued generation or mutate its trajectory.
    AActor* RejectedActor=World->SpawnActor<AActor>();
    auto* Rejected=NewObject<UStaticMeshComponent>(RejectedActor);
    RejectedActor->SetRootComponent(Rejected);
    Rejected->SetStaticMesh(Cube);
    Rejected->SetWorldLocation(FVector(0,0,300));
    Rejected->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    Rejected->SetEnableGravity(false);
    Rejected->RegisterComponent();
    TArray<UStaticMeshComponent*> Unsupported{Rejected};
    TestFalse(TEXT("non-simulated runtime refusal"),Controller.Start(Profile,CenterCm,1,Unsupported,Error));
    TestEqual(TEXT("non-simulated reason"),Error,FString(TEXT("UnsupportedBody")));
    // Keep simulation on while attached, so the attach-parent predicate is
    // exercised independently of the non-simulated predicate above.
    Rejected->SetSimulatePhysics(true);
    Rejected->AttachToComponent(Bodies[0],FAttachmentTransformRules::KeepWorldTransform);
    TestNotNull(TEXT("attached fixture parent"),Rejected->GetAttachParent());
    TestTrue(TEXT("attached fixture simulated"),Rejected->IsSimulatingPhysics());
    TestFalse(TEXT("attached runtime refusal"),Controller.Start(Profile,CenterCm,1,Unsupported,Error));
    TestEqual(TEXT("attached reason"),Error,FString(TEXT("UnsupportedBody")));
    Rejected->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    Rejected->UnregisterComponent();
    // Dedicated welded pair, never weld onto the accepted trajectory fixtures.
    AActor* WeldActor=World->SpawnActor<AActor>();
    auto* WeldParent=NewObject<UStaticMeshComponent>(WeldActor);
    WeldActor->SetRootComponent(WeldParent);
    WeldParent->SetStaticMesh(Cube);
    WeldParent->SetWorldLocation(CenterCm+FVector(0,0,100));
    WeldParent->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    WeldParent->SetEnableGravity(false);
    WeldParent->RegisterComponent(); WeldParent->SetSimulatePhysics(true);
    auto* WeldChild=NewObject<UStaticMeshComponent>(WeldActor);
    WeldChild->SetStaticMesh(Cube);
    WeldChild->SetWorldLocation(CenterCm+FVector(0,0,200));
    WeldChild->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    WeldChild->SetEnableGravity(false);
    WeldChild->RegisterComponent(); WeldChild->SetSimulatePhysics(true);
    WeldChild->WeldTo(WeldParent);
    FBodyInstance* ChildInstance=WeldChild->GetBodyInstance(NAME_None,false);
    TestTrue(TEXT("welded fixture actual weld parent"),ChildInstance && ChildInstance->WeldParent!=nullptr);
    TArray<UStaticMeshComponent*> Welded{WeldChild};
    TestFalse(TEXT("welded runtime refusal"),Controller.Start(Profile,CenterCm,1,Welded,Error));
    TestEqual(TEXT("welded reason"),Error,FString(TEXT("UnsupportedBody")));
    // Root has no WeldParent: reject its compound shape map separately.
    FBodyInstance* RootInstance=WeldParent->GetBodyInstance(NAME_None,false);
    TestTrue(TEXT("compound root has no weld parent"),RootInstance && !RootInstance->WeldParent);
    TestTrue(TEXT("compound root has welded shapes"),RootInstance && RootInstance->GetCurrentWeldInfo() && RootInstance->GetCurrentWeldInfo()->Num()>0);
    TestNull(TEXT("compound root unattached"),WeldParent->GetAttachParent());
    TestTrue(TEXT("compound root simulated"),WeldParent->IsSimulatingPhysics());
    TArray<UStaticMeshComponent*> Compound{WeldParent};
    TestFalse(TEXT("compound root runtime refusal"),Controller.Start(Profile,CenterCm,1,Compound,Error));
    TestEqual(TEXT("compound root reason"),Error,FString(TEXT("UnsupportedBody")));
    WeldChild->UnWeldFromParent();
    WeldChild->UnregisterComponent(); WeldParent->UnregisterComponent();
    // A fully valid body in another scene must not enter this controller.
    UWorld* OtherWorld=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&IV);
    if (TestNotNull(TEXT("wrong-world fixture"),OtherWorld)) {
     AActor* OtherActor=OtherWorld->SpawnActor<AActor>();
     auto* Other=NewObject<UStaticMeshComponent>(OtherActor);
     OtherActor->SetRootComponent(Other); Other->SetStaticMesh(Cube);
     Other->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
     Other->RegisterComponent(); Other->SetSimulatePhysics(true);
     TestTrue(TEXT("wrong-world fixture simulated"),Other->IsSimulatingPhysics());
     TArray<UStaticMeshComponent*> Foreign{Other};
     TestFalse(TEXT("wrong-world runtime refusal"),Controller.Start(Profile,CenterCm,1,Foreign,Error));
     TestEqual(TEXT("wrong-world reason"),Error,FString(TEXT("UnsupportedBody")));
     OtherWorld->DestroyWorld(false);
    }
    uint64 Count=0; double Time=0; double MaxResidual=0;
    FVector Reaction=FVector::ZeroVector, AngularReaction=FVector::ZeroVector;
    double MaxTorqueResidual=0;
    TArray<FVector> InitialV, ReferenceX, ReferenceV;
    for (auto* Body:Bodies) InitialV.Add(Body->GetPhysicsLinearVelocity()*.01);
    for (auto* Body:Bodies) {
     FVector X=(Body->GetComponentLocation()-CenterCm)*.01,V=Body->GetPhysicsLinearVelocity()*.01;
     Reference(X,V,.205,true); Reference(X,V,.5-.205,false);
     ReferenceX.Add(X+CenterM); ReferenceV.Add(V);
    }
    RuneFieldStepSI::FLedger FinalLedger;
    bool SawPartialExpiry=false;
    unsigned TerminalCount=0;
    RuneFieldStepSI::FLedger TerminalLedger;
    bool FirstOutput=true;
    for (int32 K=0;K<Hz/2;++K)
    {
     Step(); RuneFieldChaos::FOutput Out;
     while (Controller.Pop(Out))
     {
      TestTrue(TEXT("valid step and ledger"),Out.bValid && Out.bLedgerValid);
      TestTrue(TEXT("actual dt positive finite"),FMath::IsFinite(Out.ActualDtS)&&Out.ActualDtS>0);
      TestTrue(TEXT("callback sequence monotone"),Out.CallbackCount>Count);
      if (FirstOutput)
      {
       TestEqual(TEXT("all candidates sampled"),Out.Step.Count,static_cast<unsigned>(N));
       for (int32 I=0;I<N;++I)
       {
        const FVector R=(Bodies[I]->GetComponentLocation()-CenterCm)*.01;
        // Independent softened-law magnitude, no production math helper.
        const double Expected=2/FMath::Pow(4+.04,1.5);
        const auto F=Out.Step.ForceN[I];
        const FVector A(F.X/(I+1),F.Y/(I+1),F.Z/(I+1));
        TestTrue(TEXT("mass-independent acceleration magnitude"),FMath::Abs(A.Size()-Expected)<2e-5);
        TestTrue(TEXT("acceleration directed inward"),FVector::DotProduct(A,R)<0);
       }
       FirstOutput=false;
      }
      const auto J=Out.Step.SupportImpulseKgMPerS;
      Reaction+=FVector(J.X,J.Y,J.Z);
      const auto Torque=Out.Step.SupportAngularImpulseKgM2PerS;
      const FVector AngularImpulse(Torque.X,Torque.Y,Torque.Z);
      AngularReaction+=AngularImpulse;
      // Independent support torque oracle in SI, about world origin.
      const double TorqueResidual=(AngularImpulse-FVector::CrossProduct(CenterM,FVector(J.X,J.Y,J.Z))).Size();
      MaxTorqueResidual=FMath::Max(MaxTorqueResidual,TorqueResidual);
      TestTrue(TEXT("translated center reaction torque"),TorqueResidual<1e-12+AngularImpulse.Size()*1e-12);
      FinalLedger=Out.Ledger;
      if (Out.bTerminal) {
       ++TerminalCount; TerminalLedger=Out.Ledger;
       TestEqual(TEXT("terminal belongs to accepted generation"),Out.Generation,uint64(1));
       // This Pop occurs immediately after the last force step. No subsequent
       // callback is allowed to supply the missing final endpoint.
       TestTrue(TEXT("terminal on expiry step, not next callback"),K==FMath::CeilToInt(.205/Dt)-1);
       TestTrue(TEXT("terminal ledger closed immediately"),FMath::Abs(Out.Ledger.SwitchingWorkJ-Out.Ledger.PathWorkJ)<1e-10+1e-10*FMath::Abs(Out.Ledger.PathWorkJ));
       AddInfo(FString::Printf(TEXT("Terminal N=%d Hz=%d callback=%llu time_s=%.12g path_J=%.12g"),N,Hz,Out.CallbackCount,(K+1)*Dt,Out.Ledger.PathWorkJ));
      }
      if (Out.Step.AppliedDtS>0 && Out.Step.AppliedDtS<Out.ActualDtS*.99) SawPartialExpiry=true;
      Count=Out.CallbackCount; Time+=Out.ActualDtS;
      MaxResidual=FMath::Max(MaxResidual,FMath::Abs(Out.Ledger.PathWorkJ-Out.Ledger.SampledForceWorkJ));
     }
    }
    TestTrue(TEXT("callbacks executed"),Count>0);
    TestEqual(TEXT("one expiry receipt only"),TerminalCount,1u);
    TestTrue(TEXT("post-expiry callbacks cannot change closed path ledger"),FinalLedger.PathWorkJ==TerminalLedger.PathWorkJ);
    TestTrue(TEXT("post-expiry callbacks cannot change closed sampled ledger"),FinalLedger.SampledForceWorkJ==TerminalLedger.SampledForceWorkJ);
    TestTrue(TEXT("actual elapsed physics time"),FMath::Abs(Time-.5)<2*Dt);
    for (auto* Body:Bodies)
    {
     TestTrue(TEXT("finite trajectory"),!Body->GetComponentLocation().ContainsNaN());
     TestTrue(TEXT("inward displacement"),(Body->GetComponentLocation()-CenterCm).Size()<200.5);
     TestTrue(TEXT("tangential motion retained"),Body->GetPhysicsLinearVelocity().Size()>10);
    }
    double PositionError=0,VelocityError=0;
    for (int32 I=0;I<N;++I) {
     PositionError=FMath::Max(PositionError,(Bodies[I]->GetComponentLocation()*.01-ReferenceX[I]).Size());
     VelocityError=FMath::Max(VelocityError,(Bodies[I]->GetPhysicsLinearVelocity()*.01-ReferenceV[I]).Size());
    }
    // Absolute + relative allowances, SI. Nonzero analytic tangential velocity;
    // expiry falls inside a step at all rates, exercising fractional final force.
    TestTrue(TEXT("continuous trajectory position tolerance"),PositionError<.002+.001*ReferenceX[0].Size());
    TestTrue(TEXT("continuous trajectory velocity tolerance"),VelocityError<.001+.001*ReferenceV[0].Size());
    const int32 Index=N==1?0:N==8?1:2;
    if (Hz>30) {
     TestTrue(TEXT("position converges with step refinement"),PositionError<PreviousPositionError[Index]*.8+1e-6);
     TestTrue(TEXT("velocity converges with step refinement"),VelocityError<PreviousVelocityError[Index]*.8+1e-6);
    }
    PreviousPositionError[Index]=PositionError; PreviousVelocityError[Index]=VelocityError;
    AddInfo(FString::Printf(TEXT("Oracle N=%d Hz=%d position_error_m=%.12g velocity_error_m_s=%.12g"),N,Hz,PositionError,VelocityError));
    FVector DeltaP=FVector::ZeroVector;
    for (int32 I=0;I<N;++I)
     DeltaP+=(Bodies[I]->GetPhysicsLinearVelocity()*.01-InitialV[I])*(I+1);
    const double ReactionResidual=(Reaction+DeltaP).Size();
    TestTrue(TEXT("reaction balances independently measured body momentum"),ReactionResidual<1e-4+DeltaP.Size()*2e-5);
    TestTrue(TEXT("angular reaction balances center cross measured momentum"),(AngularReaction+FVector::CrossProduct(CenterM,DeltaP)).Size()<1e-4+DeltaP.Size()*2e-5);
    if (N==1) TestTrue(TEXT("nonzero angular reaction exercised"),AngularReaction.Size()>1e-4);
    AddInfo(FString::Printf(TEXT("Reaction N=%d Hz=%d residual_kg_m_s=%.12g torque_oracle_residual_kg_m2_s=%.12g angular_impulse_kg_m2_s=%.12g"),N,Hz,ReactionResidual,MaxTorqueResidual,AngularReaction.Size()));
    AddInfo(FString::Printf(TEXT("Chaos N=%d Hz=%d callbacks=%llu time_s=%.9g max_endpoint_sample_residual_J=%.9g"),N,Hz,Count,Time,MaxResidual));
    // Independent SI energy oracle, no production potential/force helpers.
    // Endpoint work covers the lifetime-weighted final solver step; its
    // difference from kinetic work is a discretization residual, not heat.
    const double TotalMass=N*(N+1)*.5;
    double KineticDelta=0;
    for (int32 I=0;I<N;++I)
     KineticDelta+=.5*(I+1)*((Bodies[I]->GetPhysicsLinearVelocity()*.01).SizeSquared()-InitialV[I].SizeSquared());
    const double WorkError=FMath::Abs(FinalLedger.PathWorkJ-KineticDelta);
    TestTrue(TEXT("partial expiry actually exercised"),SawPartialExpiry);
    TestTrue(TEXT("endpoint work vs measured kinetic energy"),WorkError<1e-6+.001*TotalMass);
    TestTrue(TEXT("sampled work bounded endpoint residual"),MaxResidual<1e-6+.001*TotalMass);
    TestTrue(TEXT("closed switching work equals path work"),FMath::Abs(FinalLedger.SwitchingWorkJ-FinalLedger.PathWorkJ)<1e-10+1e-10*FMath::Abs(FinalLedger.PathWorkJ));
    TestTrue(TEXT("no last-position approximation for live bodies"),FinalLedger.LastPositionClosures==0);
    if (Hz>30) TestTrue(TEXT("work residual converges"),WorkError<PreviousWorkError[Index]*.8+1e-6);
    PreviousWorkError[Index]=WorkError;
    AddInfo(FString::Printf(TEXT("Work N=%d Hz=%d mass_kg=%.9g path_J=%.12g sampled_J=%.12g kinetic_delta_J=%.12g residual_J=%.12g"),N,Hz,TotalMass,FinalLedger.PathWorkJ,FinalLedger.SampledForceWorkJ,KineticDelta,WorkError));
    Controller.Cancel(); Step();
    RuneFieldChaos::FOutput Out;
    while (Controller.Pop(Out)) TestTrue(TEXT("cancel ledger valid"),Out.bLedgerValid);
    // Separate lifecycle after the trajectory measurements.
    for (auto* Body:Bodies) { Body->SetPhysicsLinearVelocity(FVector::ZeroVector); Body->PutAllRigidBodiesToSleep(); }
    Step();
    TestFalse(TEXT("fixture really sleeping"),Bodies[0]->IsAnyRigidBodyAwake());
    TestTrue(TEXT("sleeping admitted"),Controller.Start(Profile,CenterCm,.1,Bodies,Error));
    Step();
    TestTrue(TEXT("field wakes body"),Bodies[0]->IsAnyRigidBodyAwake());
    Step();
    TestTrue(TEXT("woken body accelerated"),Bodies[0]->GetPhysicsLinearVelocity().Size()>0);
    while (Controller.Pop(Out)) TestTrue(TEXT("wake ledger valid"),Out.bValid && Out.bLedgerValid);
    for (auto* Body:Bodies) Body->UnregisterComponent();
    Step(); Step();
    bool SawRemoval=false;
    while (Controller.Pop(Out)) {
     TestTrue(TEXT("unregister valid"),Out.bValid && Out.bLedgerValid);
     if (Out.Step.Count==0) SawRemoval=true;
    }
    TestTrue(TEXT("removed objects excluded"),SawRemoval);
    Controller.Cancel(); Step();
    while (Controller.Pop(Out)) TestTrue(TEXT("removed cancel valid"),Out.bLedgerValid);
   }
  } // Controller unregisters its callback BEFORE world/scene destruction.
  Step();
  World->DestroyWorld(false);
 }
 return !HasAnyErrors();
}

// Force admission is independent of absorption eligibility. A supported DOF
// joint remains in the solver and may resist the applied field force.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFieldConnectedForce,
 "Game.Runes.FieldChaos.ConnectedForce",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneFieldConnectedForce::RunTest(const FString&)
{
 auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
 if (!TestNotNull(TEXT("mesh"),Cube)) return false;
 UWorld::InitializationValues IV;
 IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
  .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
 auto* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&IV);
 if (!TestNotNull(TEXT("world"),World)) return false;
 auto* Scene=World->GetPhysicsScene();
 auto* Actor=World->SpawnActor<AActor>();
 auto* Body=NewObject<UStaticMeshComponent>(Actor);
 Actor->SetRootComponent(Body); Body->SetStaticMesh(Cube);
 Body->SetWorldScale3D(FVector(.1)); Body->SetWorldLocation(FVector(0,0,200));
 Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly); Body->SetEnableGravity(false);
 Body->SetLinearDamping(0); Body->RegisterComponent(); Body->SetSimulatePhysics(true);
 Body->SetMassOverrideInKg(NAME_None,2,true);
 auto* Instance=Body->GetBodyInstance(NAME_None,false);
 Instance->SetDOFLock(EDOFMode::XYPlane);
 TestNotNull(TEXT("actual world DOF joint"),Instance->DOFConstraint);
 const FVector Gravity=FVector::ZeroVector;
 auto Step=[&]() { Scene->SetUpForFrame(&Gravity,1./60,0,1,1./60,1,false);
  Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame(); };
 Step();
 {
  RuneFieldChaos::FController Controller(*Scene); FString Error;
  TArray<UStaticMeshComponent*> Bodies{Body};
  TestTrue(TEXT("connected rigid admitted for force"),Controller.Start({1,.2,4,5},FVector::ZeroVector,.1,Bodies,Error));
  bool SawForce=false;
  for (int K=0;K<8;++K) {
   Step(); RuneFieldChaos::FOutput Out;
   while (Controller.Pop(Out)) {
    TestTrue(TEXT("connected force ledger valid"),Out.bValid && Out.bLedgerValid);
    if (Out.Step.Count && Out.Step.ForceN[0].Z<0) {
     SawForce=true;
     const double Expected=-4/FMath::Pow(4.04,1.5);
     TestTrue(TEXT("joint does not suppress prescribed force N"),FMath::Abs(Out.Step.ForceN[0].Z-Expected)<1e-4);
    }
   }
  }
  TestTrue(TEXT("force actually submitted"),SawForce);
  TestTrue(TEXT("joint resists normal displacement cm"),FMath::Abs(Body->GetComponentLocation().Z-200)<.01);
  TestNotNull(TEXT("force must not sever joint"),Instance->DOFConstraint);
  TestTrue(TEXT("source survives force"),IsValid(Actor) && Body->IsSimulatingPhysics());
  Controller.Cancel(); Step();
 }
 Instance->SetDOFLock(EDOFMode::None);
 World->DestroyWorld(false);
 return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFieldOwnershipRevocation,
 "Game.Runes.FieldChaos.OwnershipRevocation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneFieldOwnershipRevocation::RunTest(const FString&)
{
 auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
 if (!TestNotNull(TEXT("mesh"),Cube)) return false;
 UWorld::InitializationValues IV;
 IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
  .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
 auto* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&IV);
 if (!TestNotNull(TEXT("world"),World)) return false;
 auto* Scene=World->GetPhysicsScene();
 auto* Actor=World->SpawnActor<AActor>();
 auto* Body=NewObject<UStaticMeshComponent>(Actor);
 Actor->SetRootComponent(Body); Body->SetStaticMesh(Cube);
 Body->SetWorldScale3D(FVector(.1)); Body->SetWorldLocation(FVector(0,0,200));
 Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly); Body->SetEnableGravity(false);
 Body->SetLinearDamping(0); Body->RegisterComponent(); Body->SetSimulatePhysics(true);
 Body->SetMassOverrideInKg(NAME_None,2,true);
 const FVector Gravity=FVector::ZeroVector;
 auto Step=[&]() { Scene->SetUpForFrame(&Gravity,1./60,0,1,1./60,1,false);
  Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame(); };
 Step();
 {
  RuneFieldChaos::FController Controller(*Scene); FString Error;
  TArray<UStaticMeshComponent*> Bodies{Body};
  TestTrue(TEXT("connected rigid admitted for force"),Controller.Start({1,.2,4,5},FVector::ZeroVector,.1,Bodies,Error));
  Step(); RuneFieldChaos::FOutput Out;
  bool SawInitial=false;
  while (Controller.Pop(Out)) { SawInitial|=Out.Step.Count==1; TestTrue(TEXT("initial ledger valid"),Out.bLedgerValid); }
  TestTrue(TEXT("non-player initially accelerated"),SawInitial);
  auto* Player=World->SpawnActor<APlayerController>();
  Actor->SetOwner(Player);
  // Same notification as normal world tick, without ticking unrelated actors.
  FWorldDelegates::OnWorldPreActorTick.Broadcast(World,LEVELTICK_All,1.f/60);
  Step();
  bool SawRevoked=false;
  while (Controller.Pop(Out)) {
   TestTrue(TEXT("revocation closes ledger without invalidation"),Out.bValid && Out.bLedgerValid);
   SawRevoked|=Out.Step.Count==0;
  }
  TestTrue(TEXT("active player-owned body removed before force"),SawRevoked);
  Actor->SetOwner(nullptr); Controller.RefreshOwnership(); Step();
  while (Controller.Pop(Out)) TestEqual(TEXT("no automatic readmission"),Out.Step.Count,0u);
  TestTrue(TEXT("revocation preserves source"),IsValid(Actor) && Body->IsSimulatingPhysics());
  Controller.Cancel(); Step();
  // Re-use the source across fresh generations; revocation is generation-local.
  auto* Middle=World->SpawnActor<AActor>();
  auto* Pawn=World->SpawnActor<APawn>();
  for (int32 Mode=0;Mode<2;++Mode) {
   Actor->SetOwner(Middle); Middle->SetOwner(Mode==0 ? nullptr : Pawn);
   TestTrue(TEXT("new generation accepts unowned chain"),Controller.Start({1,.2,4,5},FVector::ZeroVector,.1,Bodies,Error));
   Step(); bool SawAdmitted=false;
   while (Controller.Pop(Out)) { SawAdmitted|=Out.Step.Count==1; TestTrue(TEXT("new generation ledger valid"),Out.bValid && Out.bLedgerValid); }
   TestTrue(TEXT("fresh generation clears sticky mask"),SawAdmitted);
   FWorldDelegates::OnWorldPreActorTick.Broadcast(World,LEVELTICK_All,1.f/60);
   // Ownership mutation occurs AFTER pre-actor refresh. Explicit refresh is
   // required before the synchronous solver step; do not claim interception.
   if (Mode==0) Middle->SetOwner(Player);
   else { Player->Possess(Pawn); TestTrue(TEXT("fixture pawn player possessed"),Pawn->GetController()==Player); }
   Controller.RefreshOwnership(); Step();
   bool SawEmpty=false;
   while (Controller.Pop(Out)) {
    TestTrue(TEXT("transitive or possession removal ledger valid"),Out.bValid && Out.bLedgerValid);
    TestEqual(TEXT("no player force after explicit refresh"),Out.Step.Count,0u);
    SawEmpty=true;
   }
   TestTrue(TEXT("revocation output observed"),SawEmpty);
   if (Mode==0) Middle->SetOwner(nullptr); else Player->UnPossess();
   Controller.RefreshOwnership(); Step();
   while (Controller.Pop(Out)) TestEqual(TEXT("transitive revocation remains sticky"),Out.Step.Count,0u);
   TestTrue(TEXT("external ownership endpoint survives"),IsValid(Middle) && IsValid(Pawn) && IsValid(Player));
   TestTrue(TEXT("source physics preserved"),IsValid(Actor) && Body->IsSimulatingPhysics());
   Controller.Cancel(); Step();
  }
  Actor->SetOwner(nullptr);
 }
 World->DestroyWorld(false);
 return !HasAnyErrors();
}
#endif
