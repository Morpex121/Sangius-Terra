#pragma once
// Included after the SI primitives. Pure bounded value transactions, no ownership transfer.
namespace RuneAggregateSI {
 enum class ESourceMode { Free, Fixed };
 struct FComposition { std::uint32_t MaterialId=0; double MassKg=0; };
 struct FSourceLedger {
  double WorkOnMatterJ=0, PotentialChangeJ=0, ParameterWorkJ=0, SpentInternalJ=0;
  double FreeSourceKineticChangeJ=0;
  FVector FreeSourceImpulse, FreeSourceAngularImpulse, SupportImpulse, SupportAngularImpulse;
  // All angular impulses are about the state's Aggregate.OriginM.
 };
 struct FState {
  FAggregate Aggregate;
  FComposition Composition[128]; std::size_t CompositionCount=0;
  std::uint64_t Generation=0, LastOperationId=0;
  FSourceLedger Ledger;
 };
 struct FReceipt { std::uint64_t OperationId=0, GenerationBefore=0, GenerationAfter=0; };
 struct FSourceExchange {
  ESourceMode Mode=ESourceMode::Free;
  double WorkOnMatterJ=0, DeltaMatterKineticJ=0, DeltaFreeSourceKineticJ=0;
  double PotentialBeforeJ=0, PotentialAfterJ=0, ParameterWorkJ=0;
  FVector MatterImpulse, MatterAngularImpulse, AngularOriginM;
 };
 inline bool Next(const FState& S,std::uint64_t Generation,std::uint64_t Op) {
  return S.Generation==Generation && Generation!=UINT64_MAX && Op>S.LastOperationId;
 }
 inline bool ValidLedger(const FSourceLedger& L) {
  return Finite(L.FreeSourceKineticChangeJ)&&Finite(L.WorkOnMatterJ)&&Finite(L.PotentialChangeJ)&&Finite(L.ParameterWorkJ)&&Finite(L.SpentInternalJ)&&L.SpentInternalJ>=0&&Finite(L.FreeSourceImpulse)&&Finite(L.FreeSourceAngularImpulse)&&Finite(L.SupportImpulse)&&Finite(L.SupportAngularImpulse);
 }
 inline void Commit(FState& S,FState R,std::uint64_t Op,FReceipt& Receipt) {
  Receipt={Op,S.Generation,S.Generation+1}; R.Generation=S.Generation+1; R.LastOperationId=Op; S=R;
 }
 // Material-id zero is forbidden on input bodies. A mixed aggregate uses zero only as
 // a summary tag; the authoritative positive species masses live in Composition.
 // Merge is initialization only: caller must explicitly supply every constituent.
 inline bool Merge(const FBody* B,std::size_t N,FVector Origin,std::uint64_t Generation,std::uint64_t Op,FState& S,FReceipt& Receipt) {
  if (!Next(S,Generation,Op)||S.Generation!=0||!B||N==0||N>128) return false;
  FBody Homogeneous[128]; FState R;
  for (std::size_t i=0;i<N;++i) {
   double K; if (!Kinetic(B[i],K)) return false;
   Homogeneous[i]=B[i]; Homogeneous[i].MaterialId=1;
   std::size_t j=0; for (;j<R.CompositionCount;++j) if (R.Composition[j].MaterialId==B[i].MaterialId) break;
   if (j==R.CompositionCount) R.Composition[R.CompositionCount++]={B[i].MaterialId,0};
   R.Composition[j].MassKg+=B[i].MassKg;
   if (!Finite(R.Composition[j].MassKg)) return false;
  }
  if (!Combine(Homogeneous,N,Origin,R.Aggregate)) return false;
  R.Aggregate.Body.MaterialId=R.CompositionCount==1?R.Composition[0].MaterialId:0;
  Commit(S,R,Op,Receipt); return true;
 }
 // This validates and records an exchange ALREADY applied by an integrator; it does
 // not apply forces or deposit heat. Static fixed-source conservative work = -delta potential. Free source
 // kinetic change is included separately in the total energy balance.
 // ParameterWork is the signed external activation/profile-change energy. Free
 // source receives opposite impulses; fixed support receives them instead.
 inline bool ApplySource(FState& S,std::uint64_t Generation,std::uint64_t Op,const FSourceExchange& X,FReceipt& Receipt) {
  if (!Next(S,Generation,Op)||S.Generation==0||!Finite(X.DeltaFreeSourceKineticJ)||!Finite(X.WorkOnMatterJ)||!Finite(X.DeltaMatterKineticJ)||!Finite(X.PotentialBeforeJ)||!Finite(X.PotentialAfterJ)||!Finite(X.ParameterWorkJ)||!Finite(X.MatterImpulse)||!Finite(X.MatterAngularImpulse)||!Finite(X.AngularOriginM)) return false;
  if (X.Mode!=ESourceMode::Free&&X.Mode!=ESourceMode::Fixed) return false;
  const double D=X.PotentialAfterJ-X.PotentialBeforeJ;
  if (X.Mode==ESourceMode::Fixed && X.DeltaFreeSourceKineticJ!=0) return false;
  const double Balance=X.WorkOnMatterJ+X.DeltaFreeSourceKineticJ+D-X.ParameterWorkJ;
  const double T=1e-12*std::max({1.,std::abs(X.WorkOnMatterJ),std::abs(D),std::abs(X.ParameterWorkJ),std::abs(X.DeltaFreeSourceKineticJ)});
  if (!Finite(D)||!Finite(Balance)||!Finite(T)||std::abs(Balance)>T||std::abs(X.DeltaMatterKineticJ-X.WorkOnMatterJ)>T) return false;
  FState R=S; auto& L=R.Ledger;
  L.FreeSourceKineticChangeJ+=X.DeltaFreeSourceKineticJ; L.WorkOnMatterJ+=X.WorkOnMatterJ; L.PotentialChangeJ+=D; L.ParameterWorkJ+=X.ParameterWorkJ;
  const FVector Reaction=X.MatterImpulse*(-1);
  const FVector Torque=(X.MatterAngularImpulse+Cross(X.AngularOriginM-S.Aggregate.OriginM,X.MatterImpulse))*(-1);
  if (X.Mode==ESourceMode::Free) {L.FreeSourceImpulse=L.FreeSourceImpulse+Reaction; L.FreeSourceAngularImpulse=L.FreeSourceAngularImpulse+Torque;}
  else {L.SupportImpulse=L.SupportImpulse+Reaction; L.SupportAngularImpulse=L.SupportAngularImpulse+Torque;}
  if (!ValidLedger(L)) return false;
  Commit(S,R,Op,Receipt); return true;
 }
 inline bool SpendInternal(FState& S,std::uint64_t Generation,std::uint64_t Op,double WorkJ,FReceipt& Receipt) {
  if (!Next(S,Generation,Op)||S.Generation==0||!Finite(WorkJ)||WorkJ<0||!Finite(S.Aggregate.Body.InternalJ)||S.Aggregate.Body.InternalJ<WorkJ) return false;
  FState R=S; R.Aggregate.Body.InternalJ-=WorkJ; R.Ledger.SpentInternalJ+=WorkJ;
  if (!ValidLedger(R.Ledger)) return false;
  Commit(S,R,Op,Receipt); return true;
 }
}
