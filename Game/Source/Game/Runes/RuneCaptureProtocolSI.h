#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

// Value-only GT/PT ownership protocol. Engine adapters own proxy handles and
// enqueue/callback lifetimes; this state machine never calls UObject or Chaos.
namespace RuneCaptureProtocolSI {
enum class EPhase : std::uint8_t {
 Idle, Prepared, Reserved, Quiescing, Released, ReleasedUnconfirmed, Finalized, Aborted, Failed
};
enum class EResult : std::uint8_t {
 Ok, InvalidState, StaleGeneration, CapacityExceeded, ReserveFailed,
 QuiesceFailed, ReleaseFailed, AckFailed, Cancelled, Unload
};
constexpr std::size_t MaxLinks = 32;
struct FLinkToken {
 std::uint64_t Id=0, Generation=0, OutsideBodyId=0;
};
struct FRequest {
 std::uint64_t OperationId=0, SourceId=0, SourceGeneration=0;
 std::uint64_t FieldGeneration=0, SceneGeneration=0;
};
struct FReceipt {
 std::uint64_t OperationId=0, SourceId=0, SourceGeneration=0;
 std::uint64_t FieldGeneration=0, SceneGeneration=0, Revision=0;
 std::array<FLinkToken,MaxLinks> Links{};
 std::size_t LinkCount=0;
 EPhase Phase=EPhase::Idle;
 bool SourceQuiesced=false, AckReceived=false, CancelRequested=false;
};

// Adapter contract: every method must be noexcept, bounded and idempotent by
// operation id. Reserve owns resources before mutation; Quiesce prevents further
// source/field/link mutations; ReleaseAtPhysicsBoundary performs only PT-safe
// handle release and records endpoint/reaction data. Acknowledge verifies GT
// proxy retirement before Finalize publishes aggregate ownership exactly once.
template<class TAdapter>
class FTransfer {
 FReceipt R{};
 bool HasReceipt=false;
 static_assert(noexcept(std::declval<TAdapter&>().Reserve(std::declval<const FRequest&>(),
               std::declval<const FLinkToken*>(),std::size_t{},std::declval<std::uint64_t&>())),
               "Reserve must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().Quiesce(std::declval<const FRequest&>())),
               "Quiesce must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().ReleaseAtPhysicsBoundary(std::declval<const FRequest&>(),
               std::declval<const FLinkToken*>(),std::size_t{})),
               "ReleaseAtPhysicsBoundary must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().Acknowledge(std::declval<const FRequest&>(),
               std::declval<std::uint64_t>())), "Acknowledge must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().Finalize(std::declval<const FRequest&>(),
               std::declval<std::uint64_t>())), "Finalize must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().Abort(std::declval<const FRequest&>(),
               std::declval<std::uint64_t>())), "Abort must be noexcept");
 static_assert(noexcept(std::declval<TAdapter&>().RestoreQuiesced(std::declval<const FRequest&>())),
               "RestoreQuiesced must be noexcept");
 FRequest Request{};
 std::uint64_t Token=0;
 void Fail() noexcept { R.Phase=EPhase::Failed; HasReceipt=false; }
