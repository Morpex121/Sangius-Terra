#pragma once
#include "CoreMinimal.h"
#include <atomic>
#include <memory>
#include "Chaos/SimCallbackObject.h"
#include "Chaos/PhysicsObject.h"
#include "RuneFieldLedgerSI.h"

class UStaticMeshComponent;
class UPrimitiveComponent;
class FPhysScene_Chaos;
namespace RuneFieldChaos
{
// GT publishes only monotonic revocation bits; physics never reads UObject ownership.
struct FAdmission { std::atomic<uint32> Revoked{0}; };
struct FInput : Chaos::FSimCallbackInput
{
 std::shared_ptr<FAdmission> Admission;
 RuneFieldSI::FProfile Profile;
 FVector CenterCm=FVector::ZeroVector;
 double LifetimeS=0;
 uint64 Generation=0;
 unsigned Count=0;
 std::array<Chaos::FPhysicsObjectHandle,32> Objects{};
 void Reset() { Count=0; Generation=0; LifetimeS=0; Objects.fill(nullptr); }
};
struct FOutput : Chaos::FSimCallbackOutput
{
 uint64 CallbackCount=0;
 double ActualDtS=0;
 RuneFieldStepSI::FResult Step;
 RuneFieldStepSI::FLedger Ledger;
 RuneFieldStepSI::FPacket TerminalEndpoint;
 bool bTerminal=false;
 uint64 Generation=0;
 bool bLedgerValid=false;
 bool bValid=false;
 void Reset() { CallbackCount=0; ActualDtS=0; Step={}; Ledger={}; TerminalEndpoint={}; bTerminal=false; Generation=0; bLedgerValid=false; bValid=false; }
};
class FCallback final : public Chaos::TSimCallbackObject<FInput,FOutput,
 Chaos::ESimCallbackOptions::Presimulate | Chaos::ESimCallbackOptions::PostSolve | Chaos::ESimCallbackOptions::PhysicsObjectUnregister>
{
 virtual void OnPreSimulate_Internal() override;
 virtual void OnPostSolve_Internal() override;
 bool bCloseAfterSolve=false;
 virtual void OnPhysicsObjectUnregistered_Internal(Chaos::FConstPhysicsObjectHandle Object) override;
 uint64 Generation=0, CountCallbacks=0;
 double RemainingS=0;
 FInput Active;
 RuneFieldStepSI::FLedgerTracker Ledger;
 double PendingSampledWorkJ=0;
 RuneFieldStepSI::FPacket ReadPacket() const;
};
// Explicit registered-body spatial admission, no world scan. Caller owns this
// controller until before scene teardown; never shares it across worlds.
class GAME_API FController
{
public:
 explicit FController(FPhysScene_Chaos& InScene);
 ~FController();
 FController(const FController&)=delete;
 FController& operator=(const FController&)=delete;
 bool Start(const RuneFieldSI::FProfile& Profile, const FVector& CenterCm,
  double LifetimeS, TConstArrayView<UStaticMeshComponent*> RegisteredCandidates, FString& Error);
 bool Start(const RuneFieldSI::FProfile& Profile, const FVector& CenterCm,
  double LifetimeS, TConstArrayView<UPrimitiveComponent*> RegisteredCandidates, FString& Error);
 // Called automatically before world actor tick; also available for explicit
 // synchronous physics drivers after ownership changes and before stepping.
 // SetOwner/possession AFTER pre-actor tick must call this before the next
 // solver step. Publication does not undo a callback already in flight.
 // Revocation is sticky until Start creates a fresh generation.
 void RefreshOwnership();
 void Cancel();
 bool Pop(FOutput& Out);
private:
 void BeforeWorldTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
 FDelegateHandle OwnershipTickHandle;
 TArray<TWeakObjectPtr<UPrimitiveComponent>> AdmittedComponents;
 std::shared_ptr<FAdmission> Admission;
 FPhysScene_Chaos& Scene;
 FCallback* Callback=nullptr;
 uint64 NextGeneration=1;
};
}
