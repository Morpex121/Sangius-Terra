#include "RunePhysicsTestItem.h"
#include "RuneCasterComponent.h"
#include "RunePhysicsTestRoom.h"
#include "RuneRoomGeneratedLifecycle.h"
#include "RuneRoomGeneratedMeshComponent.h"
#include "RuneEffectSolver.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/AssetManager.h"
#include "UObject/Package.h"
#include "Misc/Crc.h"
#include "Misc/ScopeExit.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConvexElem.h"
#include "HAL/IConsoleManager.h"

namespace
{
FSoftObjectPath RoomAssetObjectPath(const FSoftObjectPath& Configured)
{
 if(Configured.IsNull()) return Configured;
 const FString Path=Configured.ToString();
 if(Path.Contains(TEXT("."))) return Configured;
 int32 Slash=INDEX_NONE;
 if(!Path.FindLastChar(TEXT('/'),Slash)) return Configured;
 return FSoftObjectPath(Path+TEXT(".")+Path.Mid(Slash+1));
}
}

// Bounded non-UObject owner bank. A slot is held before native work is admitted.
// EndPlay marks cancel-all but NEVER drops the last adapter/source owner. Exhaustion
// rejects new candidates. Explicit lifecycle servicing must release the bank later.
struct FRuneGeneratedVisualOwner : public FGCObject, public RuneRoomGeneratedLifecycle::IOwner
{
 explicit FRuneGeneratedVisualOwner(const TSharedRef<RuneRoomSparseVoxel::FBudget>& B):Budget(B),Mesh(B),Render(B) {}
 TSharedRef<RuneRoomSparseVoxel::FBudget> Budget; // destroyed last after native owners and charges
 RuneRoomSparseVoxel::FReservation Charge, MetadataCharge;
 TWeakObjectPtr<ARunePhysicsTestItem> Item;
 RuneRoomMeshJobs::FJob Mesh;
 RuneRoomRenderAdapter::FAdapter Render;
 TArray<TObjectPtr<UMaterialInterface>> Bindings;
 uint64 PhysicalTransactionId=0;
 RuneRoomSourcePreparation::FPublished Certificate;
 TSharedPtr<const RuneRoomMeshJobs::FMapping> Mapping;
 TSharedPtr<const RuneRoomMeshJobs::FRevisionToken> Token;
 uint64 Generation=0;
 bool bAdmitted=false,bShutdown=false;
 virtual void AddReferencedObjects(FReferenceCollector& C) override { for(auto& M:Bindings) C.AddReferencedObject(M); }
 virtual FString GetReferencerName() const override { return TEXT("RuneGeneratedVisualLifecycleOwner"); }
 virtual void Cancel() override { bShutdown=true; Item.Reset(); Mesh.Cancel(); Render.Cancel(); }
 virtual bool NeedsService() const override { return bShutdown || Render.NeedsLifecycleRelease(); }
 virtual void PumpBounded() override
 {
  int32 U=0,C=0; if(Mesh.IsCleaning()) Mesh.Pump(4096,U,C);
  Render.Retirement(); // actual native Retired acknowledgment, never wait
 }
 virtual bool NeedsRelease() const override
 { return Render.NeedsLifecycleRelease() || (bShutdown && !Mesh.IsCleaning() && Render.AllRetired()); }
 virtual void ReleaseGraphs() override
 {
  check(RuneRoomGeneratedLifecycle::Bank().State()==RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance);
  Render.ReleaseRetiredAtLifecycleBoundary();
  if(bShutdown && !Mesh.IsCleaning() && Render.AllRetired()) Mesh.ReleaseRetired();
 }
 virtual bool Finished() const override { return bShutdown && !Mesh.IsCleaning() && Render.AllRetired(); }

};
namespace
{
 constexpr int32 GeneratedOwnerSlots=128;
 constexpr uint64 GeneratedMetadataBytes=sizeof(RuneRoomMeshJobs::FMapping)+
  sizeof(RuneRoomMeshJobs::FRevisionToken)+2*RuneRoomRenderAdapter::SectionSlots*sizeof(UMaterialInterface*)+
  6*RuneRoomSparseVoxel::AllocationAllowance;
 static_assert(GeneratedMetadataBytes<=65536,"pending admission must cover mapping/token and both bindings arrays");