public:
 FTransfer() noexcept = default;
 // A transfer is the unique owner of its reservation and irreversible receipt.
 // Even moving is unsafe while queued GT/PT callbacks reference this address.
 FTransfer(const FTransfer&) = delete;
 FTransfer& operator=(const FTransfer&) = delete;
 FTransfer(FTransfer&&) = delete;
 FTransfer& operator=(FTransfer&&) = delete;
 const FReceipt& Receipt() const noexcept { return R; }
 bool CanPrepare() const noexcept {
  return R.Phase==EPhase::Idle || R.Phase==EPhase::Finalized || R.Phase==EPhase::Aborted;
 }
 EResult Prepare(const FRequest& Q,const FLinkToken* Links,std::size_t Count,
                 std::uint64_t CurrentRevision) noexcept {
  if (!CanPrepare() || !Q.OperationId || !Q.SourceId || !Q.SourceGeneration ||
      !Q.FieldGeneration || !Q.SceneGeneration || !CurrentRevision ||
      (Count && !Links) || Count>MaxLinks) return EResult::InvalidState;
  for(std::size_t I=0;I<Count;++I) {
   if (!Links[I].Id || !Links[I].Generation) return EResult::StaleGeneration;
   for(std::size_t J=0;J<I;++J) if (Links[J].Id==Links[I].Id) return EResult::InvalidState;
  }
  Request=Q; Token=0; R=FReceipt{}; R.OperationId=Q.OperationId; R.SourceId=Q.SourceId;
  R.SourceGeneration=Q.SourceGeneration; R.FieldGeneration=Q.FieldGeneration;
  R.SceneGeneration=Q.SceneGeneration; R.Revision=CurrentRevision;
  for(std::size_t I=0;I<Count;++I) R.Links[I]=Links[I];
  R.LinkCount=Count; R.Phase=EPhase::Prepared; HasReceipt=true; return EResult::Ok;
 }
 EResult Reserve(TAdapter& A,std::uint64_t CurrentRevision) noexcept {
  if (!HasReceipt || R.Phase!=EPhase::Prepared) return EResult::InvalidState;
  if (CurrentRevision!=R.Revision) { Fail(); return EResult::StaleGeneration; }
  if (!A.Reserve(Request,R.Links.data(),R.LinkCount,Token)) { Fail(); return EResult::ReserveFailed; }
  R.Phase=EPhase::Reserved; return EResult::Ok;
 }
 EResult Quiesce(TAdapter& A,std::uint64_t CurrentRevision) noexcept {
  if (!HasReceipt || R.Phase!=EPhase::Reserved) return EResult::InvalidState;
  if (CurrentRevision!=R.Revision || R.CancelRequested) return Cancel(A);
  if (!A.Quiesce(Request)) { A.Abort(Request,Token); Fail(); return EResult::QuiesceFailed; }
  R.SourceQuiesced=true; R.Phase=EPhase::Quiescing; return EResult::Ok;
 }
 // Called only from the owner solver boundary. Does not publish capture.
 EResult Release(TAdapter& A,std::uint64_t SceneGeneration,std::uint64_t FieldGeneration) noexcept {
  if (!HasReceipt || R.Phase!=EPhase::Quiescing || !R.SourceQuiesced)
   return EResult::InvalidState;
  if (SceneGeneration!=R.SceneGeneration || FieldGeneration!=R.FieldGeneration || R.CancelRequested)
   return Cancel(A);
  if (!A.ReleaseAtPhysicsBoundary(Request,R.Links.data(),R.LinkCount)) {
   A.RestoreQuiesced(Request); A.Abort(Request,Token); Fail(); return EResult::ReleaseFailed;
  }
  R.Phase=EPhase::Released; return EResult::Ok;
 }
 // Called on GT after the PT release command's completion is observed.
 EResult Acknowledge(TAdapter& A,std::uint64_t SceneGeneration,
                     std::uint64_t FieldGeneration,std::uint64_t SourceGeneration) noexcept {
  if (!HasReceipt || (R.Phase!=EPhase::Released && R.Phase!=EPhase::ReleasedUnconfirmed)) return EResult::InvalidState;
  if (SceneGeneration!=R.SceneGeneration || FieldGeneration!=R.FieldGeneration ||
      SourceGeneration!=R.SourceGeneration || !A.Acknowledge(Request,Token)) {
   R.Phase=EPhase::ReleasedUnconfirmed; return EResult::AckFailed;
  }
  R.AckReceived=true; R.Phase=EPhase::Released; return EResult::Ok;
 }
 // Finalize is the sole publication point. Adapter must guarantee exactly-once
 // operation-id semantics across replay/recovery.
 EResult Finalize(TAdapter& A) noexcept {
  if (!HasReceipt || R.Phase!=EPhase::Released || !R.AckReceived) return EResult::InvalidState;
  if (!A.Finalize(Request,Token)) { R.Phase=EPhase::ReleasedUnconfirmed; return EResult::AckFailed; }
  R.Phase=EPhase::Finalized; HasReceipt=false; return EResult::Ok;
 }
 EResult Cancel(TAdapter& A) noexcept {
  if (!HasReceipt) return EResult::InvalidState;
  R.CancelRequested=true;
  if (R.Phase==EPhase::Released || R.Phase==EPhase::ReleasedUnconfirmed)
   return EResult::InvalidState;
  if (R.SourceQuiesced) A.RestoreQuiesced(Request);
  A.Abort(Request,Token); R.Phase=EPhase::Aborted; HasReceipt=false;
  return EResult::Cancelled;
 }
 EResult Unload(TAdapter& A,std::uint64_t SceneGeneration) noexcept {
  if (!HasReceipt) return EResult::InvalidState;
  if (SceneGeneration==R.SceneGeneration) return EResult::InvalidState;
  if (R.Phase==EPhase::Released || R.Phase==EPhase::ReleasedUnconfirmed) {
   R.Phase=EPhase::ReleasedUnconfirmed; return EResult::Unload;
  }
  if (R.SourceQuiesced) A.RestoreQuiesced(Request);
  A.Abort(Request,Token); R.Phase=EPhase::Aborted; HasReceipt=false;
  return EResult::Unload;
 }
};
} // namespace RuneCaptureProtocolSI
