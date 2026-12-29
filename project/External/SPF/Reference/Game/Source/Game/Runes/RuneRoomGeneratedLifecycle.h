#pragma once
#include "CoreMinimal.h"
#include "RuneRoomSparseVoxel.h"

// Process-retained GT owner bank. A ticker is only a completion driver, NOT itself
// a non-frame boundary. Maintenance explicitly suspends every room's SI clock/casts.
namespace RuneRoomGeneratedLifecycle
{
constexpr int32 Capacity=128;
enum class EPhase : uint8 { Running, AwaitingPause, PausedMaintenance };
class IOwner
{
public:
 virtual ~IOwner()=default;
 virtual void Cancel()=0;
 virtual void PumpBounded()=0; // one mesh cleanup quota + one native retirement stage
 virtual bool NeedsService() const=0;
 virtual bool NeedsRelease() const=0;
 virtual void ReleaseGraphs()=0; // UNBOUNDED GT, only PausedMaintenance
 virtual bool Finished() const=0;
};
class FBank
{
public:
 // Token identity is resolved only against the process-retained Bank(); local FBank instances
 // cannot issue reservations. Commit/release are GT-only. Destroying or overwriting an active token
 // terminates in every build configuration; explicitly commit or release first. Reservations persist
 // across maintenance. Serial exhaustion permanently refuses future reservations without reserving a slot.
 class FReservation
 {
 public:
  FReservation() = default;
  ~FReservation();
  FReservation(const FReservation&) = delete;
  FReservation& operator=(const FReservation&) = delete;
  FReservation(FReservation&& Other) noexcept;
  FReservation& operator=(FReservation&& Other) noexcept;
  bool IsValid() const { return Slot != INDEX_NONE && Serial != 0; }
  // GT-only. Commit succeeds only while the retained bank is Running. Any failed
  // Commit preserves this token, its reserved empty slot, and Owner for explicit Release.
  int32 Commit(TUniquePtr<IOwner>& Owner);
  // GT-only in any phase: releases only this matching empty reservation, never an owner.
  // Safe during maintenance because reserved slots contain no charged owner and Advance
  // services/destroys committed owners only.
  bool Release();
 private:
  friend class FBank;
  FReservation(int32 InSlot, uint64 InSerial) : Slot(InSlot), Serial(InSerial) {}
  int32 Slot = INDEX_NONE;
  uint64 Serial = 0;
 };

 int32 Admit(TUniquePtr<IOwner>& Owner);
 FReservation Reserve();
 IOwner* Get(int32 Slot) const;
 void RequestMaintenance();
 bool ClockStopped() const { return Phase!=EPhase::Running; }
 uint64 Epoch() const { return MaintenanceEpoch; }
 EPhase State() const { return Phase; }
 void Advance(); // GT driver, never waits/flushes. Native acknowledgment controls drain.
 int32 Occupied() const; // Includes reserved and committed slots; Advance services committed owners only.
private:
 friend class FReservation;
 bool Matches(const FReservation& Reservation) const;
 TUniquePtr<IOwner> Owners[Capacity];
 bool Reserved[Capacity] = {};
 uint64 ReservationSerial[Capacity] = {};
 uint64 NextReservationSerial = 1;
 bool bReservationsExhausted = false;
 EPhase Phase=EPhase::Running;
 uint64 MaintenanceEpoch=0;
 int32 Cursor=0;
};
FBank& Bank(); // retained after actor/world teardown; reset FGCObject ONLY on GT
void RequestMaintenance();
}