 void RetireGeneratedOwner(ARunePhysicsTestItem&,FRuneGeneratedVisualOwner* Owner)
 {
  Owner->Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance();
 }
}
ARunePhysicsTestItem::ARunePhysicsTestItem()
{
 PrimaryActorTick.bCanEverTick = false;
 SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
 Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Diagnostics"));
 Label->SetupAttachment(GetRootComponent()); Label->SetWorldSize(16); Label->SetHorizontalAlignment(EHTA_Center);
}
void ARunePhysicsTestItem::Configure(const FString& Id, EMaterialType M, double V, double R, ARunePhysicsTestRoom* OwnerRoom)
{
 StableId=Id; Material=M; Volume=V; Radius=R; Room=OwnerRoom; Profile=FRuneRoomMaterial::For(M); MassKg=V*Profile.Density;
 PositionM=GetActorLocation()*0.01;
 AdmittedWaterMassKg=M==EMaterialType::Water?MassKg:0;
 AdmittedWaterVolumeM3=M==EMaterialType::Water?Volume:0;
 for (int32 Bit=0; Bit<15; ++Bit) Diagnose(static_cast<ERunePhysicsTestItemError>(1u<<Bit), ERunePhysicsTestItemPhase::Unknown, TEXT("Not observed"), TEXT("Await runtime evidence"));
 if (!Profile.Valid() || !RuneRoomSI::Finite(V) || V<=0 || !RuneRoomSI::Finite(R) || R<=0 || !RuneRoomSI::Finite(MassKg))
 { bActive=false; SetDiagnostic(ERunePhysicsTestItemError::SI,TEXT("Invalid physical profile/geometry"),Id); return; }
 Diagnose(ERunePhysicsTestItemError::Material,ERunePhysicsTestItemPhase::Pass,TEXT("Explicit SI profile"), FString::Printf(TEXT("rho=%g cp=%g k=%g mu=%g e=%g"),Profile.Density,Profile.SpecificHeat,Profile.Conductivity,Profile.Friction,Profile.Restitution));
 Diagnose(ERunePhysicsTestItemError::SI,ERunePhysicsTestItemPhase::Implemented,TEXT("Authoritative SI translation"),TEXT("kg m s K J W; no Chaos integration"));
 Diagnose(ERunePhysicsTestItemError::Automation,ERunePhysicsTestItemPhase::Unknown,TEXT("Automation acceptance requires final binary report"),TEXT("Game.Runes.Physics.Room"));
 Label->SetRelativeLocation(FVector(0,0,R*100+35));
}
bool ARunePhysicsTestItem::ReadRigidBody(RuneRoomRigidBody::FBody& Out) const
{
 RuneRoomRigidBody::EFailure Failure;
 if(!bRigidCertified || !CertifiedSource || !CertifiedSource->HasCurrentMassProperties() ||
    !RuneRoomRigidBody::ValidateMass(RigidMass,Failure)) return false;
 RuneRoomRigidBody::FBody Candidate; Candidate.Mass=RigidMass; Candidate.State=RigidState;
 Candidate.State.COMWorldM=FVector3d(PositionM); Candidate.State.VelocityMs=FVector3d(VelocityMs);
 // The SI state owns orientation; the actor transform is only its visual projection.
 if(bRoomSourceInvalidated) return false;
 RuneRoomRigidBody::FEnergy Energy;
 if(!RuneRoomRigidBody::Energy(Candidate.Mass,Candidate.State,FVector3d::ZeroVector,Energy,Failure)) return false;
 Out=Candidate; return true;
}
bool ARunePhysicsTestItem::AdoptCertifiedRigidMass()
{
 if(!CertifiedSource || !CertifiedSource->HasCurrentMassProperties()) return false;
 RigidMass=CertifiedSource->GetMassProperties(); MassKg=RigidMass.MassKg; Volume=RigidMass.VolumeM3;
 RigidState.COMWorldM=FVector3d(PositionM); RigidState.VelocityMs=FVector3d(VelocityMs);
 RigidState.QBodyToWorld=FQuat4d(GetActorQuat()); bRigidCertified=true; return true;
}
void ARunePhysicsTestItem::CommitRigidState(const RuneRoomRigidBody::FState& State)
{
 RigidState=State; PositionM=FVector(State.COMWorldM); VelocityMs=FVector(State.VelocityMs);
}
double ARunePhysicsTestItem::KineticEnergy() const
{
 if(!bRigidCertified) return 0.5*MassKg*VelocityMs.SizeSquared();
 RuneRoomRigidBody::FBody Body; RuneRoomRigidBody::FEnergy Energy; RuneRoomRigidBody::EFailure Failure;
 if(!ReadRigidBody(Body) || !RuneRoomRigidBody::Energy(Body.Mass,Body.State,FVector3d::ZeroVector,Energy,Failure))
  return TNumericLimits<double>::Max();
 return Energy.TranslationJ+Energy.SpinJ;
}
bool ARunePhysicsTestItem::ReadCurrentRoomSourceState(RuneRoomSourcePreparation::FCurrentState& Out, const TCHAR** FailureDetail) const
{
 check(IsInGameThread());
 Out={};
 if(FailureDetail) *FailureDetail=TEXT("FiniteFrameRejected");
 if(bDescendantSource)
 {
  if(!CertifiedSource || RoomCells!=CertifiedSource->GetSnapshot() ||
     SourceCenterLocalM!=CommittedSourceCenterLocalM || FractureDepth<=0 || FractureDepth>MaxFractureDepth) return false;
  Out=DescendantSourceState;
 }
 else if(bRoomSourcePending)
 {
  Out.bGenerated=PendingGeneratedDescriptor.Valid(); Out.Generated=PendingGeneratedDescriptor;
  Out.SourceMesh=PendingSourceMesh;
  Out.SourceLocalToRigidCm=FTransform3f(PendingSourceTransform);
 }
 else if(CommittedGeneratedDescriptor.Valid())
 {
  const FVector3f Half=Material==EMaterialType::Wood?FVector3f(18,18,75):FVector3f(12,12,50+8*VisualVariant);
  if(Half!=CommittedGeneratedDescriptor.HalfExtentCm || SourceCenterLocalM!=CommittedSourceCenterLocalM) return false;
  Out.bGenerated=true; Out.Generated=CommittedGeneratedDescriptor;
  Out.SourceLocalToRigidCm=FTransform3f(CommittedSourceTransform);
 }
 else
 {
  if(MeshParts.Num()!=1 || !IsValid(MeshParts[0])) { if(FailureDetail) *FailureDetail=TEXT("VisualPartMissing"); return false; }
  Out.SourceMesh=MeshParts[0]->GetStaticMesh();
  const FTransform Live=MeshParts[0]->GetRelativeTransform();
  if(Live.GetTranslation()!=CommittedVisualTransform.GetTranslation())
  {
   if(FailureDetail)
   {
    *FailureDetail=TEXT("VisualTranslationMismatch");
    const FVector Actual=Live.GetTranslation(), Expected=CommittedVisualTransform.GetTranslation();
    UE_LOG(LogTemp,Warning,TEXT("P4_FRAME_TRANSLATION actual=(%.17g,%.17g,%.17g) expected=(%.17g,%.17g,%.17g)"),Actual.X,Actual.Y,Actual.Z,Expected.X,Expected.Y,Expected.Z);
   }
   return false;
  }
  if(Live.GetRotation()!=CommittedVisualTransform.GetRotation()) { if(FailureDetail) *FailureDetail=TEXT("VisualRotationMismatch"); return false; }
  if(Live.GetScale3D()!=CommittedVisualTransform.GetScale3D()) { if(FailureDetail) *FailureDetail=TEXT("VisualScaleMismatch"); return false; }
  if(SourceCenterLocalM!=CommittedSourceCenterLocalM) { if(FailureDetail) *FailureDetail=TEXT("SourceCenterMismatch"); return false; }
  Out.SourceLocalToRigidCm=FTransform3f(CommittedSourceTransform);
 }
 Out.BodyPositionM=PositionM; Out.BodyRotation=GetActorQuat(); Out.Material=Material; Out.Profile=Profile;
 const auto& T=Out.SourceLocalToRigidCm;
 const auto S=T.GetScale3D();
 return (Out.bGenerated ? Out.Generated.Valid() && !Out.SourceMesh.IsValid() : Out.SourceMesh.IsValid()) && RuneRoomSI::VectorFinite(Out.BodyPositionM) &&
  !Out.BodyRotation.ContainsNaN() && FMath::Abs(Out.BodyRotation.SizeSquared()-1)<1.e-4 &&
  !T.GetTranslation().ContainsNaN() && !S.ContainsNaN() && S.X!=0 && S.Y!=0 && S.Z!=0 &&
  !T.GetRotation().ContainsNaN() && FMath::Abs(T.GetRotation().SizeSquared()-1.f)<1.e-4f &&
  Profile.Valid() && FMath::IsFinite(Profile.Density) && FMath::IsFinite(Profile.SpecificHeat) &&
  FMath::IsFinite(Profile.Conductivity) && FMath::IsFinite(Profile.Friction) &&
  FMath::IsFinite(Profile.Restitution) && FMath::IsFinite(Profile.FractureJ);
}
bool ARunePhysicsTestItem::AddPart(const TCHAR* Path,const FVector& Offset,const FVector& Scale,const FRotator& Rotation)
{
 UStaticMesh* Mesh=LoadObject<UStaticMesh>(nullptr,Path);
 if (!Mesh) { SetDiagnostic(ERunePhysicsTestItemError::RoomAssets,TEXT("Engine mesh unavailable"),Path); return false; }
 UStaticMeshComponent* Part=NewObject<UStaticMeshComponent>(this);
 AddInstanceComponent(Part); Part->SetupAttachment(GetRootComponent()); Part->SetStaticMesh(Mesh);
 Part->SetRelativeLocation(Offset); Part->SetRelativeScale3D(Scale); Part->SetRelativeRotation(Rotation);
 Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly); Part->SetCollisionResponseToAllChannels(ECR_Ignore); Part->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
 Part->RegisterComponent(); MeshParts.Add(Part); return true;
}
void ARunePhysicsTestItem::BuildShape()
{
 if(Room && !bFragment)
 {
  CancelRoomSource();
  if(!CertifiedSource) bActive=false;
  RefreshLabel(); return;
 }
 CancelRoomSource();
 CertifiedSource.Reset(); RoomCells.Reset();
 if(Room && Material!=EMaterialType::Water) bActive=false;
 const TCHAR* Sphere=TEXT("/Engine/BasicShapes/Sphere.Sphere");
 const TCHAR* Cylinder=TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
 if (bFragment) { BuildFragmentVisual(); RefreshLabel(); return; }
 if (BuildConfiguredVisual()) { RefreshLabel(); return; }
 else if (Material==EMaterialType::Wood || Material==EMaterialType::Metal)
 {
  // No bulk UStaticMesh build/cooking for generated publication.
  SetDiagnostic(ERunePhysicsTestItemError::InvalidGeometry,TEXT("Generated source needs certified snapshot admission"),TEXT("F2b-3A: source preparation Mesh-only seam unresolved; no substitute"));
  return;
 }
 else if (Material==EMaterialType::Stone)
 {
  SetDiagnostic(ERunePhysicsTestItemError::RoomAssets,TEXT("Configured stone unavailable; no proxy substitution"),VisualMesh.ToString());
  return;
 }
 else AddPart(Sphere,FVector::ZeroVector,FVector(1.5,1.1,.16));
 if (UMaterialInterface* Mat=Cast<UMaterialInterface>(SurfaceMaterial.TryLoad()))
 {
  for(UStaticMeshComponent* Part:MeshParts) Part->SetMaterial(0,Mat);
 }
 Diagnose(ERunePhysicsTestItemError::RoomAssets, MeshParts.IsEmpty()?ERunePhysicsTestItemPhase::Blocked:ERunePhysicsTestItemPhase::Implemented,TEXT("Runtime compound non-cubic form"),TEXT("Engine BasicShapes; no generated assets"));
 Diagnose(ERunePhysicsTestItemError::InvalidGeometry,ERunePhysicsTestItemPhase::Implemented,TEXT("Declared volume; conservative spherical collision proxy"),FString::Printf(TEXT("V=%g m3 r=%g m mass=%g kg"),Volume,Radius,MassKg));
 Diagnose(ERunePhysicsTestItemError::UnsupportedPhysics,ERunePhysicsTestItemPhase::Implemented,TEXT("Translation only; no angular/fluid solver"),TEXT("Water is bounded finite liquid proxy"));
 RefreshLabel();
}
void ARunePhysicsTestItem::Diagnose(ERunePhysicsTestItemError C,ERunePhysicsTestItemPhase P,const FString& Why,const FString& Evidence)
{
 FRuneRoomDiagnostic& D=Diagnostics.FindOrAdd(static_cast<int32>(C));
 // Failure is sticky even if a later observation succeeds. Unknown never becomes Pass implicitly.
 if (D.Phase==ERunePhysicsTestItemPhase::Fail || D.Phase==ERunePhysicsTestItemPhase::Blocked) return;
 if (D.Phase==P && D.Reason==Why && D.Evidence==Evidence) return;
 D.Phase=P; D.Reason=Why; D.Evidence=Evidence; ++D.Count; D.TimeSeconds=GetWorld()?GetWorld()->GetTimeSeconds():0;
 if (P==ERunePhysicsTestItemPhase::Fail || P==ERunePhysicsTestItemPhase::Blocked) ErrorFlags|=static_cast<int32>(C);
 UE_LOG(LogTemp,Log,TEXT("PHYSROOM id=%s category=%d phase=%d count=%d time=%g reason=%s evidence=%s"),*StableId,static_cast<int32>(C),static_cast<int32>(P),D.Count,D.TimeSeconds,*Why,*Evidence);
}
void ARunePhysicsTestItem::SetDiagnostic(ERunePhysicsTestItemError C,const FString& Why,const FString& E) { Diagnose(C,ERunePhysicsTestItemPhase::Fail,Why,E); RefreshLabel(); }
FString ARunePhysicsTestItem::DiagnosticSummary() const
{
 FString S=FString::Printf(TEXT("%s flags=0x%x T=%.2fK mass=%.3fkg Q=%.2f gameplay"),*StableId,ErrorFlags,TemperatureK,MassKg,ChargeGameplay);
 for (const auto& Pair:Diagnostics) S+=FString::Printf(TEXT("\n%d:%d %s [%s] #%d @%.3fs"),Pair.Key,int32(Pair.Value.Phase),*Pair.Value.Reason,*Pair.Value.Evidence,Pair.Value.Count,Pair.Value.TimeSeconds);
 return S;
}
void ARunePhysicsTestItem::RefreshLabel()
{
 Label->SetText(FText::FromString(FString::Printf(TEXT("%s\n%.1f kg | %.1f K | Q %.1f\nflags 0x%x%s"),*StableId,MassKg,TemperatureK,ChargeGameplay,ErrorFlags,Material==EMaterialType::Water?TEXT(" | FINITE WATER PROXY"):TEXT(""))));
 Label->SetTextRenderColor(ErrorFlags?FColor::Red:FColor::Cyan);
}
void ARunePhysicsTestItem::SetHighlighted(bool Enabled)
{
 // Actual renderer-visible overlay, not bare CustomDepth. Reissued every HUD tick.
 if (Enabled || ErrorFlags) DrawDebugSphere(GetWorld(),GetActorLocation(),Radius*100,20,ErrorFlags?FColor::Red:FColor::Yellow,false,.15f,0,5);
}
bool ARunePhysicsTestItem::IsDragEligible() const { return bActive && HasAuthority() && Room && ErrorFlags==0 && MassKg>0 && MassKg<=2000; }
FRuneCastOutcome ARunePhysicsTestItem::ApplyRoomCast(const TArray<FRune>& Chain,const FRuneCastContext& Context)
{
 FRuneCastOutcome Out;
 if (!HasAuthority() || !Room || !bActive || !URuneEffectSolver::ValidateChain(Chain) || !RuneRoomSI::VectorFinite(Context.CastDirection)) { Out.bRejected=true; SourceTransition(ESourceCheckpoint::InputReceived,ESourceRunState::FAIL,ESourceReason::CastRejected,TEXT("authenticated room input rejected by authority, chain, context, or activity")); SetDiagnostic(ERunePhysicsTestItemError::Cast,TEXT("Cast rejected"),TEXT("Authority/chain/context/activity")); return Out; }
 FEnvironmentState Env; Env.Material=Material; Env.ApplyMaterialDefaults();
 const FRuneEffectPackage Package=URuneEffectSolver::BuildEffectPackage(Chain,Env,Context.CastDirection,0);
 if(!Room->AuthenticatedCaster.IsValid() || !Room->AuthenticatedCastId ||
    !Room->AuthenticatedCaster->RoomReservationMatches(*Room,*this)) { Out.bRejected=true; SourceTransition(ESourceCheckpoint::InputReceived,ESourceRunState::FAIL,ESourceReason::CastRejected,TEXT("room authentication or reservation mismatch")); return Out; }
 SourceTransition(ESourceCheckpoint::InputReceived,ESourceRunState::PASS,ESourceReason::InputAuthenticated,TEXT("authenticated production room input reached item cast path"));
 bCastImmediateEffect=false; bCastAdmission=false;
 RuneRoomRigidBody::FBody Body;
 const bool Water=Material==EMaterialType::Water;
 bCastContextValid=(Water?ReadFiniteWaterCastFrame():ReadRigidBody(Body)) && RuneRoomSI::VectorFinite(Context.HitPosition) && Context.CastDirection.SizeSquared()>0;
 if(bCastContextValid)
 {
  const FQuat4d Orientation=Water?FQuat4d(GetActorQuat()):Body.State.QBodyToWorld;
  const FVector3d Center=Water?FVector3d(PositionM):Body.State.COMWorldM;
  CastHitLocalM=FVector(Orientation.UnrotateVector(FVector3d(Context.HitPosition*.01)-Center)+(Water?FVector3d::ZeroVector:Body.Mass.COMLocalM));
  CastDirectionLocal=FVector(Orientation.UnrotateVector(FVector3d(Context.CastDirection.GetSafeNormal())));
  CastContextGeneration=RoomSourceGeneration;
 }
 if(!bCastContextValid) { Out.bRejected=true; SourceTransition(ESourceCheckpoint::ImpulseCommitted,ESourceRunState::FAIL,ESourceReason::CastRejected,TEXT("finite cast frame unavailable")); return Out; }
 const bool Applied=ApplyBudgetedPackage(Package,RuneRoomSI::CastBudgetJ);
 bCastContextValid=false;
 if(!Applied) SourceTransition(ESourceCheckpoint::ImpulseCommitted,ESourceRunState::FAIL,ESourceReason::CastRejected,TEXT("cast package did not commit item/source state"));
 Out.bRejected=!Applied; Out.bStateChangeApplied=bCastImmediateEffect;
 return Out;
}
bool ARunePhysicsTestItem::ApplyBudgetedPackage(const FRuneEffectPackage& P,double Budget)
{
 if (!Room || !Room->AuthenticatedCaster.IsValid() || !bCastContextValid || Room->IsStopped() || !bActive || !HasAuthority() || !Profile.Valid() || !RuneRoomSI::Finite(MassKg) || MassKg<=0 || !RuneRoomSI::Finite(TemperatureK) || TemperatureK<0 || !RuneRoomSI::VectorFinite(VelocityMs) || !RuneRoomSI::Finite(ChargeGameplay+P.ChargeDelta) || !RuneRoomSI::Finite(Budget) || Budget<=0 || !RuneRoomSI::Finite(P.TemperatureDelta) || !RuneRoomSI::Finite(P.ChargeDelta) || !RuneRoomSI::Finite(P.ThermalShock) || !RuneRoomSI::VectorFinite(P.VelocityDelta) || !RuneRoomSI::VectorFinite(P.GravityDelta))
 { SetDiagnostic(ERunePhysicsTestItemError::Cast,TEXT("Nonfinite/unavailable budget or package"),TEXT("No mutation")); return false; }
 const double Before=ThermalEnergy()+KineticEnergy()+Room->Ledger.FractureJ+Room->Ledger.LossJ;

 // Reserve half for impulses and fracture; thermal requests cannot consume every channel.
 const double HeatBudget=Budget*.5;
 const double Heat=FMath::Clamp(double(P.TemperatureDelta)*Capacity(),-FMath::Min(HeatBudget,TemperatureK*Capacity()),HeatBudget);
 double Remaining=Budget-FMath::Abs(Heat); double CandidateT=TemperatureK+Heat/Capacity(); FVector CandidateV=VelocityMs;
 const bool RequestFracture=Material!=EMaterialType::Water && double(P.ThermalShock)*10.0>FractureCost() && FractureDepth<MaxFractureDepth;
 const double Reserved=RequestFracture?RuneRoomSI::CastBudgetJ*.25:0;
 const double MotionBudget=Remaining-Reserved;
 const FVector Requested=VelocityMs+P.VelocityDelta+P.GravityDelta*RuneRoomSI::Step;
 RuneRoomRigidBody::FBody Body;
 RuneRoomRigidBody::FState CandidateState;
 RuneRoomRigidBody::EFailure Failure;
 double Mechanical=0;
 const bool Water=Material==EMaterialType::Water;
 if(Water)
 {
  if(!bCastContextValid || !ReadFiniteWaterCastFrame() || MotionBudget<0) return false;
  // Finite translation-only proxy: no certified tensor or invented angular inertia.
  const FVector Delta=Requested-VelocityMs;
  auto Work=[&](double Scale) { return .5*MassKg*((VelocityMs+Delta*Scale).SizeSquared()-VelocityMs.SizeSquared()); };
  double Scale=1; Mechanical=Work(Scale);
  if(Mechanical>MotionBudget)
  {
   double Low=0,High=1;
   for(int32 I=0;I<32;++I) { const double Mid=(Low+High)*.5; if(Work(Mid)<=MotionBudget) Low=Mid; else High=Mid; }
   Scale=Low; Mechanical=Work(Scale);
  }
  CandidateV=VelocityMs+Delta*Scale;
  CandidateState.COMWorldM=FVector3d(PositionM); CandidateState.VelocityMs=FVector3d(CandidateV);
 }
 else
 {
 if(!bCastContextValid || !ReadRigidBody(Body) || MotionBudget<0) return false;
 const FVector3d Point=Body.State.COMWorldM+Body.State.QBodyToWorld.RotateVector(
     FVector3d(CastHitLocalM)-Body.Mass.COMLocalM);
 const FVector3d Impulse=FVector3d(Requested-VelocityMs)*Body.Mass.MassKg;

 if(!RuneRoomRigidBody::ApplyImpulse(Body.Mass,Body.State,Point,Impulse,CandidateState,Mechanical,Failure)) return false;
 if(Mechanical>MotionBudget)
 {
  double Low=0,High=1;
  for(int32 Iteration=0;Iteration<32;++Iteration)
  {
   const double Scale=(Low+High)*.5; double TrialWork=0; RuneRoomRigidBody::FState Trial;
   if(!RuneRoomRigidBody::ApplyImpulse(Body.Mass,Body.State,Point,Impulse*Scale,Trial,TrialWork,Failure)) return false;
   if(TrialWork<=MotionBudget) Low=Scale; else High=Scale;
  }
  if(!RuneRoomRigidBody::ApplyImpulse(Body.Mass,Body.State,Point,Impulse*Low,CandidateState,Mechanical,Failure)) return false;
 }
 }
 CandidateV=FVector(CandidateState.VelocityMs);
 Remaining-=FMath::Max(0.0,Mechanical);
 if(Mechanical<0) CandidateT+=(-Mechanical)/Capacity();
 const double MotionInput=FMath::Max(0.0,Mechanical);
 if(!RuneRoomSI::VectorFinite(CandidateV) || !FMath::IsFinite(CandidateT) || CandidateT<0 ||
    !FMath::IsFinite(Room->Ledger.MagicJ+Heat+MotionInput)) return false;
 const double HeatStored=Capacity()*(CandidateT-TemperatureK);

 if(!RuneRoomSI::IncrementalEnergyValid(HeatStored+Mechanical-(Heat+MotionInput),
     FMath::Abs(HeatStored)+FMath::Abs(Mechanical)+FMath::Abs(Heat)+MotionInput)) return false;
 const bool MotionChanged=Water ? CandidateV!=VelocityMs :
     CandidateState.VelocityMs!=Body.State.VelocityMs ||
     CandidateState.AngularMomentumWorld!=Body.State.AngularMomentumWorld;
 const bool Immediate=CandidateT!=TemperatureK || MotionChanged || P.ChargeDelta!=0;
 if(Immediate)
 { if(!Room->CommitImmediateCastSource(FMath::Abs(Heat)+MotionInput)) return false; }
 else if(!Room->SpendCastSource(FMath::Abs(Heat)+MotionInput)) return false;
 bCastImmediateEffect=Immediate;
 TemperatureK=CandidateT;
 if(Water) VelocityMs=CandidateV; else CommitRigidState(CandidateState);
 ChargeGameplay+=P.ChargeDelta; // separate gameplay channel: never Joules
 // Explicit stand calibration: shock gameplay unit maps to 10 J of creation work request.
 if (RequestFracture) bCastAdmission=Fracture(Remaining);
 const double After=ThermalEnergy()+KineticEnergy()+Room->Ledger.FractureJ+Room->Ledger.LossJ;
 // Independent source attribution from consumed channels, never use residual to fund effects.
 // MotionInput was independently measured before committing the candidate.
 Room->Ledger.MagicJ+=Heat+MotionInput; // Fracture owns creation source once, including direct budgeted calls.
 if(bCastImmediateEffect) SourceTransition(ESourceCheckpoint::ImpulseCommitted,ESourceRunState::PASS,ESourceReason::ImpulseApplied,TEXT("item state and room source ledger committed"));
 Diagnose(ERunePhysicsTestItemError::Cast,ERunePhysicsTestItemPhase::Pass,TEXT("Budgeted solver package applied"),FString::Printf(TEXT("budget=%g J signed source=%g J"),Budget,After-Before));
 Diagnose(ERunePhysicsTestItemError::Charge,ERunePhysicsTestItemPhase::Implemented,TEXT("Separate charge gameplay channel"),TEXT("No SI electrical energy mapping claimed"));
 RefreshLabel(); return bCastImmediateEffect || bCastAdmission;
}
bool ARunePhysicsTestItem::ReadFractureSource(RuneConvexFracture::FSolid& Out, FString& Reason) const
{
 if(!GetActorScale3D().Equals(FVector::OneVector)) { Reason=TEXT("Actor scale must be identity; bake scale into source component"); return false; }
 if(!FragmentSolid.Faces.IsEmpty()) { Out=FragmentSolid; return RuneConvexFracture::Validate(Out,Reason); }
 if(MeshParts.Num()!=1 || !MeshParts[0] || !MeshParts[0]->GetStaticMesh()) { Reason=TEXT("Requires one closed convex mesh component; compound unsupported"); return false; }
#if WITH_EDITOR
 UStaticMesh* Mesh=MeshParts[0]->GetStaticMesh();
 const FMeshDescription* D=Mesh->GetMeshDescription(0);
 if(!D) { Reason=TEXT("Resident CPU MeshDescription LOD0 required; cooked unavailable mesh intact"); return false; }
 FStaticMeshConstAttributes A(*D);
 const auto Positions=A.GetVertexPositions(); const auto Normals=A.GetVertexInstanceNormals(); const auto UV=A.GetVertexInstanceUVs();
 const FTransform T=MeshParts[0]->GetRelativeTransform(); const FVector Scale=T.GetScale3D();
 if(Scale.ContainsNaN() || Scale.X<=0 || Scale.Y<=0 || Scale.Z<=0) { Reason=TEXT("Positive finite component scale required"); return false; }
 for(const FTriangleID Id:D->Triangles().GetElementIDs())
 {
  RuneConvexFracture::FTriangle Face; Face.Material=D->GetTrianglePolygonGroup(Id).GetValue();
  const auto Instances=D->GetTriangleVertexInstances(Id);
  for(int32 I=0;I<3;++I)
  {
   Face.V[I].Position=T.TransformPosition(FVector(Positions[D->GetVertexInstanceVertex(Instances[I])]));
   Face.V[I].Normal=T.GetRotation().RotateVector(FVector(Normals[Instances[I]])/Scale).GetSafeNormal();
   Face.V[I].UV=UV.GetNumChannels()>0?FVector2D(UV.Get(Instances[I],0)):FVector2D::ZeroVector;
  }
  Out.Faces.Add(Face);
 }
 return RuneConvexFracture::Validate(Out,Reason);
#else
 Reason=TEXT("Resident editable MeshDescription unavailable in runtime; intact source retained");
 return false;
#endif
}
bool ARunePhysicsTestItem::Fracture(double& Budget)
{
 if(CertifiedSource.IsValid())
 {
  const bool Queued=Room && Room->QueueCertifiedFracture(*this,Budget);
  Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Implemented,
      Queued?TEXT("Certified sparse request queued; parent retained"):TEXT("Certified sparse request refused; parent retained"),
      TEXT("No cost or descendant publication before F2c-2 whole-set commit"));
  return Queued;
 }
 if(Material==EMaterialType::Water || !HasAuthority() || !bActive || !Room || Room->IsStopped() || FractureDepth>=MaxFractureDepth || Volume<1.e-6 || !RuneRoomSI::Finite(Budget) || Budget<FractureCost()) return false;
 RuneConvexFracture::FSolid Source; FString Reason;
 const bool bUseStoredVoxel=bVoxelSource && SourceGrid.OccupiedCount()>1 && SourceGrid.OccupiedCount()<=4096;
 if(!bUseStoredVoxel && !ReadFractureSource(Source,Reason)) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Unsupported source; intact and budget retained"),Reason); return false; }
 FBox Bounds(ForceInit);
 if(bUseStoredVoxel) { Bounds.Min=SourceGridOriginCm; Bounds.Max=SourceGridOriginCm+FVector(SourceGrid.Size)*SourceGridCellSizeCm; }
 else { for(const auto& Face:Source.Faces) for(const auto& V:Face.V) Bounds+=V.Position; }
 const FVector Extent=Bounds.GetSize(); const double MaxExtent=Extent.GetMax();
 if(!FMath::IsFinite(MaxExtent) || MaxExtent<=0 || (!bUseStoredVoxel && Source.Faces.Num()>4096)) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Voxel source exceeds bounds"),TEXT("Nonfinite/empty bounds or >4096 triangles")); return false; }
 const double CellCm=FMath::Max(1.0,MaxExtent/16.0);
 const FIntVector Dimensions=bUseStoredVoxel?SourceGrid.Size:FIntVector(FMath::Max(1,FMath::CeilToInt(Extent.X/CellCm)),FMath::Max(1,FMath::CeilToInt(Extent.Y/CellCm)),FMath::Max(1,FMath::CeilToInt(Extent.Z/CellCm)));
 RuneVoxelFracture::FGrid Grid;
 if(bUseStoredVoxel) Grid=SourceGrid;
 else if(!Grid.Initialize(Dimensions)) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Voxel bounds rejected; intact"),TEXT("Grid exceeds 64 axis/262144 cell cap")); return false; }
 const FVector CellSize=bUseStoredVoxel?SourceGridCellSizeCm:Extent/FVector(Dimensions), GridOrigin=Bounds.Min;
 auto RayHitX=[](const FVector& P,const RuneConvexFracture::FTriangle& T)
 {
  const FVector A=T.V[0].Position,B=T.V[1].Position,C=T.V[2].Position;
  const FVector E1=B-A,E2=C-A,H=FVector::CrossProduct(FVector(1,0,0),E2);
  const double Det=FVector::DotProduct(E1,H);
  if(FMath::Abs(Det)<1.e-10) return false;
  const double Inv=1.0/Det; const FVector S=P-A; const double U=Inv*FVector::DotProduct(S,H);
  if(U< -1.e-9 || U>1.0+1.e-9) return false;
  const FVector Q=FVector::CrossProduct(S,E1); const double V=Inv*FVector::DotProduct(FVector(1,0,0),Q);
  if(V< -1.e-9 || U+V>1.0+1.e-9) return false;
  return Inv*FVector::DotProduct(E2,Q)>1.e-8;
 };
 if(!bUseStoredVoxel) for(int32 Z=0;Z<Dimensions.Z;++Z) for(int32 Y=0;Y<Dimensions.Y;++Y) for(int32 X=0;X<Dimensions.X;++X)
 {
  const FVector P=GridOrigin+(FVector(X,Y,Z)+FVector(.5))*CellSize;
  int32 Hits=0; for(const auto& Face:Source.Faces) Hits+=RayHitX(P,Face);
  if((Hits&1)==0) Grid.Occupancy[Grid.Index(X,Y,Z)]=0;
 }
 const int32 Occupied=Grid.OccupiedCount();
 if(Occupied<2 || Occupied>4096) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Voxel cell budget rejected; intact"),FString::Printf(TEXT("occupied=%d; cap=4096"),Occupied)); return false; }
 const int32 Axis=Extent.X>=Extent.Y && Extent.X>=Extent.Z?0:Extent.Y>=Extent.Z?1:2;
 const int32 CutPlane=Dimensions[Axis]/2;
 RuneVoxelFracture::FGrid Negative,Positive;
 if(!RuneVoxelFracture::SplitByPlane(Grid,Axis,CutPlane,Negative,Positive)) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Voxel plane produced no two sides; intact"),TEXT("No mutation or budget spent")); return false; }
 TArray<TArray<int32>> Components[2]; RuneVoxelFracture::FindConnectedComponents(Negative,Components[0]); RuneVoxelFracture::FindConnectedComponents(Positive,Components[1]);
 if(Components[0].Num()!=1 || Components[1].Num()!=1 || !Room->CanAllocate(2)) { Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Blocked,TEXT("Voxel connectivity/allocation rejected; intact"),TEXT("This vertical slice requires exactly two connected chunks and two available actor slots")); return false; }
 const int32 InteriorSlot=MeshParts[0]->GetNumMaterials();
 TArray<ARunePhysicsTestItem*> Fragments;
 const int32 BeforeCount=Room->Items.Num();
 const int32 OriginalCells=Grid.OccupiedCount();
 if(OriginalCells<=0) return false;
 FVector WeightedCentre=FVector::ZeroVector;
 for(int32 I=0;I<Grid.Occupancy.Num();++I) if(Grid.Occupancy[I])
 {
  const int32 X=I%Dimensions.X,Y=(I/Dimensions.X)%Dimensions.Y,Z=I/(Dimensions.X*Dimensions.Y);
  WeightedCentre+=GridOrigin+FVector(X+.5,Y+.5,Z+.5)*CellSize;
 }
 const FVector VoxelSourceCentre=WeightedCentre/OriginalCells;
 for(int32 I=0;I<2;++I)
 {
  RuneVoxelFracture::FGrid ChunkGrid; FIntVector MinCell;
  if(!RuneVoxelFracture::BuildComponentGrid(I==0?Negative:Positive,Components[I][0],ChunkGrid,MinCell)) break;
  const FVector LocalCentre=RuneVoxelFracture::ComponentCenterOfMassCm(I==0?Negative:Positive,Components[I][0],GridOrigin,CellSize);
  const double Fraction=double(Components[I][0].Num())/double(OriginalCells);
  const FVector OffsetM=GetActorQuat().RotateVector(LocalCentre-VoxelSourceCentre)*.01;
  double ChildRadiusCm=0;
  for(int32 Cell:Components[I][0])
  {
   const int32 X=Cell%Dimensions.X,Y=(Cell/Dimensions.X)%Dimensions.Y,Z=Cell/(Dimensions.X*Dimensions.Y);
   ChildRadiusCm=FMath::Max(ChildRadiusCm,double((GridOrigin+FVector(X+.5,Y+.5,Z+.5)*CellSize-LocalCentre).Size()));
  }
  ARunePhysicsTestItem* Child=Room->CreateItem(StableId+FString::Printf(TEXT(".v%d"),I),Material,Volume*Fraction,ChildRadiusCm*.01,PositionM+OffsetM);
  if(Child)
  {
   Child->SetActorRotation(GetActorRotation()); Child->bFragment=true; Child->FractureDepth=FractureDepth+1; Child->InteriorMaterial=InteriorMaterial;
   Child->FragmentGrid=MoveTemp(ChunkGrid); Child->VoxelCellSizeCm=CellSize; Child->VoxelOriginCm=GridOrigin+FVector(MinCell)*CellSize-LocalCentre; Child->bVoxelSource=false;
   Child->FragmentGrid.InteriorAxis=Axis; Child->FragmentGrid.InteriorBoundary=CutPlane-MinCell[Axis];
   Child->TemperatureK=TemperatureK; Child->ChargeGameplay=ChargeGameplay*Fraction; Child->VelocityMs=VelocityMs;
   Child->FragmentMaterials.Add(Cast<UMaterialInterface>(SurfaceMaterial.TryLoad())?Cast<UMaterialInterface>(SurfaceMaterial.TryLoad()):MeshParts[0]->GetMaterial(0));
   UMaterialInterface* Interior=Cast<UMaterialInterface>(InteriorMaterial.TryLoad());
   Child->FragmentMaterials.Add(Interior?Interior:Child->FragmentMaterials[0].Get());
   Fragments.Add(Child);
  }
  if(!Child || !Child->BuildFragmentVisual()) break;
 }
 if(Fragments.Num()!=2)
 {
  for(auto* C:Fragments) { C->bActive=false; C->Destroy(); }
  Room->Items.SetNum(BeforeCount); return false;
 }
 double Sum=0, Stored=0; FVector Momentum=FVector::ZeroVector, Orbital=FVector::ZeroVector;
 for(auto* C:Fragments)
 {
  Sum+=C->MassKg; Momentum+=C->MassKg*C->VelocityMs;
  Stored+=C->ThermalEnergy()+C->KineticEnergy()+C->MassKg*RuneRoomSI::Gravity*(C->PositionM.Z-Room->OriginM.Z);
  Orbital+=FVector::CrossProduct(C->PositionM-PositionM,C->MassKg*C->VelocityMs);
 }
 const double ParentStore=ThermalEnergy()+KineticEnergy()+MassKg*RuneRoomSI::Gravity*(PositionM.Z-Room->OriginM.Z);
 if(!RuneRoomSI::Finite(Stored) || FMath::Abs(Stored-ParentStore)>.01+1.e-9*FMath::Abs(ParentStore) || Orbital.Size()>1.e-5*FMath::Max(1.,MassKg*VelocityMs.Size()) || FMath::Abs(Sum-MassKg)>1.e-5*MassKg || (Momentum-MassKg*VelocityMs).Size()>1.e-5*FMath::Max(1.,MassKg*VelocityMs.Size()))
 { for(auto* C:Fragments) { C->bActive=false; C->Destroy(); } Room->Items.SetNum(BeforeCount); return false; }
 const double Cost=FractureCost();
 Budget-=Cost; Room->Ledger.FractureJ+=Cost; Room->Ledger.MagicJ+=Cost; // explicit creation source, never residual funding
 bActive=false; SetActorHiddenInGame(true); SetActorEnableCollision(false);
 Diagnose(ERunePhysicsTestItemError::Fracture,ERunePhysicsTestItemPhase::Pass,TEXT("Two source-clipped closed convex solids"),TEXT("Exterior UV0/normals; planar interior; inherited momentum; SI sphere contacts unchanged"));
 return true;
}

