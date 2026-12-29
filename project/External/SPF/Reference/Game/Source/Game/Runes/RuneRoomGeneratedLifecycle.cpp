#include "RuneRoomGeneratedLifecycle.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include <cstdlib>

namespace RuneRoomGeneratedLifecycle
{
FBank::FReservation::~FReservation()
{
 if(IsValid()) { std::abort(); }
}
FBank::FReservation::FReservation(FReservation&& Other) noexcept
 : Slot(Other.Slot), Serial(Other.Serial)
{
 Other.Slot = INDEX_NONE;
 Other.Serial = 0;
}
FBank::FReservation& FBank::FReservation::operator=(FReservation&& Other) noexcept
{
 if(this != &Other)
 {
  if(IsValid()) { std::abort(); }
  Slot = Other.Slot;
  Serial = Other.Serial;
  Other.Slot = INDEX_NONE;
  Other.Serial = 0;
 }
 return *this;
}
int32 FBank::FReservation::Commit(TUniquePtr<IOwner>& Owner)
{
 check(IsInGameThread());
 FBank& RetainedBank = Bank();
 if(!Owner || RetainedBank.Phase != EPhase::Running || !IsValid() || !RetainedBank.Matches(*this)) return INDEX_NONE;
 RetainedBank.Owners[Slot] = MoveTemp(Owner);
 RetainedBank.Reserved[Slot] = false;
 RetainedBank.ReservationSerial[Slot] = 0;
 const int32 Result = Slot;
 Slot = INDEX_NONE;
 Serial = 0;
 return Result;
}
bool FBank::FReservation::Release()
{
 check(IsInGameThread());
 FBank& RetainedBank = Bank();
 if(!IsValid() || !RetainedBank.Matches(*this)) return false;
 RetainedBank.Reserved[Slot] = false;
 RetainedBank.ReservationSerial[Slot] = 0;
 Slot = INDEX_NONE;
 Serial = 0;
 return true;
}
bool FBank::Matches(const FReservation& Reservation) const
{
 return this == &Bank() && Reservation.Slot >= 0 && Reservation.Slot < Capacity &&
  Reserved[Reservation.Slot] && ReservationSerial[Reservation.Slot] == Reservation.Serial &&
  !Owners[Reservation.Slot];
}
int32 FBank::Admit(TUniquePtr<IOwner>& Owner)
{
 check(IsInGameThread());
 if(!Owner || ClockStopped()) return INDEX_NONE;
 for(int32 N=0;N<Capacity;++N) if(!Owners[N] && !Reserved[N]) { Owners[N]=MoveTemp(Owner); return N; }
 RequestMaintenance(); return INDEX_NONE; // never discard a supplied owner
}
FBank::FReservation FBank::Reserve()
{
 check(IsInGameThread());
 if(this != &Bank() || Phase != EPhase::Running || bReservationsExhausted) return FReservation();
 for(int32 N=0;N<Capacity;++N)
 {
  if(Owners[N] || Reserved[N]) continue;
  if(NextReservationSerial == 0 || NextReservationSerial == MAX_uint64)
  {
   bReservationsExhausted = true;
   return FReservation();
  }
  const uint64 Serial = NextReservationSerial++;
  Reserved[N] = true;
  ReservationSerial[N] = Serial;
  return FReservation(N, Serial);
 }
 RequestMaintenance();
 return FReservation();
}
IOwner* FBank::Get(int32 Slot) const { return Slot>=0 && Slot<Capacity ? Owners[Slot].Get() : nullptr; }
int32 FBank::Occupied() const { int32 N=0; for(const auto& O:Owners) if(O) ++N; for(bool R:Reserved) if(R) ++N; return N; }
void FBank::RequestMaintenance()
{
 check(IsInGameThread());
 if(Phase==EPhase::Running) { ++MaintenanceEpoch; Phase=EPhase::AwaitingPause; }
}
void FBank::Advance()
{
 check(IsInGameThread());
 // No actor dereferences: world/Item may already have ended. Persistent owner
 // resources poll actual RT/GPU acknowledgments; no elapsed-time retirement.
 bool Service=false;
 for(const auto& O:Owners) if(O && O->NeedsService()) { Service=true; break; }
 if(Service && Phase==EPhase::Running) RequestMaintenance();
 if(Phase==EPhase::AwaitingPause)
 {
  // Request synchronously gates every room's Tick/Step/Cast; use a distinct
  // engine turn before entering explicitly unbounded maintenance.
  Phase=EPhase::PausedMaintenance;
  UE_LOG(LogTemp,Warning,TEXT("PHYSROOM lifecycle PAUSED maintenance epoch=%llu; SI/casts stopped; non-frame graph-release performance excluded"),MaintenanceEpoch);
  return;
 }
 if(Phase!=EPhase::PausedMaintenance) return;
 // At most one retained owner per callback. All source-graph release and last
 // FGCObject destruction occur only inside this EXPLICIT paused phase on GT.
 for(int32 N=0;N<Capacity;++N)
 {
  const int32 Slot=(Cursor+N)%Capacity; auto& O=Owners[Slot];
  if(!O || !O->NeedsService()) continue;
  Cursor=(Slot+1)%Capacity; O->PumpBounded();
  if(O->NeedsRelease()) O->ReleaseGraphs();
  if(O->Finished()) O.Reset();
  break;
 }
 for(const auto& O:Owners) if(O && O->NeedsService()) return;
 Phase=EPhase::Running;
 UE_LOG(LogTemp,Warning,TEXT("PHYSROOM lifecycle RESUME epoch=%llu; retained SI accumulator preserved; paused wall time excluded"),MaintenanceEpoch);
}
FBank& Bank()
{
 check(IsInGameThread());
 // Deliberately process-retained: static destruction during engine shutdown
 // cannot safely destroy FGCObject/native outstanding commands off the GT.
 static FBank* B=new FBank;
 static bool Registered=false;
 if(!Registered)
 {
  Registered=true;
  FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
  { Bank().Advance(); return true; }));
  FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld*,bool,bool)
  { RequestMaintenance(); });
 }
 return *B;
}
void RequestMaintenance() { Bank().RequestMaintenance(); }
}
