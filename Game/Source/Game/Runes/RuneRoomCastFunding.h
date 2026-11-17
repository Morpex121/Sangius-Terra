#pragma once
#include "CoreMinimal.h"

// Bookkeeping is not payer authority: only the room's private dispatch supplies
// completion/debit closures bound to a genuine caster's immutable reservation.
namespace RuneRoomCastFunding
{
struct FSlot
{
 uint64 Id=0; double HeldJ=0; bool Bound=false;
 const void* Authority=nullptr; uint64 CastId=0;
 TFunction<bool()> Pay;
 TFunction<void()> Finish;
};
class FBank
{
public:
 bool Begin(double AuthorizedJ,TFunction<bool()> Pay={},TFunction<void()> Finish={},const void* Authority=nullptr,uint64 CastId=0)
 {
  if(Open || !Pay || !Finish || !FMath::IsFinite(AuthorizedJ) || AuthorizedJ<=0) return false;
  Open=true; AvailableJ=AuthorizedJ; Debit=MoveTemp(Pay); Release=MoveTemp(Finish);
  OpenAuthority=Authority; OpenCastId=CastId; return true;
 }
 class FPreparedSpend
 {
  friend class FBank;
  const FBank* Owner=nullptr;
  double Before=0,After=0;
 };
 bool PrepareSpend(double J,FPreparedSpend& Out) const
 {
  if(!Open || !FMath::IsFinite(J) || J<0 || J>AvailableJ) return false;
  Out.Owner=this; Out.Before=AvailableJ; Out.After=AvailableJ-J; return true;
 }
 void CommitSpendNoNotify(const FPreparedSpend& Prepared)
 {
  check(Prepared.Owner==this && Open && AvailableJ==Prepared.Before);
  AvailableJ=Prepared.After;
 }
 bool Spend(double J)
 { FPreparedSpend Prepared; if(!PrepareSpend(J,Prepared)) return false; CommitSpendNoNotify(Prepared); return true; }
 uint64 Hold(double J)
 {
  if(!Open || Next==MAX_uint64 || !Debit || !Release || !FMath::IsFinite(J) || J<=0 || J>AvailableJ) return 0;
  // One descendant transaction per cast; exactly one gameplay receipt.
  for(const auto& S:Slots) if(S.Id && S.Id==ActiveHeld) return 0;
  for(auto& S:Slots) if(!S.Id)
  { S.Id=++Next; S.HeldJ=J; S.Bound=false; S.Pay=Debit; S.Finish=Release;
    S.Authority=OpenAuthority; S.CastId=OpenCastId;
    ActiveHeld=S.Id; AvailableJ-=J; return S.Id; }
  return 0;
 }
 void End()
 {
  Open=false; AvailableJ=0;
  ActiveHeld=0; Debit={};
  // Unheld dispatch is finalized by the caster after the room dispatch returns;
  // do not invoke or queue a callback from within the room method's stack.
  Release={};
 }
 bool Settlement(uint64 Id,double RequiredJ,double& SourceJ,double& UnusedJ) const
 {
  double CreditJ=0;
  if(!FMath::IsFinite(RequiredJ) || RequiredJ<0 || !Credit(Id,CreditJ) || RequiredJ>CreditJ) return false;
  SourceJ=CreditJ; UnusedJ=CreditJ-RequiredJ; return true;
 }
 bool Bind(uint64 Id) { for(auto& S:Slots) if(Id && S.Id==Id && !S.Bound) { S.Bound=true; return true; } return false; }
 bool Credit(uint64 Id,double& J) const
 { for(const auto& S:Slots) if(Id && S.Id==Id && S.Bound && S.Pay && S.Finish) { J=S.HeldJ; return true; } return false; }
 bool Commit(uint64 Id,double DebitJ)
 {
  if(Committing || PendingFinish[0] || PendingFinish[1]) return false;
  for(auto& S:Slots) if(Id && S.Id==Id && S.Bound && FMath::IsFinite(DebitJ) && DebitJ==S.HeldJ)
  {
   Committing=true; const bool Paid=S.Pay && S.Pay(); Committing=false;
   if(!Paid) return false;
   QueueFinish(MoveTemp(S.Finish)); S={}; return true;
  }
  return false;
 }
 // Callback-bearing chain clearing is strictly AFTER the complete publication latch.
 void CompleteCommit()
 {
  // Move every callback out of bank storage BEFORE delivery: the first callback
  // may destroy/unregister the room. No access to this bank after invocation.
  auto First=MoveTemp(PendingFinish[0]); auto Second=MoveTemp(PendingFinish[1]);
  if(First) First();
  if(Second) Second();
 }
 void Cancel(uint64 Id)
 {
  if(Committing) return;
  for(auto& S:Slots) if(Id && S.Id==Id)
  { auto Finish=MoveTemp(S.Finish); S={}; const bool InDispatch=Open && ActiveHeld==Id;
    if(ActiveHeld==Id) ActiveHeld=0;
    if(!InDispatch && Finish) QueueFinish(MoveTemp(Finish)); return; }
 }
 void CancelAll()
 { if(Committing) return; for(auto& S:Slots) if(S.Id) Cancel(S.Id); End(); }
 void RevokeAllNoNotify()
 { for(auto& S:Slots) S={}; Open=false; AvailableJ=0; ActiveHeld=0;
   Debit={}; Release={}; PendingFinish[0]={}; PendingFinish[1]={}; OpenAuthority=nullptr; OpenCastId=0; }
 // Logical revocation drops authorization now; native transaction owners retain
 // their buffers until paused lifecycle maintenance. Never invokes Finish here.
 void RevokeAuthority(const void* Authority,uint64 CastId)
 {
  for(auto& S:Slots) if(S.Id && S.Authority==Authority && S.CastId==CastId)
  { if(ActiveHeld==S.Id) ActiveHeld=0; S={}; }
  if(OpenAuthority==Authority && OpenCastId==CastId)
  { Open=false; AvailableJ=0; Debit={}; Release={}; OpenAuthority=nullptr; OpenCastId=0; }
 }
private:
 const void* OpenAuthority=nullptr; uint64 OpenCastId=0;
 FSlot Slots[2]; uint64 Next=0,ActiveHeld=0; double AvailableJ=0;
 bool Open=false,Committing=false;
 TFunction<bool()> Debit;
 void QueueFinish(TFunction<void()>&& Finish)
 {
  for(auto& Pending:PendingFinish) if(!Pending) { Pending=MoveTemp(Finish); return; }
  checkNoEntry(); // two bounded holds, never overwrite a pending completion
 }
 TFunction<void()> Release,PendingFinish[2];
};
}