bool ARunePhysicsTestItem::BuildConfiguredVisual()
{
 if (VisualMesh.IsNull()) { return false; }
 UStaticMesh* Mesh=Cast<UStaticMesh>(VisualMesh.TryLoad());
 if (!Mesh) { return false; }
 const FVector Extent=Mesh->GetBounds().BoxExtent;
 const double MaxExtent=Extent.GetMax();
 if (!FMath::IsFinite(MaxExtent) || MaxExtent<=0) { return false; }
 if (!AddPart(*VisualMesh.ToString(),FVector::ZeroVector,FVector(Radius*85/MaxExtent))) { return false; }
 if (UMaterialInterface* Mat=Cast<UMaterialInterface>(SurfaceMaterial.TryLoad())) MeshParts.Last()->SetMaterial(0,Mat);
 Diagnose(ERunePhysicsTestItemError::RoomAssets,ERunePhysicsTestItemPhase::Implemented,TEXT("Existing visual; provisional provenance/visual gate"),VisualMesh.ToString());
 Diagnose(ERunePhysicsTestItemError::InvalidGeometry,ERunePhysicsTestItemPhase::Implemented,TEXT("Query-only mesh; actor SI sphere collision fallback"),TEXT("No shared mesh collision mutation"));
 return true;
}
bool ARunePhysicsTestItem::BuildFragmentVisual()
{
 // Legacy dense fragment grids have no issued immutable source/generation binding.
 // Never reinterpret this as a child certificate or publish via a bulk static build.
 SetDiagnostic(ERunePhysicsTestItemError::Fracture,TEXT("Fragment snapshot transaction not enrolled"),TEXT("F2c descendant dispatch/publication required"));
 return false;
}

