#pragma once
#include "RuneAggregateSI.h"
#include <array>

// Value-only authority for whole registered bodies. Not a Chaos ownership adapter.
// Caller serializes access at a physics-safe boundary and transfers the component
// out of simulation only as part of that boundary. Never destroys an owning actor.
namespace RuneCaptureSI {
using namespace RuneAggregateSI;
constexpr std::size_t Capacity=32;
struct FSource {
 std::uint64_t Id=0, Generation=0;
 FBody Body;
 bool Eligible=false, Alive=true, Counted=true;
 std::uint64_t CapturedBy=0;
};
struct FWorld {
 std::uint64_t Revision=0, LastOperation=0, FieldId=0;
 bool Active=true;
 FVector FixedOriginM;
 std::array<FSource,Capacity> Sources{};
 std::size_t SourceCount=0, CapturedCount=0;
 FState Aggregate;
};
enum class EFault { None, AfterPrepare, AfterValidate, BeforeCommit };
struct FRequest {
 std::uint64_t FieldId=0, Operation=0;
 std::array<std::uint64_t,Capacity> Ids{}, Generations{};
 std::size_t Count=0;
 double RequiredInternalJ=0;
};
// Deterministic arbitration must be run over the complete eligible field set,
// independent of callback ordering. Zero is not a field identity.
inline std::uint64_t Winner(const std::uint64_t* Fields,std::size_t Count) {
 if (!Fields || Count==0 || Count>Capacity) return 0;
 std::uint64_t R=UINT64_MAX;
 for (std::size_t I=0;I<Count;++I) { if (!Fields[I]) return 0; R=std::min(R,Fields[I]); }
 return R;
}
// Conservative whole-shape admission using world-space outer AABB supplied by
// the registry (not COM or sampled vertices). Enclosing all AABB corners in the
// sphere proves inclusion of the shape, but may reject a valid rotated shape.
struct FAdmission {
 FVector BoundsMinM, BoundsMaxM, FieldCenterM;
 double FieldRadiusM=0;
 bool Simulated=false, Welded=false, Attached=false, Skeletal=false;
 bool Terrain=false, NestedOwnership=false, UniformFamily=false;
};
inline bool WholeShapeInside(const FAdmission& A) {
 if (!A.Simulated || A.Welded || A.Attached || A.Skeletal || A.Terrain ||
     A.NestedOwnership || !A.UniformFamily || !Finite(A.BoundsMinM) ||
     !Finite(A.BoundsMaxM) || !Finite(A.FieldCenterM) ||
     !Finite(A.FieldRadiusM) || A.FieldRadiusM<=0) return false;
 const double Lo[]={A.BoundsMinM.X,A.BoundsMinM.Y,A.BoundsMinM.Z};
 const double Hi[]={A.BoundsMaxM.X,A.BoundsMaxM.Y,A.BoundsMaxM.Z};
 const double C[]={A.FieldCenterM.X,A.FieldCenterM.Y,A.FieldCenterM.Z};
 double D[3];
 for (int I=0;I<3;++I) {
  if (Lo[I]>Hi[I]) return false;
  D[I]=std::max(std::abs(Lo[I]-C[I]),std::abs(Hi[I]-C[I]));
  if (!Finite(D[I])) return false;
 }
 // hypot avoids overflow from squared distances or radius squared.
 const double Distance=std::hypot(D[0],D[1],D[2]);
 return Finite(Distance) && Distance<=A.FieldRadiusM;
}
// Bind a registry observation to one exact source incarnation. The caller must
// provide the COMPLETE eligible field set and fresh enclosing bounds under the
// same serialized boundary as registry mutation. This does not discover fields.
// Rejected observations are transactional; accepted refreshes invalidate receipts.
inline bool BindEligibility(FWorld& W,std::uint64_t Id,std::uint64_t Generation,
 const FAdmission& Admission,const std::uint64_t* Fields,std::size_t FieldCount) {
 if (!W.Active || !W.FieldId || !Id || W.Revision==UINT64_MAX ||
     W.SourceCount>Capacity) return false;
 FSource* Source=nullptr;
 for (std::size_t I=0;I<W.SourceCount;++I) if (W.Sources[I].Id==Id) {
  if (Source) return false;
  Source=&W.Sources[I];
 }
 if (!Source || Source->Generation!=Generation || !Source->Alive ||
     !Source->Counted || Source->CapturedBy) return false;
 if (FieldCount>Capacity || (FieldCount && !Fields)) return false;
 const auto Selected=FieldCount ? Winner(Fields,FieldCount) : 0;
 if (FieldCount && !Selected) return false;
 // Admission for another field center must revoke, not certify this authority.
 // Exact equality is intentional: registry must use the authoritative SI origin,
 // not an independently rounded copy or a moving/free-center observation.
 const bool SameCenter=Admission.FieldCenterM.X==W.FixedOriginM.X &&
     Admission.FieldCenterM.Y==W.FixedOriginM.Y &&
     Admission.FieldCenterM.Z==W.FixedOriginM.Z;
 Source->Eligible=Selected==W.FieldId && SameCenter && WholeShapeInside(Admission);
 ++W.Revision;
 return true;
}
struct FFieldObservation {
 std::uint64_t Id=0;
 FVector CenterM;
 double RadiusM=0;
 bool Active=true;
};
// Caller supplies the complete bounded registry snapshot under serialization.
// Bounds/shape flags are shared across fields; centers/radii come from registry.
inline bool BindObservedFields(FWorld& W,std::uint64_t Id,std::uint64_t Generation,
 const FAdmission& Shape,const FFieldObservation* Fields,std::size_t Count) {
 if (Count>Capacity || (Count && !Fields)) { return false; }
 std::array<std::uint64_t,Capacity> Eligible{};
 std::size_t N=0;
 FAdmission Own=Shape;
 bool FoundOwn=false;
 for (std::size_t I=0;I<Count;++I) {
  const auto& F=Fields[I];
  if (!F.Id || !Finite(F.CenterM) || !Finite(F.RadiusM) || F.RadiusM<=0) { return false; }
  for (std::size_t J=0;J<I;++J) {
   if (Fields[J].Id==F.Id) { return false; }
  }
  FAdmission A=Shape;
  A.FieldCenterM=F.CenterM;
  A.FieldRadiusM=F.RadiusM;
  if (F.Id==W.FieldId) {
   FoundOwn=true;
   Own=A;
   if (!F.Active) { Own.Simulated=false; }
  }
  if (F.Active && WholeShapeInside(A)) { Eligible[N++]=F.Id; }
 }
 if (!FoundOwn) { Own.Simulated=false; }
 return BindEligibility(W,Id,Generation,Own,Eligible.data(),N);
}
// Complete admission refresh for all live, uncaptured sources of one authority.
// Atomic publication prevents a late stale observation from partially revoking
// or admitting earlier bodies. This is not cross-authority ownership transfer.
struct FSourceObservation {
 std::uint64_t Id=0, Generation=0;
 FAdmission Shape;
};
inline bool BindRegistrySnapshot(FWorld& W,const FSourceObservation* Sources,
 std::size_t SourceCount,const FFieldObservation* Fields,std::size_t FieldCount) {
 if (!W.Active || !W.FieldId || W.SourceCount>Capacity ||
     W.Revision==UINT64_MAX || SourceCount>Capacity ||
     (SourceCount && !Sources) || !Finite(W.FixedOriginM)) return false;
 std::size_t Expected=0;
 for (std::size_t I=0;I<W.SourceCount;++I) {
  const auto& S=W.Sources[I];
  if (!S.Id) return false;
  for (std::size_t J=0;J<I;++J) if (W.Sources[J].Id==S.Id) return false;
  if (S.Alive && S.Counted && !S.CapturedBy) ++Expected;
 }
 if (SourceCount!=Expected) return false;
 // Validate the shared field set even when no source observations exist.
 if (FieldCount>Capacity || (FieldCount && !Fields)) return false;
 for (std::size_t I=0;I<FieldCount;++I) {
  const auto& F=Fields[I];
  if (!F.Id || !Finite(F.CenterM) || !Finite(F.RadiusM) || F.RadiusM<=0) return false;
  for (std::size_t J=0;J<I;++J) if (Fields[J].Id==F.Id) return false;
 }
 FWorld Staged=W;
 for (std::size_t I=0;I<SourceCount;++I) {
  for (std::size_t J=0;J<I;++J) if (Sources[J].Id==Sources[I].Id) return false;
  // Each helper validates against the same original revision. The complete
  // snapshot publishes exactly one revision, even near counter exhaustion.
  Staged.Revision=W.Revision;
  if (!BindObservedFields(Staged,Sources[I].Id,Sources[I].Generation,
                          Sources[I].Shape,Fields,FieldCount)) return false;
 }
 Staged.Revision=W.Revision+1;
 W=Staged;
 return true;
}
inline bool RegisterSource(FWorld& W,std::uint64_t Id,std::uint64_t Generation,
 const FBody& Body) {
 if (!W.Active || !W.FieldId || !Id || !Generation || W.SourceCount>=Capacity ||
     W.Revision==UINT64_MAX || !Finite(W.FixedOriginM)) { return false; }
 for (std::size_t I=0;I<W.SourceCount;++I) {
  if (W.Sources[I].Id==Id) { return false; }
 }
 FState Validated; FReceipt Receipt;
 if (!Merge(&Body,1,W.FixedOriginM,0,1,Validated,Receipt)) { return false; }
 FSource Source;
 Source.Id=Id;
 Source.Generation=Generation;
 Source.Body=Body;
 W.Sources[W.SourceCount]=Source;
 ++W.SourceCount;
 ++W.Revision;
 return true;
}
// Retire an uncaptured registry incarnation on unload. Captured ownership needs
// a separate release transaction; silently dropping captured mass is forbidden.
inline bool RetireSource(FWorld& W,std::uint64_t Id,std::uint64_t Generation) {
 if (!W.Active || !W.FieldId || !Id || W.SourceCount>Capacity ||
     W.Revision==UINT64_MAX || Generation==UINT64_MAX) return false;
 FSource* Source=nullptr;
 for (std::size_t I=0;I<W.SourceCount;++I) if (W.Sources[I].Id==Id) {
  if (Source) return false;
  Source=&W.Sources[I];
 }
 if (!Source || Source->Generation!=Generation || !Source->Alive ||
     !Source->Counted || Source->CapturedBy) return false;
 Source->Alive=false;
 Source->Counted=false;
 Source->Eligible=false;
 ++Source->Generation;
 ++W.Revision;
 return true;
}
inline bool RefreshSource(FWorld& W,std::uint64_t Id,std::uint64_t Generation,
 const FBody& Body) {
 if (!W.Active || !W.FieldId || !Id || W.SourceCount>Capacity ||
     W.Revision==UINT64_MAX || Generation==UINT64_MAX) return false;
 FSource* Source=nullptr;
 for (std::size_t I=0;I<W.SourceCount;++I) if (W.Sources[I].Id==Id) {
  if (Source) return false;
  Source=&W.Sources[I];
 }
 if (!Source || Source->Generation!=Generation || !Source->Alive ||
     !Source->Counted || Source->CapturedBy) return false;
 FState Validated; FReceipt Receipt;
 if (!Merge(&Body,1,W.FixedOriginM,0,1,Validated,Receipt)) return false;
 Source->Body=Body;
 Source->Eligible=false;
 ++Source->Generation;
 ++W.Revision;
 return true;
}
// One complete registry sample publishes motion AND admission together. Input
// generations refer to the old incarnations; successful publication advances
// each observed generation once and the authority revision exactly once.
struct FLiveSourceObservation {
 std::uint64_t Id=0, Generation=0;
 FBody Body;
 FAdmission Shape;
};
inline bool RefreshRegistrySnapshot(FWorld& W,const FLiveSourceObservation* Sources,
 std::size_t Count,const FFieldObservation* Fields,std::size_t FieldCount) {
 if (!W.Active || !W.FieldId || W.SourceCount>Capacity ||
     W.Revision==UINT64_MAX || Count>Capacity || (Count && !Sources)) return false;
 FWorld Staged=W;
 std::array<FSourceObservation,Capacity> Admission{};
 for (std::size_t I=0;I<Count;++I) {
  for (std::size_t J=0;J<I;++J) if (Sources[J].Id==Sources[I].Id) return false;
  Staged.Revision=W.Revision;
  const auto& S=Sources[I];
  if (!RefreshSource(Staged,S.Id,S.Generation,S.Body)) return false;
  Admission[I]={S.Id,S.Generation+1,S.Shape};
 }
 Staged.Revision=W.Revision;
 if (!BindRegistrySnapshot(Staged,Admission.data(),Count,Fields,FieldCount)) return false;
 W=Staged;
 return true;
}
class FTransaction {
 FWorld Candidate;
 // A receipt belongs to one stable authority instance, not an equal value copy.
 const FWorld* Authority=nullptr;
 std::uint64_t Revision=0;
 bool Prepared=false;
public:
 FTransaction() = default;
 FTransaction(const FTransaction&) = delete;
 FTransaction& operator=(const FTransaction&) = delete;
 FTransaction(FTransaction&&) = delete;
 FTransaction& operator=(FTransaction&&) = delete;
 void Cancel() { Prepared=false; }
 // Admission (whole shape inside boundary, non-welded/unattached supported family)
 // is certified by the external registry, not inferred from COM containment here.
 bool Prepare(const FWorld& W,const FRequest& Q,EFault Fault=EFault::None) {
  Prepared=false;
  if (!W.Active || !W.FieldId || Q.FieldId!=W.FieldId || W.Revision==UINT64_MAX ||
      W.SourceCount>Capacity || W.CapturedCount>Capacity || Q.Count==0 || Q.Count>Capacity ||
      !Q.Operation || Q.Operation<=W.LastOperation || !Finite(Q.RequiredInternalJ) || Q.RequiredInternalJ<0 ||
      !Finite(W.FixedOriginM)) return false;
  FWorld R=W;
  for (std::size_t I=0;I<Q.Count;++I) {
   for (std::size_t J=0;J<I;++J) if (Q.Ids[I]==Q.Ids[J]) return false;
   FSource* S=nullptr;
   for (std::size_t J=0;J<R.SourceCount;++J) if (R.Sources[J].Id==Q.Ids[I]) {
    if (S) return false; S=&R.Sources[J];
   }
   if (!S || !S->Id || !S->Alive || !S->Counted || !S->Eligible || S->CapturedBy ||
       S->Generation!=Q.Generations[I] || S->Generation==UINT64_MAX) return false;
   S->Counted=false; S->CapturedBy=Q.FieldId; ++S->Generation; ++R.CapturedCount;
  }
  FBody Bodies[Capacity]; std::size_t N=0;
  for (std::size_t I=0;I<R.SourceCount;++I) {
   const auto& S=R.Sources[I];
   if (S.CapturedBy) {
    if (S.CapturedBy!=R.FieldId || S.Counted || !S.Alive || N==Capacity) return false;
    Bodies[N++]=S.Body;
   }
  }
  if (N!=R.CapturedCount || N==0) return false;
  // Uniform-family slice. Retaining original constituents avoids re-ingesting a
  // mixed summary or losing unresolved relative kinetic energy on later capture.
  for (std::size_t I=1;I<N;++I) if (Bodies[I].MaterialId!=Bodies[0].MaterialId) return false;
  FState A; FReceipt Receipt;
  if (!Merge(Bodies,N,W.FixedOriginM,0,1,A,Receipt)) return false;
  // Rebuilding constituents must not restore internal energy previously spent.
  const double Spent=W.Aggregate.Ledger.SpentInternalJ;
  if (!Finite(Spent) || Spent<0 || !Finite(Spent+Q.RequiredInternalJ) || A.Aggregate.Body.InternalJ<Spent+Q.RequiredInternalJ) return false;
  A.Aggregate.Body.InternalJ-=Spent+Q.RequiredInternalJ;
  A.Ledger=W.Aggregate.Ledger; A.Ledger.SpentInternalJ+=Q.RequiredInternalJ;
  if (!ValidLedger(A.Ledger) || W.Aggregate.Generation==UINT64_MAX) return false;
  A.Generation=W.Aggregate.Generation+1; A.LastOperationId=Q.Operation;
  R.Aggregate=A; R.LastOperation=Q.Operation; R.Revision=W.Revision+1;
  if (Fault==EFault::AfterPrepare) return false;
  Candidate=R; Authority=&W; Revision=W.Revision; Prepared=true; return true;
 }
 // Adapter runs under one exclusive physics-safe authority boundary.
 // Validate is read-only; failed Suspend leaves its source unchanged.
 // Restore must be noexcept and restore exact motion/collision/ownership state.
 // Publish is noexcept, discards rollback tokens and never destroys actors.
 // No observers or authority mutations may interleave this call.
 // Establishing that engine boundary is the adapter's responsibility.
 template<class TTransfer>
 bool CommitTransferred(FWorld& W,TTransfer& Transfer,EFault Fault=EFault::None) {
  // An exception after an earlier suspension would bypass rollback. All adapter
  // callbacks must therefore report failure by return value, never by throwing.
  static_assert(noexcept(Transfer.Validate(W.Sources[0])), "Validate must not throw");
  static_assert(noexcept(Transfer.Suspend(W.Sources[0])), "Suspend must not throw");
  static_assert(noexcept(Transfer.Restore(W.Sources[0])), "Restore must not throw");
  static_assert(noexcept(Transfer.Publish()), "Publish must not throw");
  if (!Prepared) return false;
  Prepared=false;
  if (&W!=Authority || !W.Active || W.Revision!=Revision || W.FieldId!=Candidate.FieldId) return false;
  std::array<std::size_t,Capacity> Changed{}; std::size_t N=0;
  for (std::size_t I=0;I<W.SourceCount;++I) {
   if (W.Sources[I].Counted && !Candidate.Sources[I].Counted) {
    if (!Transfer.Validate(W.Sources[I])) return false;
    Changed[N++]=I;
   }
  }
  if (!N || Fault==EFault::AfterValidate) return false;
  std::size_t Suspended=0;
  auto Rollback=[&]() noexcept {
   while (Suspended) Transfer.Restore(W.Sources[Changed[--Suspended]]);
  };
  for (std::size_t I=0;I<N;++I) {
   if (!Transfer.Suspend(W.Sources[Changed[I]])) { Rollback(); return false; }
   ++Suspended;
  }
  if (Fault==EFault::BeforeCommit) { Rollback(); return false; }
  W=Candidate;
  Transfer.Publish();
  return true;
 }
 // Irreversible adapter: Reserve enumerates fresh links and reserves ALL resources
 // for the complete batch, without mutation. A false result is cleaned by Abort.
 // ReleaseAndConsume may sever links, so it MUST be genuinely infallible (not
 // just noexcept). No allocation, UObject access, callbacks or stale handles.
 // Caller holds the exclusive physics authority boundary throughout this call.
 // Cancellation/unload and link mutation must be serialized before Reserve.
 // No rollback is claimed after ReleaseAndConsume starts. Outside endpoints
 // survive; adapter must account joint energy/reaction in its reserved ledger.
 template<class TTransfer>
 bool CommitReserved(FWorld& W,TTransfer& Transfer,EFault Fault=EFault::None) {
  static_assert(noexcept(Transfer.Reserve(W, static_cast<const std::size_t*>(nullptr), std::size_t{})), "Reserve must not throw");
  static_assert(noexcept(Transfer.Abort()), "Abort must not throw");
  static_assert(noexcept(Transfer.ReleaseAndConsume()), "ReleaseAndConsume must not throw");
  if (!Prepared) return false;
  Prepared=false;
  if (&W!=Authority || !W.Active || W.Revision!=Revision || W.FieldId!=Candidate.FieldId) return false;
  std::array<std::size_t,Capacity> Changed{};
  std::size_t N=0;
  for (std::size_t I=0;I<W.SourceCount;++I)
   if (W.Sources[I].Counted && !Candidate.Sources[I].Counted) Changed[N++]=I;
  if (!N) return false;
  if (!Transfer.Reserve(W,Changed.data(),N)) { Transfer.Abort(); return false; }
  if (Fault==EFault::AfterValidate || Fault==EFault::BeforeCommit) {
   Transfer.Abort(); return false;
  }
  // First irreversible action; only fixed-size value publication follows.
  Transfer.ReleaseAndConsume();
  W=Candidate;
  return true;
 }
 // All authority mutations, including cancel/unload/body revision, MUST advance
 // Revision. No writes to live state occur before the final assignment.
 bool Commit(FWorld& W,EFault Fault=EFault::None) {
  if (!Prepared) return false;
  Prepared=false;
  if (&W!=Authority || !W.Active || W.Revision!=Revision || W.FieldId!=Candidate.FieldId) return false;
  if (Fault==EFault::AfterValidate || Fault==EFault::BeforeCommit) return false;
  W=Candidate; return true;
 }
};
inline bool Invalidate(FWorld& W) {
 if (W.Revision==UINT64_MAX) return false;
 ++W.Revision; W.Active=false; return true;
}
}
