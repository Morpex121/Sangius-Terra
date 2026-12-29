#include "RuneFieldChaos.h"
#include "Engine/World.h"
#include "RunePlayerBodyExclusion.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"

namespace RuneFieldChaos
{
static RuneAggregateSI::FVector SI(const FVector& V) { return {V.X*.01,V.Y*.01,V.Z*.01}; }
void FCallback::OnPhysicsObjectUnregistered_Internal(Chaos::FConstPhysicsObjectHandle Object)
{
 for (unsigned I=0;I<Active.Count;++I) if (Active.Objects[I]==Object) Active.Objects[I]=nullptr;
 // Consumer input may span several steps: never re-admit a removed object.
 if (const FInput* Input=GetConsumerInput_Internal())
  if (Input->Generation!=Generation) { Generation=Input->Generation; RemainingS=0; }
}
RuneFieldStepSI::FPacket FCallback::ReadPacket() const
{
 RuneFieldStepSI::FPacket Packet;
 Packet.Profile=Active.Profile; Packet.CenterM=SI(Active.CenterCm); Packet.RemainingS=RemainingS;
 auto Read=Chaos::FPhysicsObjectInternalInterface::GetRead();
 for (unsigned I=0;I<Active.Count;++I)
 {
  auto Object=Active.Objects[I];
  if (!Object || (Active.Admission && (Active.Admission->Revoked.load(std::memory_order_acquire) & (uint32(1)<<I)))) continue;
  auto* Rigid=Read.GetRigidParticle(Object);
  if (!Rigid || (Rigid->ObjectState()!=Chaos::EObjectStateType::Dynamic && Rigid->ObjectState()!=Chaos::EObjectStateType::Sleeping)) continue;
  auto& Body=Packet.Bodies[Packet.Count++];
  Body.Id=I+1; Body.MassKg=Rigid->M();
  Body.PositionM=SI(Read.GetWorldCoM(Object)); Body.VelocityMPerS=SI(Read.GetV(Object));
 }
 return Packet;
}
void FCallback::OnPreSimulate_Internal()
{
 const double Dt=GetDeltaTime_Internal();
 FOutput& Output=GetProducerOutputData_Internal();
 Output.CallbackCount=++CountCallbacks; Output.ActualDtS=Dt;
 const FInput* Input=GetConsumerInput_Internal();
 const bool Switching=Input && Input->Generation && Input->Generation!=Generation;
 auto StagedLedger=Ledger;
 bool LedgerValid=true;
 if (Generation)
 {
  LedgerValid=StagedLedger.Observe(ReadPacket(),Generation,!Switching && RemainingS>0,PendingSampledWorkJ);
 }
 if (Switching)
 {
  Generation=Input->Generation;
  if (Input->LifetimeS>0)
  {
   Active.Profile=Input->Profile; Active.CenterCm=Input->CenterCm;
   Active.Count=Input->Count; Active.Objects=Input->Objects; Active.Admission=Input->Admission;
  }
  RemainingS=Input->LifetimeS;
 }
 const auto Packet=ReadPacket();
 if (LedgerValid && Switching && RemainingS>0)
 {
  LedgerValid=StagedLedger.Observe(Packet,Generation,true,0);
 }
 Output.bLedgerValid=LedgerValid;
 if (LedgerValid) { Ledger=StagedLedger; PendingSampledWorkJ=0; }
 Output.Ledger=Ledger.Get();
 Output.bValid=RuneFieldStepSI::Evaluate(Packet,Dt,Output.Step);
 Output.bValid=Output.bValid && LedgerValid;
 if (Output.bValid)
 {
  auto Write=Chaos::FPhysicsObjectInternalInterface::GetWrite();
  for (unsigned I=0;I<Packet.Count;++I)
  {
   auto Object=Active.Objects[Packet.Bodies[I].Id-1];
   const auto F=Output.Step.ForceN[I];
   if (F.X==0 && F.Y==0 && F.Z==0) continue;
   Write.WakeUp({&Object,1});
   // N -> kg cm / s^2. No dt multiplier and no GT AddForce path.
   Write.AddForce({&Object,1},FVector(F.X*100,F.Y*100,F.Z*100),true);
  }
  PendingSampledWorkJ=Output.Step.BodyPowerW*Dt;
  RemainingS=FMath::Max(0.,RemainingS-Dt);
 }
 // Keep the output alive until the actual final solver endpoint is readable.
 // No second force application, prediction, or extra physics step.
 Output.Generation=Generation;
 bCloseAfterSolve=Output.bValid && Output.Step.AppliedDtS>0 && RemainingS==0;
 if (!bCloseAfterSolve) FinalizeOutputData_Internal();
}
void FCallback::OnPostSolve_Internal()
{
 if (!bCloseAfterSolve) return;
 bCloseAfterSolve=false;
 FOutput& Output=GetProducerOutputData_Internal();
 auto Staged=Ledger;
 Output.bLedgerValid=Staged.Observe(ReadPacket(),Generation,false,PendingSampledWorkJ);
 Output.bValid=Output.bValid && Output.bLedgerValid;
 if (Output.bLedgerValid)
 {
  Ledger=Staged; PendingSampledWorkJ=0;
  Output.Ledger=Ledger.Get(); Output.TerminalEndpoint=ReadPacket(); Output.bTerminal=true;
 }
 FinalizeOutputData_Internal();
}
FController::FController(FPhysScene_Chaos& InScene):Scene(InScene)
{
 check(IsInGameThread());
 OwnershipTickHandle=FWorldDelegates::OnWorldPreActorTick.AddRaw(this,&FController::BeforeWorldTick);
 if (auto* Solver=Scene.GetSolver()) Callback=Solver->CreateAndRegisterSimCallbackObject_External<FCallback>();
}
FController::~FController()
{
 check(IsInGameThread());
 FWorldDelegates::OnWorldPreActorTick.Remove(OwnershipTickHandle);
 if (Callback) if (auto* Solver=Scene.GetSolver()) Solver->UnregisterAndFreeSimCallbackObject_External(Callback);
}
bool FController::Start(const RuneFieldSI::FProfile& Profile,const FVector& CenterCm,double LifetimeS,
 TConstArrayView<UStaticMeshComponent*> Candidates,FString& Error)
{
 TArray<UPrimitiveComponent*> Primitives;
 Primitives.Reserve(Candidates.Num());
 for (UStaticMeshComponent* Component:Candidates) Primitives.Add(Component);
 return Start(Profile,CenterCm,LifetimeS,Primitives,Error);
}
bool FController::Start(const RuneFieldSI::FProfile& Profile,const FVector& CenterCm,double LifetimeS,
 TConstArrayView<UPrimitiveComponent*> Candidates,FString& Error)
{
 check(IsInGameThread());
 if (!Callback || !RuneFieldSI::Valid(Profile)||!RuneAggregateSI::Finite(SI(CenterCm))||
  !FMath::IsFinite(LifetimeS)||LifetimeS<=0||Candidates.Num()>32)
 { Error=TEXT("InvalidFieldOrCandidateBudget"); return false; }
 FInput Staged;
 TArray<TWeakObjectPtr<UPrimitiveComponent>> StagedComponents;
 Staged.Profile=Profile; Staged.CenterCm=CenterCm; Staged.LifetimeS=LifetimeS;
 for (UPrimitiveComponent* Component:Candidates)
 {
  // Player bodies are skipped, not used to reject otherwise valid candidates.
  if (Component && RunePhysics::IsPlayerOwnedBody(Component->GetOwner())) continue;
  FBodyInstance* Body=Component?Component->GetBodyInstance(NAME_None,false):nullptr;
  if (!Component || Component->GetWorld()!=Scene.GetOwningWorld() || !Body || Body->WeldParent ||
      Component->GetAttachParent() || !Component->IsSimulatingPhysics() ||
      (Body->GetCurrentWeldInfo() && Body->GetCurrentWeldInfo()->Num()>0))
  { Error=TEXT("UnsupportedBody"); return false; }
  const double Mass=Body->GetBodyMass();
  if (!FMath::IsFinite(Mass)||Mass<=0) { Error=TEXT("InvalidMass"); return false; }
  const double DistanceM=(Body->GetCOMPosition()-CenterCm).Size()*.01;
  if (!FMath::IsFinite(DistanceM)||DistanceM>Profile.CutoffM)
  { Error=TEXT("OutsideAdmissionRadius"); return false; }
  auto Object=Component->GetPhysicsObjectByName(NAME_None);
  if (!Object) { Error=TEXT("MissingPhysicsObject"); return false; }
  for (unsigned J=0;J<Staged.Count;++J) if (Staged.Objects[J]==Object)
  { Error=TEXT("DuplicateBody"); return false; }
  Staged.Objects[Staged.Count++]=Object;
  StagedComponents.Add(Component);
 }
 Admission=std::make_shared<FAdmission>();
 AdmittedComponents=MoveTemp(StagedComponents);
 auto* Input=Callback->GetProducerInputData_External();
 Input->Admission=Admission;
 Input->Profile=Staged.Profile; Input->CenterCm=Staged.CenterCm; Input->LifetimeS=LifetimeS;
 Input->Count=Staged.Count; Input->Objects=Staged.Objects; Input->Generation=NextGeneration++;
 Error.Reset(); return true;
}
void FController::BeforeWorldTick(UWorld* World, ELevelTick, float)
{
 if (World==Scene.GetOwningWorld()) RefreshOwnership();
}
void FController::RefreshOwnership()
{
 check(IsInGameThread());
 if (!Admission) return;
 uint32 Mask=0;
 for (int32 I=0; I<AdmittedComponents.Num(); ++I)
 {
  auto* Component=AdmittedComponents[I].Get();
  if (!Component || RunePhysics::IsPlayerOwnedBody(Component->GetOwner())) Mask|=uint32(1)<<I;
 }
 // Revocation is sticky for this generation, even if ownership changes back.
 Admission->Revoked.fetch_or(Mask,std::memory_order_release);
}
void FController::Cancel()
{
 check(IsInGameThread());
 if (Callback) { auto* Input=Callback->GetProducerInputData_External(); Input->Reset(); Input->Generation=NextGeneration++; }
}
bool FController::Pop(FOutput& Out)
{
 check(IsInGameThread());
 if (!Callback) return false;
 auto Output=Callback->PopFutureOutputData_External();
 if (!Output) return false;
 Out.CallbackCount=Output->CallbackCount; Out.ActualDtS=Output->ActualDtS;
 Out.Step=Output->Step; Out.bValid=Output->bValid;
 Out.Ledger=Output->Ledger; Out.bLedgerValid=Output->bLedgerValid;
 Out.TerminalEndpoint=Output->TerminalEndpoint; Out.bTerminal=Output->bTerminal; Out.Generation=Output->Generation; return true;
}
}
