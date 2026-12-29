#pragma once

#include "RunePhysicsSceneIdentity.h"

// GT-only admission reservation, not a Chaos lifetime lease. Queue messages must
// carry this value, never a subsystem/constraint/proxy address.
namespace RuneCaptureOwnerBridge
{
struct FReservation
{
    RunePhysicsSceneIdentity::FCapturePermit Permit;
    uint64 Operation = 0;
    uint64 Generation = 0;
};
// Value-only boundary certificate. It is not proof of PT quiescence or retirement.
struct FLinkSnapshot
{
    FReservation Reservation;
    TArray<uint64> Links;
    TArray<bool> LiveJoints;
    TArray<FVector> LastLinearForceUE;
    TArray<FVector> LastAngularForceUE;
};
class FReservations
{
    TMap<uint64, FReservation> Active;
    uint64 NextGeneration = 0;
public:
    bool Reserve(const RunePhysicsSceneIdentity::FCapturePermit& Permit, uint64 Operation,
        FReservation& Out)
    {
        check(IsInGameThread());
        if (!Operation || !Permit.Source.Handle.IsValid() || !Permit.FieldId || !Permit.Incarnation ||
            Active.Num() >= 128 || NextGeneration == MAX_uint64) return false;
        // Operation ids cannot alias two bodies; a body has exactly one owner.
        for (const auto& Entry : Active)
            if (Entry.Value.Operation == Operation) return false;
        if (Active.Contains(Permit.Source.Handle.Body)) return false;
        FReservation R{Permit, Operation, ++NextGeneration};
        Active.Add(Permit.Source.Handle.Body, R);
        Out = R;
        return true;
    }
    bool Contains(uint64 Body) const { check(IsInGameThread()); return Active.Contains(Body); }
    bool IsCurrent(const FReservation& R) const
    {
        check(IsInGameThread());
        const auto* Current = Active.Find(R.Permit.Source.Handle.Body);
        return Current && Current->Operation == R.Operation && Current->Generation == R.Generation &&
            Current->Permit.Source.Handle == R.Permit.Source.Handle &&
            Current->Permit.FieldId == R.Permit.FieldId && Current->Permit.Incarnation == R.Permit.Incarnation;
    }
    bool Release(const FReservation& R)
    {
        check(IsInGameThread());
        if (!IsCurrent(R)) return false;
        Active.Remove(R.Permit.Source.Handle.Body);
        return true;
    }
    void InvalidateBody(uint64 Body) { check(IsInGameThread()); Active.Remove(Body); }
    void InvalidateField(uint64 Field)
    {
        check(IsInGameThread());
        for (auto It = Active.CreateIterator(); It; ++It)
            if (It.Value().Permit.FieldId == Field) It.RemoveCurrent();
    }
    void Reset() { check(IsInGameThread()); Active.Reset(); } // never recycle generations
};
}