ARunePhysicsTestItem::FSourceRuntimeStatus ARunePhysicsTestItem::ReadSourceRuntimeStatus() const
{
 check(IsInGameThread());
 FSourceRuntimeStatus Out=SourceRuntime;
 if(SourcePreparation && Out.FirstFailure==ESourceCheckpoint::Count) Out.Preparation=SourcePreparation->RuntimeStatus();
 return Out;
}
void ARunePhysicsTestItem::CaptureSourceRuntime()
{
 if(SourcePreparation && SourceRuntime.FirstFailure==ESourceCheckpoint::Count)
  SourceRuntime.Preparation=SourcePreparation->RuntimeStatus();
}
void ARunePhysicsTestItem::SourceTransition(ESourceCheckpoint Checkpoint, ESourceRunState State, ESourceReason Reason, const TCHAR* Detail, bool bLog)
{
 check(IsInGameThread());
 const uint8 I=uint8(Checkpoint);
 if(SourceRuntime.FirstFailure!=ESourceCheckpoint::Count && State==ESourceRunState::PASS) return;
 if(SourceRuntime.Checkpoints[I]==State && SourceRuntime.Reasons[I]==Reason) return;
 CaptureSourceRuntime();
 SourceRuntime.Checkpoints[I]=State; SourceRuntime.Reasons[I]=Reason;
 if(State==ESourceRunState::PASS) SourceRuntime.LastSuccess=Checkpoint;
 if((State==ESourceRunState::FAIL || State==ESourceRunState::BLOCKED) && SourceRuntime.FirstFailure==ESourceCheckpoint::Count)
 {
  SourceRuntime.FirstFailure=Checkpoint;
  FCString::Strncpy(SourceRuntime.FirstFailureDetail,Detail,UE_ARRAY_COUNT(SourceRuntime.FirstFailureDetail));
 }
 static const TCHAR* const Labels[]={TEXT("SourcePreparation"),TEXT("SourceCertified"),TEXT("SourcePublication"),TEXT("DiagnosticExport"),
  TEXT("InputReceived"),TEXT("LoadoutResolved"),TEXT("ImpulseCommitted"),TEXT("PassiveStep"),TEXT("ContactRest"),TEXT("FracturePrepared"),TEXT("FractureCommitted"),TEXT("ChildrenActive")};
 static const TCHAR* const States[]={TEXT("NOT_IMPLEMENTED"),TEXT("NOT_RUN"),TEXT("RUNNING"),TEXT("PASS"),TEXT("FAIL"),TEXT("BLOCKED")};
 static const TCHAR* const Reasons[]={TEXT("None"),TEXT("ItemRejected"),TEXT("SourceRejected"),TEXT("Cancelled"),TEXT("WireBindingPending"),TEXT("WaterNotCertified"),TEXT("InputAuthenticated"),TEXT("LoadoutValidated"),TEXT("CastRejected"),TEXT("PaymentReserved"),TEXT("ImpulseApplied"),TEXT("PassiveStepAccepted"),TEXT("PassiveStepRejected"),TEXT("ContactRestAccepted"),TEXT("FracturePrepared"),TEXT("FractureCommitted"),TEXT("ChildrenActive")};
 if(bLog) UE_LOG(LogTemp,Log,TEXT("PHYSROOM_STAGE id=%s generation=%llu checkpoint=%s state=%s reason=%s source-stage=%d source-error=%d work=%lld voxel-bytes=%llu render-bytes=%llu detail=%s"),
  *StableId,SourceRuntime.Generation,Labels[I],States[uint8(State)],Reasons[uint8(Reason)],int32(SourceRuntime.Preparation.SourceStage),
  int32(SourceRuntime.Preparation.SourceError),SourceRuntime.Preparation.PreparationWork,SourceRuntime.Preparation.VoxelBytes,SourceRuntime.Preparation.RenderBytes,Detail);
}
bool ARunePhysicsTestItem::BeginRoomSource(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error,
 const RuneRoomVoxelSource::FIntersectionDiagnosticRequest* DiagnosticRequest)
{
 check(IsInGameThread());
 if(SourcePreparation && SourcePreparation->HasIntersectionDiagnostic())
 { Error=TEXT("occupied retained diagnostic holder"); SourceTransition(ESourceCheckpoint::DiagnosticExport,ESourceRunState::BLOCKED,ESourceReason::WireBindingPending,*Error); return false; }
 if(GeneratedOwner) { Error=TEXT("generated immutable owner requires separate lifecycle/transaction before source replacement"); SourceTransition(ESourceCheckpoint::SourcePreparation,ESourceRunState::BLOCKED,ESourceReason::ItemRejected,*Error); return false; }
 CancelRoomSource();
 SourceRuntime={}; SourceRuntime.Generation=RoomSourceGeneration;
 SourceTransition(ESourceCheckpoint::SourcePreparation,ESourceRunState::RUNNING);
 Error.Reset();
 ON_SCOPE_EXIT { if(!Error.IsEmpty()) SourceTransition(ESourceCheckpoint::SourcePreparation,ESourceRunState::FAIL,ESourceReason::ItemRejected,*Error); };
 if(Room) { Room->bSourcesReady=false; Room->SourceCursor=0; }
 if(MeshParts.Num()>1) { Error=TEXT("bounded prior visual count required"); return false; }
 if(!GetActorScale3D().Equals(FVector::OneVector))
 { Error=TEXT("canonical room actor scale required"); return false; }
 // NOT a resource budget guarantee: 64 KiB is descriptor admission only.
 // Original asset resident/native resource bytes remain unmeasured and unresolved.
 // Provisional accounting only: opaque native register timing, RSS
 // and resource gates remain T1/F2b; IsRegistered is not a GPU success proof.
 if(Budget->Reserve(RuneRoomSparseVoxel::EPool::Render,65536,PendingRenderCharge)!=RuneRoomSparseVoxel::EResult::Ok)
 { Error=TEXT("shared pending finite visual/native commit reservation"); return false; }
 TArray<FSoftObjectPath> Paths;
 if(!VisualMesh.IsNull()) Paths.Add(RoomAssetObjectPath(VisualMesh));
 if(!SurfaceMaterial.IsNull()) Paths.AddUnique(RoomAssetObjectPath(SurfaceMaterial));
 if(VisualMesh.IsNull() && Material!=EMaterialType::Wood && Material!=EMaterialType::Metal)
 { Error=TEXT("configured room mesh required; no stone substitution"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
 bRoomSourcePending=true; RoomJobGeneration=RoomSourceGeneration; RoomPrepStage=0; GeneratedRecord=0;
 if(!Paths.IsEmpty())
 {
  RoomLoadHandle=UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,FStreamableDelegate());
  if(!RoomLoadHandle) { Error=TEXT("async room acquisition rejected"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
 }
 SourcePreparation=RuneRoomSourcePreparation::FPreparation::CreateGuarded(Budget);
 if(DiagnosticRequest && (!SourcePreparation || !DiagnosticRequest->Binding.IsFrozenFixtureValidated() ||
    !SourcePreparation->RequestIntersectionDiagnostic(*DiagnosticRequest)))
 { Error=TEXT("controlled frozen-run diagnostic request rejected"); CancelRoomSource(); return false; }
 if(!SourcePreparation) { Error=TEXT("native Preparation preconstruction reservation"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
 return true;
}
bool ARunePhysicsTestItem::PumpRoomSource(int32 Limit, int32& Used, FString& Error)
{
 check(IsInGameThread()); Used=0; NativeCommitCalls=0;
 Error.Reset();
 ON_SCOPE_EXIT { if(!Error.IsEmpty() && SourceRuntime.FirstFailure==ESourceCheckpoint::Count)
  SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::ItemRejected,*Error); };
 if(Limit<=0 || Limit>RuneRoomVoxelSource::PumpUnits || !bRoomSourcePending || (!SourcePreparation && RoomPrepStage!=6))
 { Error=TEXT("room preparation pump state/limit"); return false; }
 const uint64 JobToken=RoomJobGeneration;
 const auto Current=[this,JobToken,&Error]()
 {
  if(IsRoomJobCurrent(JobToken)) return true;
  Error=TEXT("stale room source generation"); return false;
 };
 if(!Current()) return false; // Never cancel or publish a replacement job.
 while(Used<Limit && bRoomSourcePending)
 {
  if(!Current()) return false;
  if(RoomPrepStage==0)
  {
   ++Used;
   if(RoomLoadHandle && !RoomLoadHandle->HasLoadCompleted()) return true;
   if(!Current()) return false; // resolved asset belongs to this acquisition
   const FSoftObjectPath MaterialPath=RoomAssetObjectPath(SurfaceMaterial);
   const FSoftObjectPath MeshPath=RoomAssetObjectPath(VisualMesh);
   PendingSurface=SurfaceMaterial.IsNull()?nullptr:Cast<UMaterialInterface>(MaterialPath.ResolveObject());
   UE_LOG(LogTemp,Log,TEXT("PHYSROOM source-load id=%s material-config=%s material-object=%s mesh-config=%s mesh-object=%s handle=%d completed=%d material-resolved=%d"),
       *StableId,*SurfaceMaterial.ToString(),*MaterialPath.ToString(),*VisualMesh.ToString(),*MeshPath.ToString(),
       RoomLoadHandle.IsValid(),!RoomLoadHandle || RoomLoadHandle->HasLoadCompleted(),PendingSurface!=nullptr);
   if(!SurfaceMaterial.IsNull() && !PendingSurface)
   { Error=FString::Printf(TEXT("async material unavailable: configured=%s object=%s completed=%d"),*SurfaceMaterial.ToString(),*MaterialPath.ToString(),!RoomLoadHandle || RoomLoadHandle->HasLoadCompleted()); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   PendingSourceMesh=VisualMesh.IsNull()?nullptr:Cast<UStaticMesh>(MeshPath.ResolveObject());
   if(!VisualMesh.IsNull() && !PendingSourceMesh)
   { Error=TEXT("async configured source unavailable; no fallback"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   if(PendingSourceMesh)
   {
    const double Extent=PendingSourceMesh->GetBounds().BoxExtent.GetMax();
    if(!FMath::IsFinite(Extent) || Extent<=0)
    { Error=TEXT("async source bounds"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    PendingSourceTransform=FTransform(FQuat::Identity,FVector::ZeroVector,FVector(Radius*85/Extent));
    RoomPrepStage=3;
   }
   else
   {
    if(Material!=EMaterialType::Wood && Material!=EMaterialType::Metal)
    { Error=TEXT("explicit analytic solid material required"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    PendingGeneratedDescriptor.HalfExtentCm=Material==EMaterialType::Wood?
        FVector3f(18,18,75):FVector3f(12,12,50+8*VisualVariant);
    PendingGeneratedDescriptor.Revision=5;
    PendingSourceTransform=FTransform::Identity; RoomPrepStage=2;
   }
  }
  else if(RoomPrepStage==2)
  {
   ++Used;
   if(!SourcePreparation->BeginGeneratedRoom(*this,PendingGeneratedDescriptor,
       FTransform3f(PendingSourceTransform),Material,Error))
   { SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   SourceTransition(ESourceCheckpoint::SourceCertified,ESourceRunState::RUNNING);
   RoomPrepStage=4;
  }
  else if(RoomPrepStage==3)
  {
   ++Used;
   if(Material!=EMaterialType::Water)
   {
    const FString Asset=VisualMesh.IsNull()?FString::Printf(TEXT("room-analytic-prism-v5:%d:%d"),int32(Material),VisualVariant):VisualMesh.ToString();
    FGuid Guid;
#if WITH_EDITOR
    Guid=PendingSourceMesh->GetOutermost()->GetPersistentGuid();
#endif
    const uint64 Revision=VisualMesh.IsNull()?5:(uint64(FCrc::StrCrc32(*Asset))<<32)^uint64(GetTypeHash(Guid));
    if((!VisualMesh.IsNull() && !Guid.IsValid()) || !Revision ||
       !SourcePreparation->BeginRoom(*this,PendingSourceMesh,FTransform3f(PendingSourceTransform),Asset,Material,Revision,Error))
    { if(Error.IsEmpty()) Error=TEXT("current independent revision unavailable"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   }
   SourceTransition(ESourceCheckpoint::SourceCertified,ESourceRunState::RUNNING);
   RoomPrepStage=4;
  }
  else if(RoomPrepStage==4)
  {
   if(Material!=EMaterialType::Water)
   {
    int32 N=0;
    const int32 Remaining=Limit-Used;
    if(Remaining<=0) return true;
    if(!SourcePreparation->Pump(Remaining,N,Error)) { SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    if(IConsoleVariable* Trace=IConsoleManager::Get().FindConsoleVariable(TEXT("r.PhysicsRoom.SourcePumpTrace"));
       Trace && Trace->GetInt()!=0)
    {
     static int64 PreparationTraceCalls=0;
     const int64 Call=++PreparationTraceCalls;
     if(Call<=16 || Call%256==0 || SourcePreparation->State()==RuneRoomSourcePreparation::EState::Ready || !Error.IsEmpty())
     { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_SOURCE_PREPARATION call=%lld used=%d remaining=%d state=%u error=%s %s"),Call,N,Remaining,uint32(SourcePreparation->State()),*Error,*SourcePreparation->ProgressDiagnostic()); GLog->Flush(); }
    }
    Used+=N;
    if(SourcePreparation->State()!=RuneRoomSourcePreparation::EState::Ready) return true;
   }
   else ++Used;
   SourceTransition(ESourceCheckpoint::SourcePreparation,ESourceRunState::PASS);
   if(Material!=EMaterialType::Water && SourcePreparation->Published())
    SourceTransition(ESourceCheckpoint::SourceCertified,ESourceRunState::PASS);
   else SourceTransition(ESourceCheckpoint::SourceCertified,ESourceRunState::BLOCKED,ESourceReason::WaterNotCertified,TEXT("water path has no source certificate"));
   SourceTransition(ESourceCheckpoint::SourcePublication,ESourceRunState::RUNNING);
   RoomPrepStage=5;
  }
  else if(RoomPrepStage==5)
  {
   ++Used;
   if(!Current()) return false; // preparation snapshot ownership
   const auto Ready=Material==EMaterialType::Water?RuneRoomSourcePreparation::FPublished():SourcePreparation->Published();
   const double NewMass=Ready?Ready->GetMassProperties().MassKg:MassKg;
   if(Material!=EMaterialType::Water && (!Ready || !Ready->GetSnapshot() || !Ready->GetAccuracy().bVerified || !RuneRoomSI::Finite(NewMass) || NewMass<=0))
   { Error=TEXT("certified source-density mass required before visual commit"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   const FVector Center=Ready?FVector(Ready->GetMassProperties().COMLocalM):FVector::ZeroVector;
   const FVector Origin=CertifiedSource?GetActorLocation()-GetActorQuat().RotateVector(SourceCenterLocalM*100):GetActorLocation();
   if(PendingGeneratedDescriptor.Valid())
   {
    if(!Room || !Ready->IsIssuedFor(*Room,*this) || !RuneRoomSI::VectorFinite(Center))
    { Error=TEXT("issued generated original required"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    const FVector WorldCenter=Origin+GetActorQuat().RotateVector(Center*100);
    if(!RuneRoomSI::VectorFinite(WorldCenter))
    { Error=TEXT("generated SI center required"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    CommittedSourceTransform=PendingSourceTransform; CommittedSourceCenterLocalM=Center;
    CommittedGeneratedDescriptor=PendingGeneratedDescriptor;
    CertifiedSource=Ready; RoomCells=Ready->GetSnapshot(); SourceCenterLocalM=Center;
    SetActorLocation(WorldCenter,false); PositionM=WorldCenter*.01;
    Volume=Ready->GetSupport().Volume; MassKg=NewMass;
    if(!AdoptCertifiedRigidMass()) { Error=TEXT("certified rigid adoption failed"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    bRoomSourcePending=false; bRoomSourceInvalidated=false; bRoomVisualReady=false; bActive=false;
    if(PendingRenderCharge.GetBytes()<GeneratedMetadataBytes)
    { Error=TEXT("generated metadata must be prepaid before allocation"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    auto Mapping=MakeShared<RuneRoomMeshJobs::FMapping>();
    Mapping->OriginalRoot=RoomCells;
    for(int32 Section=0;Section<256;++Section)
    {
     RuneRoomSourceMaterial::FDeclaration D;
     if(Ready->GetMaterials().Resolve(uint8(Section),D))
     { Mapping->Sections[Section].bDeclared=true; Mapping->Sections[Section].MaterialKey=D.FractureId; }
    }
    auto Token=MakeShared<RuneRoomMeshJobs::FRevisionToken>(); Token->Generation=RoomSourceGeneration;
    RuneRoomMeshJobs::FInput Input; Input.Snapshot=RoomCells; Input.Mapping=Mapping; Input.Token=Token;
    Input.Generation=RoomSourceGeneration; Input.Revision=RoomCells->Revision();
    Input.OriginM=FVector(Ready->GetCanonicalLatticeSI().OriginMeters())-Center;
    Input.CellSizeM=FVector(Ready->GetCanonicalLatticeSI().CellSizeMeters());
    TArray<UMaterialInterface*> Bindings; Bindings.Init(PendingSurface,RuneRoomRenderAdapter::SectionSlots);
    if(sizeof(RuneRoomMeshJobs::FMapping)+sizeof(RuneRoomMeshJobs::FRevisionToken)+
        2*uint64(Bindings.GetAllocatedSize())+6*RuneRoomSparseVoxel::AllocationAllowance>PendingRenderCharge.GetBytes())
    { Error=TEXT("generated metadata allocator exceeds prepaid capacity"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    if(!BeginGeneratedVisual(Input,Bindings,Error,0)) { SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
    bRoomSourcePending=true; RoomPrepStage=6;
    PendingSourceMesh=nullptr; PendingSurface=nullptr;
    ResetSourcePreparation(); PendingRenderCharge.Reset();
    if(RoomLoadHandle) RoomLoadHandle->ReleaseHandle(); RoomLoadHandle.Reset();
    RefreshLabel(); return true;
   }
   PendingVisual=NewObject<UStaticMeshComponent>(this);
   if(!PendingVisual) { Error=TEXT("pending visual allocation"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   AddInstanceComponent(PendingVisual); PendingVisual->SetupAttachment(GetRootComponent());
   PendingVisual->SetVisibility(false); PendingVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
   PendingVisual->SetStaticMesh(PendingSourceMesh); PendingVisual->SetRelativeTransform(PendingSourceTransform);
   PendingVisual->SetRelativeLocation(PendingSourceTransform.GetLocation()-Center*100);
   if(PendingSurface) PendingVisual->SetMaterial(0,PendingSurface);
   if(!Current()) return false;
#if WITH_DEV_AUTOMATION_TESTS
   if(RoomRegistrationGateForTest)
   {
    const bool Allowed=RoomRegistrationGateForTest();
    if(!Current()) return false;
    if(!Allowed) { Error=TEXT("injected native registration failure"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   }
#endif
   ++NativeCommitCalls;
   PendingVisual->RegisterComponent();
   if(!Current()) return false;
   if(!PendingVisual->IsRegistered()) { Error=TEXT("finite native render registration failed"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   const FVector WorldCenter=Origin+GetActorQuat().RotateVector(Center*100);
   if(!RuneRoomSI::VectorFinite(Center) || !RuneRoomSI::VectorFinite(WorldCenter) || MeshParts.Num()>1)
   { Error=TEXT("transaction finite frame/prior visual count"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   PendingVisual->SetCollisionResponseToAllChannels(ECR_Ignore); PendingVisual->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
   PendingVisual->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
   if(!Current()) return false; // last gate before source/frame/visual publication
   CommittedGeneratedDescriptor={};
   CommittedSourceTransform=PendingSourceTransform;
   CommittedVisualTransform=PendingSourceTransform;
   CommittedVisualTransform.SetTranslation(PendingSourceTransform.GetTranslation()-Center*100);
   CommittedSourceCenterLocalM=Center;
   SetActorLocation(WorldCenter,false);
   PendingVisual->SetRelativeLocation_Direct(CommittedVisualTransform.GetTranslation());
   PendingVisual->UpdateComponentToWorld();
   PendingVisual->SetVisibility(true);
   for(UStaticMeshComponent* Part:MeshParts) if(Part) Part->DestroyComponent();
   MeshParts.Reset(); MeshParts.Add(PendingVisual); PendingVisual=nullptr;
   CertifiedSource=Ready; RoomCells=Ready?Ready->GetSnapshot():RuneRoomSparseVoxel::FSource(); SourceCenterLocalM=Center;
   PositionM=WorldCenter*.01; if(Ready) Volume=Ready->GetSupport().Volume; MassKg=NewMass;
   if(Material==EMaterialType::Water) { AdmittedWaterMassKg=MassKg; AdmittedWaterVolumeM3=Volume; }
   if(Ready && !AdoptCertifiedRigidMass()) { Error=TEXT("certified rigid adoption failed"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
   CommittedRenderCharge=MoveTemp(PendingRenderCharge);
   bRoomSourcePending=false; bRoomSourceInvalidated=false; bRoomVisualReady=true; bActive=true;
   SourceTransition(ESourceCheckpoint::SourcePublication,ESourceRunState::PASS);
   PendingSourceMesh=nullptr; PendingSurface=nullptr; ResetSourcePreparation(); PendingGeometryCharge.Reset();
   if(RoomLoadHandle) RoomLoadHandle->ReleaseHandle(); RoomLoadHandle.Reset();
   RefreshLabel(); return true;
  }
  else if(RoomPrepStage==6)
  {
   ++Used;
   const auto M=GeneratedOwner?GeneratedOwner->Mesh.Status():RuneRoomMeshJobs::EStatus::Cancelled;
   const auto R=GeneratedOwner?GeneratedOwner->Render.State():RuneRoomRenderAdapter::EState::Cancelled;
   if(!GeneratedOwner || GeneratedOwner->bShutdown || M==RuneRoomMeshJobs::EStatus::Failed ||
       M==RuneRoomMeshJobs::EStatus::Stale || M==RuneRoomMeshJobs::EStatus::Cancelled ||
       R==RuneRoomRenderAdapter::EState::Failed || R==RuneRoomRenderAdapter::EState::Stale ||
       R==RuneRoomRenderAdapter::EState::Cancelled || R==RuneRoomRenderAdapter::EState::Retiring ||
       R==RuneRoomRenderAdapter::EState::Retired)
   {
    Error=FString::Printf(TEXT("initial generated publication terminal mesh=%d render=%d"),int32(M),int32(R));
    SetDiagnostic(ERunePhysicsTestItemError::InvalidGeometry,Error,TEXT("cancelled owner retained in lifecycle bank"));
    SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false;
   }
   return true;
  }
  else { Error=TEXT("room preparation invalid stage"); SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),ESourceRunState::FAIL,ESourceReason::SourceRejected,*Error); CancelRoomSource(); return false; }
 }
 return true;
}
void ARunePhysicsTestItem::CancelRoomSource()
{
 check(IsInGameThread());
 CaptureSourceRuntime();
 if(SourceRuntime.FirstFailure==ESourceCheckpoint::Count &&
    (SourceRuntime.Checkpoints[uint8(ESourceCheckpoint::SourcePreparation)]==ESourceRunState::RUNNING || bRoomSourcePending))
  SourceTransition(RoomPrepStage>=5?ESourceCheckpoint::SourcePublication:(RoomPrepStage==4?ESourceCheckpoint::SourceCertified:ESourceCheckpoint::SourcePreparation),
   ESourceRunState::BLOCKED,ESourceReason::Cancelled,TEXT("source attempt cancelled before completion"));
 // Revoke logical payer/funding before callback-bearing native visual changes.
 if(Room) Room->RevokeItemCastAuthority(*this);
 AdmittedWaterMassKg=0; AdmittedWaterVolumeM3=0;
 // Source invalidation cancels ALL, including committed visuals. Keep bank charges.
 if(GeneratedVisual) GeneratedVisual->SetVisibility(false);
 if(GeneratedOwner) { RetireGeneratedOwner(*this,GeneratedOwner); GeneratedOwner=nullptr; }
 ++RoomSourceGeneration; RoomJobGeneration=0; bRoomSourceInvalidated=true;
 if(RoomLoadHandle) { RoomLoadHandle->CancelHandle(); RoomLoadHandle->ReleaseHandle(); RoomLoadHandle.Reset(); }
 if(SourcePreparation) SourcePreparation->Cancel();
 ResetSourcePreparation(); PendingDescription.Reset(); PendingGeneratedDescriptor={};
 if(PendingVisual) { PendingVisual->DestroyComponent(); PendingVisual=nullptr; }
 PendingSourceMesh=nullptr; PendingSurface=nullptr; PendingRenderCharge.Reset(); PendingGeometryCharge.Reset();
 bRoomSourcePending=false; RoomPrepStage=0;
}

void ARunePhysicsTestItem::ResetSourcePreparation()
{
 if(SourcePreparation && !SourcePreparation->HasIntersectionDiagnostic())
 { RuneRoomSourcePreparation::FPreparation::DestroyGuarded(SourcePreparation); }
}
bool ARunePhysicsTestItem::TakeIntersectionDiagnostic(RuneRoomVoxelSource::FIntersectionDiagnosticHandle& Out)
{
 if(!SourcePreparation) return false;
 const bool Taken=SourcePreparation->TakeIntersectionDiagnostic(Out);
 // The forwarded method has returned before holder destruction.
 if(Taken) SourceTransition(ESourceCheckpoint::DiagnosticExport,ESourceRunState::PASS);
 else if(SourcePreparation->HasIntersectionDiagnostic())
  SourceTransition(ESourceCheckpoint::DiagnosticExport,ESourceRunState::BLOCKED,ESourceReason::WireBindingPending,TEXT("diagnostic retained; production wire binding pending"));
 if(Taken && !SourcePreparation->IsActive()) ResetSourcePreparation();
 return Taken;
}
bool ARunePhysicsTestItem::DiscardIntersectionDiagnostic()
{
 if(!SourcePreparation) return true;
 if(!SourcePreparation->DiscardIntersectionDiagnostic()) return false;
 if(!SourcePreparation->IsActive()) ResetSourcePreparation();
 return true;
}
ARunePhysicsTestItem::~ARunePhysicsTestItem()
{
 if(SourcePreparation) SourcePreparation->DiscardIntersectionDiagnostic();
 RuneRoomSourcePreparation::FPreparation::DestroyGuarded(SourcePreparation);
}
void ARunePhysicsTestItem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
 CancelRoomSource();
 DiscardIntersectionDiagnostic(); // Explicit prepaid drain at world teardown, before holder destruction.
 if(GeneratedOwner) { RetireGeneratedOwner(*this,GeneratedOwner); GeneratedOwner=nullptr; }
 CommittedRenderCharge.Reset();
 CertifiedSource.Reset(); RoomCells.Reset();
 bRoomVisualReady=false;
 Super::EndPlay(EndPlayReason);
}
bool ARunePhysicsTestItem::BeginGeneratedVisual(const RuneRoomMeshJobs::FInput& Input,
 const TArray<UMaterialInterface*>& Bindings,FString& Error,uint64 InPhysicalTransactionId)
{
 check(IsInGameThread());
 if(RuneRoomGeneratedLifecycle::Bank().ClockStopped()) { Error=TEXT("lifecycle paused maintenance"); return false; }
 // Exact original or privately-issued descendant certificate admission.
 if((bDescendantSource && InPhysicalTransactionId==0) || GeneratedOwner || !Input.Mapping || !Input.Snapshot || !Input.Token || !Room || !Room->SourceBudget || !CertifiedSource || bRoomSourceInvalidated ||
    bRoomSourcePending || !CertifiedSource->IsIssuedFor(*Room,*this) ||
    !CertifiedSource->ValidateFracture(RoomCells,CertifiedSource->GetMaterials(),
        FVector(CertifiedSource->GetCanonicalLatticeSI().OriginMeters()),FVector(CertifiedSource->GetCanonicalLatticeSI().CellSizeMeters())) ||
    Input.Token->Generation!=RoomSourceGeneration || Input.Snapshot!=RoomCells || Input.Mapping->OriginalRoot!=CertifiedSource->GetOriginalRoot() ||
    Input.Generation!=RoomSourceGeneration || Bindings.Num()!=RuneRoomRenderAdapter::SectionSlots ||
    Input.CellSizeM!=FVector(CertifiedSource->GetCanonicalLatticeSI().CellSizeMeters()) ||
    Input.OriginM!=FVector(CertifiedSource->GetCanonicalLatticeSI().OriginMeters())-SourceCenterLocalM ||
    Input.Rotation!=FQuat::Identity || !GetActorScale3D().Equals(FVector::OneVector))
 { Error=TEXT("immutable original certificate/local recentered frame required"); return false; }
 if(Input.Revision!=Input.Snapshot->Revision())
 { Error=TEXT("generated snapshot revision mismatch"); return false; }
 if(PendingRenderCharge.GetBytes()<GeneratedMetadataBytes)
 { Error=TEXT("generated prepaid metadata transfer required"); return false; }
 for(int32 Section=0;Section<256;++Section)
 {
  RuneRoomSourceMaterial::FDeclaration D;
  const bool Declared=CertifiedSource->GetMaterials().Resolve(uint8(Section),D);
  if(Input.Mapping->Sections[Section].bDeclared!=Declared ||
      (Declared && Input.Mapping->Sections[Section].MaterialKey!=D.FractureId))
  { Error=TEXT("generated exact material mapping required"); return false; }
 }
 for(int32 Slot=0;Slot<GeneratedOwnerSlots;++Slot) if(!RuneRoomGeneratedLifecycle::Bank().Get(Slot))
 {
  RuneRoomSparseVoxel::FReservation OwnerCharge;
  if(Room->SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Render,sizeof(FRuneGeneratedVisualOwner)+
       RuneRoomSparseVoxel::AllocationAllowance,OwnerCharge)!=RuneRoomSparseVoxel::EResult::Ok)
  { Error=TEXT("generated owner capacity"); return false; }
  auto VisualOwner=MakeUnique<FRuneGeneratedVisualOwner>(Room->SourceBudget.ToSharedRef());
  VisualOwner->Charge=MoveTemp(OwnerCharge);
  VisualOwner->Item=this; VisualOwner->Generation=RoomSourceGeneration; VisualOwner->Bindings=Bindings;
  VisualOwner->PhysicalTransactionId=InPhysicalTransactionId;
  VisualOwner->Certificate=CertifiedSource; VisualOwner->Mapping=Input.Mapping; VisualOwner->Token=Input.Token;
  if(sizeof(RuneRoomMeshJobs::FMapping)+sizeof(RuneRoomMeshJobs::FRevisionToken)+
      uint64(Bindings.GetAllocatedSize())+uint64(VisualOwner->Bindings.GetAllocatedSize())+
      6*RuneRoomSparseVoxel::AllocationAllowance>PendingRenderCharge.GetBytes())
  { Error=TEXT("generated retained metadata allocator capacity"); return false; }
  if(!VisualOwner->Mesh.Begin(Input)) { Error=TEXT("generated mesh admission"); return false; }
  // Admission runs outside frame pumping. After successful Begin, transfer ownership
  // FIRST so a Dirty refusal cannot cascade the source graph via a local destructor.
  VisualOwner->MetadataCharge=MoveTemp(PendingRenderCharge);
  auto* RawOwner=VisualOwner.Get();
  TUniquePtr<RuneRoomGeneratedLifecycle::IOwner> Retained=MoveTemp(VisualOwner);
  if(RuneRoomGeneratedLifecycle::Bank().Admit(Retained)==INDEX_NONE)
  {
   // Admission is synchronously GT; phase was gated before mesh Begin.
   Error=TEXT("generated lifecycle admission refused"); return false;
  }
  GeneratedOwner=RawOwner;
  const FIntVector D=Input.Snapshot->Dimensions();
  for(int32 Z=0;Z<(D.Z+15)/16;++Z) for(int32 Y=0;Y<(D.Y+15)/16;++Y) for(int32 X=0;X<(D.X+15)/16;++X)
   if(!GeneratedOwner->Mesh.Dirty(FIntVector(X,Y,Z),false))
   { RetireGeneratedOwner(*this,GeneratedOwner); GeneratedOwner=nullptr; Error=TEXT("generated dirty admission; lifecycle bank retained"); return false; }
  return true;
 }
 RuneRoomGeneratedLifecycle::RequestMaintenance();
 Error=TEXT("bounded renderer lifecycle bank full; paused maintenance requested"); return false;
}
void ARunePhysicsTestItem::AbortGeneratedReplacement()
{
 if(!GeneratedOwner) return;
 GeneratedOwner->Mesh.Cancel(); GeneratedOwner->Render.AbortReplacement();
}
void ARunePhysicsTestItem::PumpGeneratedVisual(int32& MeshAllowance,int32& CompletionAllowance,
 int32& CpuAllowance,uint32& UploadAllowance,bool& AsyncAllowance)
{
 using namespace RuneRoomRenderAdapter;
 auto* O=GeneratedOwner; if(!O || O->bShutdown) return;
 if(O->Generation!=RoomSourceGeneration || bRoomSourceInvalidated || !O->Certificate ||
    !O->Certificate->ValidateFracture(RoomCells,O->Certificate->GetMaterials(),
        FVector(O->Certificate->GetCanonicalLatticeSI().OriginMeters()),FVector(O->Certificate->GetCanonicalLatticeSI().CellSizeMeters())))
 {
  if(GeneratedVisual) GeneratedVisual->SetVisibility(false);
  RetireGeneratedOwner(*this,O); GeneratedOwner=nullptr; return;
 }
 if(MeshAllowance>0 && CompletionAllowance>0 &&
    (O->Mesh.Status()==RuneRoomMeshJobs::EStatus::Running || O->Mesh.IsCleaning()))
 {
  // Accepted kernel envelope: <=1 completion/call at shared <=4096 work.
  int32 U=0,C=0; O->Mesh.Pump(MeshAllowance,U,C);
  check(U<=MeshAllowance && C<=1 && C<=CompletionAllowance);
  if(IConsoleVariable* Trace=IConsoleManager::Get().FindConsoleVariable(TEXT("r.PhysicsRoom.SourcePumpTrace"));
     Trace && Trace->GetInt()!=0)
  {
   static int64 TraceCalls=0;
   const int64 Call=++TraceCalls;
   if(Call<=32 || Call%256==0 || O->Mesh.Status()!=RuneRoomMeshJobs::EStatus::Running)
   { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_MESH_JOB call=%lld used=%d completed=%d %s"),Call,U,C,*O->Mesh.ProgressDiagnostic()); GLog->Flush(); }
  }
  MeshAllowance-=U; CompletionAllowance-=C;
 }
 if(!O->bAdmitted && O->Mesh.Status()==RuneRoomMeshJobs::EStatus::Ready &&
    O->Generation==RoomSourceGeneration && !bRoomSourceInvalidated)
 {
  O->bAdmitted=true;
  const bool bRenderBegin=O->Render.Begin(O->Mesh.Output(),O->Bindings,O->PhysicalTransactionId);
  if(!bRenderBegin) O->Render.AbortReplacement();
 }
 if(CpuAllowance>0 && (O->Render.State()==RuneRoomRenderAdapter::EState::Cpu || O->Render.State()==RuneRoomRenderAdapter::EState::Upload))
 {
  int32 U=0;
  // Consume whole shared upload allotment conservatively, even if no bytes enqueued.
  const auto RenderAfterCpu=O->Render.PumpCpu(CpuAllowance,U,UploadAllowance); CpuAllowance-=U; UploadAllowance=0;
 }
 // CommitIfCurrent itself calls Poll. Never also call Poll in that frame.
 if(AsyncAllowance && O->bAdmitted)
 {
  AsyncAllowance=false;
  if(O->Render.State()==RuneRoomRenderAdapter::EState::Ready && O->Generation==RoomSourceGeneration && !bRoomSourceInvalidated)
  {
   if(!GeneratedVisual)
   {
    GeneratedVisual=NewObject<URuneRoomGeneratedMeshComponent>(this);
    AddInstanceComponent(GeneratedVisual); GeneratedVisual->SetupAttachment(GetRootComponent());
    GeneratedVisual->SetRelativeTransform(FTransform::Identity); GeneratedVisual->SetVisibility(false);
    GeneratedVisual->RegisterComponent();
   }
   if(GeneratedVisual->IsRegistered() && O->Render.CommitIfCurrent(*GeneratedVisual))
   {
    // Same source revision is now visual AND query bundle. Parent untouched until fence commit.
    GeneratedVisual->SetVisibility(!bGeneratedTransactionHidden); bRoomVisualReady=true; bActive=!bGeneratedTransactionHidden;
    if(RoomPrepStage==6) { SourceTransition(ESourceCheckpoint::SourcePublication,ESourceRunState::PASS); bRoomSourcePending=false; PendingGeneratedDescriptor={}; RoomPrepStage=0; }
    for(UStaticMeshComponent* Part:MeshParts) if(Part)
    { Part->SetVisibility(false); Part->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
   }
  }
  else O->Render.Poll();
  // Retirement has a separate fixed metadata stage quota, one global owner/frame.
  O->Render.Retirement();
 }
}
bool ARunePhysicsTestItem::ReleaseGeneratedAtLifecycleBoundary()
{
 // Compatibility request seam only: ordinary callers cannot release graphs.
 RuneRoomGeneratedLifecycle::RequestMaintenance();
 return RuneRoomGeneratedLifecycle::Bank().Occupied()==0;
}
bool ARunePhysicsTestItem::TraceGeneratedBundle(const RuneRoomRenderAdapter::FPublication& Bundle,
 const FTransform& LocalToWorld,const FVector& StartCm,const FVector& EndCm,
 double& Fraction,FVector& Normal,uint32& MaterialKey)
{
 if(!Bundle || !Bundle->Current() || !Bundle->Source || !LocalToWorld.GetScale3D().Equals(FVector::OneVector)) return false;
 const auto& I=Bundle->Source->Input;
 const FVector Start=I.Rotation.UnrotateVector(LocalToWorld.InverseTransformPosition(StartCm)*.01-I.OriginM)/I.CellSizeM;
 const FVector End=I.Rotation.UnrotateVector(LocalToWorld.InverseTransformPosition(EndCm)*.01-I.OriginM)/I.CellSizeM;
 const FVector Delta=End-Start; const FIntVector D=I.Snapshot->Dimensions();
 if(Start.ContainsNaN() || End.ContainsNaN() || Delta.IsNearlyZero()) return false;
 double Enter=0,Exit=1; int32 EnterAxis=INDEX_NONE; double EnterSign=0;
 for(int32 A=0;A<3;++A)
 {
  if(FMath::Abs(Delta[A])<1.e-12) { if(Start[A]<0 || Start[A]>=D[A]) return false; continue; }
  double T0=(0-Start[A])/Delta[A],T1=(D[A]-Start[A])/Delta[A]; const double Sign=Delta[A]>0 ? -1 : 1;
  if(T0>T1) Swap(T0,T1);
  if(T0>Enter) { Enter=T0; EnterAxis=A; EnterSign=Sign; }
  Exit=FMath::Min(Exit,T1); if(Enter>Exit) return false;
 }
 FVector P=Start+Delta*Enter;
 FIntVector Cell;
 for(int32 A=0;A<3;++A) Cell[A]=FMath::Clamp(FMath::FloorToInt(P[A]+(Delta[A]<0 ? -1.e-9 : 1.e-9)),0,D[A]-1);
 int32 HitAxis=EnterAxis; double HitSign=EnterSign,T=Enter;
 // Grid DDA max crossings <=Dx+Dy+Dz+3 <=259, independent of occupancy.
 for(int32 Step=0;Step<D.X+D.Y+D.Z+3;++Step)
 {
  RuneRoomSparseVoxel::FCell V;
  if(!I.Snapshot->Read(Cell,V)) return false;
  if(V.bOccupied)
  {
   uint64 Root=0; uint8 Section=0;
   if(!I.Snapshot->MaterialIdentity(Cell,Root,Section) || !I.Mapping->Sections[Section].bDeclared) return false;
   Fraction=T; FVector N=FVector::ZeroVector;
   if(HitAxis!=INDEX_NONE) N[HitAxis]=HitSign; else N=-Delta.GetSafeNormal();
   Normal=LocalToWorld.TransformVectorNoScale(I.Rotation.RotateVector(N)).GetSafeNormal();
   MaterialKey=I.Mapping->Sections[Section].MaterialKey; return true;
  }
  double Next=Exit+1; int32 Axis=INDEX_NONE;
  for(int32 A=0;A<3;++A) if(FMath::Abs(Delta[A])>=1.e-12)
  {
   const double Boundary=Delta[A]>0 ? Cell[A]+1 : Cell[A];
   const double Crossing=(Boundary-Start[A])/Delta[A];
   if(Crossing<Next) { Next=Crossing; Axis=A; }
  }
  if(Axis==INDEX_NONE || Next>Exit) return false;
  Cell[Axis]+=Delta[Axis]>0 ? 1 : -1; T=Next; HitAxis=Axis; HitSign=Delta[Axis]>0 ? -1 : 1;
 }
 return false;
}
bool ARunePhysicsTestItem::TraceGeneratedVisibility(const FVector& StartCm,const FVector& EndCm,
 double& Fraction,FVector& Normal,uint32& MaterialKey) const
{
 if(!GeneratedOwner || GeneratedOwner->bShutdown || bRoomSourceInvalidated ||
    GeneratedOwner->Generation!=RoomSourceGeneration || !GeneratedVisual || !GeneratedVisual->IsVisible()) return false;
 return TraceGeneratedBundle(GeneratedVisual->QueryBundle(),GeneratedVisual->GetComponentTransform(),StartCm,EndCm,Fraction,Normal,MaterialKey);
}



bool ARunePhysicsTestItem::BeginDescendantRender(uint64 InPhysicalTransactionId,FString& Error)
{
 if(!InPhysicalTransactionId || !bDescendantSource || !bGeneratedTransactionHidden || !CertifiedSource || !Room || !Room->SourceBudget) { Error=TEXT("physical transaction identity required for descendant render"); return false; }
 if(Room->SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Render,GeneratedMetadataBytes,
      PendingRenderCharge)!=RuneRoomSparseVoxel::EResult::Ok) { Error=TEXT("descendant metadata reservation"); return false; }
 auto Mapping=MakeShared<RuneRoomMeshJobs::FMapping>(); Mapping->OriginalRoot=CertifiedSource->GetOriginalRoot();
 TArray<UMaterialInterface*> Bindings; Bindings.SetNumZeroed(RuneRoomRenderAdapter::SectionSlots);
 for(int32 S=0;S<256;++S)
 {
  RuneRoomSourceMaterial::FDeclaration D;
  if(!CertifiedSource->GetMaterials().Resolve(uint8(S),D)) continue;
  Mapping->Sections[S]={true,D.FractureId};
  // Reuse retained original section bindings only; no sync asset lookup/fallback.
  if(!FragmentMaterials.IsValidIndex(S) || !IsValid(FragmentMaterials[S]))
  { Error=TEXT("retained section binding unavailable"); PendingRenderCharge.Reset(); return false; }
  Bindings[S*2]=FragmentMaterials[S]; Bindings[S*2+1]=FragmentMaterials[S];
 }
 auto Token=MakeShared<RuneRoomMeshJobs::FRevisionToken>(); Token->Generation=RoomSourceGeneration;
 RuneRoomMeshJobs::FInput Input; Input.Snapshot=RoomCells; Input.Mapping=Mapping; Input.Token=Token;
 Input.Generation=RoomSourceGeneration; Input.Revision=RoomCells->Revision();
 Input.OriginM=FVector(CertifiedSource->GetCanonicalLatticeSI().OriginMeters())-SourceCenterLocalM;
 Input.CellSizeM=FVector(CertifiedSource->GetCanonicalLatticeSI().CellSizeMeters());
 return BeginGeneratedVisual(Input,Bindings,Error,InPhysicalTransactionId);
}
bool ARunePhysicsTestItem::DescendantRenderReady() const
{
 return bGeneratedTransactionHidden && bRoomVisualReady && GeneratedOwner && !GeneratedOwner->bShutdown &&
  GeneratedVisual && GeneratedVisual->IsRegistered() && GeneratedOwner->Render.QueryBundle() &&
  GeneratedOwner->Render.QueryBundle()->Current() && GeneratedOwner->Render.QueryBundle()->Source->Input.Snapshot==RoomCells;
}
bool ARunePhysicsTestItem::DescendantRenderFailed() const
{
 if(!GeneratedOwner || GeneratedOwner->bShutdown) return true;
 const auto M=GeneratedOwner->Mesh.Status(); const auto S=GeneratedOwner->Render.State();
 return M==RuneRoomMeshJobs::EStatus::Failed || M==RuneRoomMeshJobs::EStatus::Cancelled || M==RuneRoomMeshJobs::EStatus::Stale ||
  S==RuneRoomRenderAdapter::EState::Failed || S==RuneRoomRenderAdapter::EState::Cancelled || S==RuneRoomRenderAdapter::EState::Stale ||
  S==RuneRoomRenderAdapter::EState::Retiring || S==RuneRoomRenderAdapter::EState::Retired;
}
void ARunePhysicsTestItem::PublishDescendantRender()
{
 check(DescendantRenderReady());
 bGeneratedTransactionHidden=false; SetActorHiddenInGame(false); GeneratedVisual->SetVisibility(true); bActive=true;
}

bool ARunePhysicsTestItem::CopyDescendantBindings(ARunePhysicsTestItem& Child) const
{
 Child.FragmentMaterials.SetNumZeroed(256);
 if(GeneratedOwner && !GeneratedOwner->bShutdown && GeneratedOwner->Bindings.Num()==RuneRoomRenderAdapter::SectionSlots)
 { for(int32 I=0;I<256;++I) Child.FragmentMaterials[I]=GeneratedOwner->Bindings[I*2]; return true; }
 if(FragmentMaterials.Num()>0)
 { for(int32 I=0;I<FMath::Min(256,FragmentMaterials.Num());++I) Child.FragmentMaterials[I]=FragmentMaterials[I]; return true; }
 if(MeshParts.Num()!=1 || !MeshParts[0]) return false;
 for(int32 I=0;I<FMath::Min(256,MeshParts[0]->GetNumMaterials());++I) Child.FragmentMaterials[I]=MeshParts[0]->GetMaterial(I);
 return true;
}

bool ARunePhysicsTestItem::ReadFiniteWaterCastFrame() const
{
 const auto Expected=FRuneRoomMaterial::For(EMaterialType::Water);
 return Material==EMaterialType::Water && bActive && Room && AdmittedWaterMassKg>0 &&
  MassKg==AdmittedWaterMassKg && Volume==AdmittedWaterVolumeM3 &&
  Profile.Density==Expected.Density && Profile.SpecificHeat==Expected.SpecificHeat && Profile.Valid() &&
  RuneRoomSI::VectorFinite(PositionM) && RuneRoomSI::VectorFinite(VelocityMs) &&
  GetActorScale3D().Equals(FVector::OneVector) && !GetActorQuat().ContainsNaN();
}

#if WITH_DEV_AUTOMATION_TESTS
FString ARunePhysicsTestItem::SourceReadinessDiagnosticForTest() const
{
 const auto* O=GeneratedOwner;
 const auto Bundle=O?O->Render.QueryBundle():RuneRoomRenderAdapter::FPublication();
 return FString::Printf(TEXT("id=%s mesh=%s material=%s stage=%d pending=%d invalidated=%d ready=%d active=%d load=%d completed=%d surface=%d preparation=%d certificate=%d accuracy=%d mass=%g generated-descriptor=%d owner=%d admitted=%d shutdown=%d mesh-state=%d render-state=%d render-work=%llu publication=%d native=%d resources-ready=%d outstanding=%d visual=%d registered=%d lifecycle=%d occupied=%d epoch=%llu reasons=%s"),
  *StableId,*VisualMesh.ToString(),*SurfaceMaterial.ToString(),RoomPrepStage,bRoomSourcePending,bRoomSourceInvalidated,IsRoomSourceReady(),bActive,
  RoomLoadHandle.IsValid(),RoomLoadHandle && RoomLoadHandle->HasLoadCompleted(),PendingSurface!=nullptr,
  SourcePreparation?int32(SourcePreparation->State()):-1,CertifiedSource.IsValid(),CertifiedSource && CertifiedSource->GetAccuracy().bVerified,MassKg,
  PendingGeneratedDescriptor.Valid() || CommittedGeneratedDescriptor.Valid(),O!=nullptr,O && O->bAdmitted,O && O->bShutdown,
  O?int32(O->Mesh.Status()):-1,O?int32(O->Render.State()):-1,O?O->Render.Work():0,
  Bundle.IsValid(),Bundle && Bundle->Resources->IsNative(),Bundle && Bundle->Resources->Ready(),Bundle?int32(Bundle->Resources->Outstanding()):-1,
  GeneratedVisual!=nullptr,GeneratedVisual && GeneratedVisual->IsRegistered(),int32(RuneRoomGeneratedLifecycle::Bank().State()),
  RuneRoomGeneratedLifecycle::Bank().Occupied(),RuneRoomGeneratedLifecycle::Bank().Epoch(),
  *(DiagnosticSummary()+TEXT(" ")+(SourcePreparation?SourcePreparation->ProgressDiagnostic():TEXT("certifier=not-started-or-published"))));
}
#endif
