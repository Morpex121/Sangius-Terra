// D2 snapshot -> proposal -> validate -> reserve -> commit/rollback.
// Boundaries of atomicity: single-threaded in-memory commit; crash recovery is
// the WMS journal/snapshot provider (see CrossSystemAdapters.h). This class does
// not promise a distributed transaction.
#pragma once

#include "CrossSystemTypes.h"

#include <map>
#include <set>

namespace CrossSystemCoupling
{
struct FTransfer
{
    ObjectId Object;
    OwnerId FromOwner;
    OwnerId ToOwner;
};

struct FTxProposal
{
    EventId OpId;
    std::string IdemKey;
    uint64_t ExpectedEpoch = 0;
    std::vector<FTransfer> Transfers;
};

struct FObjectState
{
    OwnerId Owner;
    uint64_t Version = 0;
    uint64_t Generation = 0;
};

struct FTxSnapshot
{
    uint64_t Epoch = 0;
    std::map<ObjectId, FObjectState> Objects;
    std::map<ObjectId, EventId> Reserved;
};

enum class ETxCode : uint8_t
{
    Committed = 0, IdempotentReplay, RejectedValidation, RejectedStaleEpoch,
    RejectedOwnerConflict, RejectedAlreadyReserved, RejectedDuplicateObject,
    ReservationMissing, RolledBack
};

struct FTxResult
{
    bool bOk = false;
    ETxCode Code = ETxCode::RejectedValidation;
    uint64_t StateDigest = 0;
    bool bIdempotentReplay = false;
};

class FTransactionEngine
{
public:
    explicit FTransactionEngine(uint64_t InEpoch = 0) : Epoch(InEpoch) {}

    void AddObject(const ObjectId& Id, const OwnerId& Owner)
    {
        Objects[Id] = {Owner, 0, 0};
    }

    FTxSnapshot TakeSnapshot() const
    {
        return {Epoch, Objects, Reserved};
    }

    EStatus Validate(const FTxProposal& P) const
    {
        if (P.OpId.empty() || P.IdemKey.empty()) return EStatus::InvalidInput;
        if (Applied.find(P.IdemKey) != Applied.end()) return EStatus::Ok;
        if (P.ExpectedEpoch != Epoch) return EStatus::StaleEpoch;
        if (P.Transfers.empty()) return EStatus::InvalidInput;
        std::set<ObjectId> Seen;
        for (const FTransfer& T : P.Transfers)
        {
            if (!IsValidId(T.Object)) return EStatus::InvalidInput;
            if (!Seen.insert(T.Object).second) return EStatus::InvalidInput;
            auto It = Objects.find(T.Object);
            if (It == Objects.end()) return EStatus::InvalidInput;
            if (It->second.Owner != T.FromOwner) return EStatus::OwnerConflict;
            if (T.ToOwner.empty()) return EStatus::InvalidInput;
            if (Reserved.find(T.Object) != Reserved.end()) return EStatus::AlreadyReserved;
        }
        return EStatus::Ok;
    }

    EStatus Reserve(const FTxProposal& P)
    {
        if (Applied.find(P.IdemKey) != Applied.end()) return EStatus::Ok;
        for (const FTransfer& T : P.Transfers)
        {
            Reserved[T.Object] = P.OpId;
        }
        return EStatus::Ok;
    }

    void Rollback(const FTxProposal& P)
    {
        for (const FTransfer& T : P.Transfers)
        {
            auto It = Reserved.find(T.Object);
            if (It != Reserved.end() && It->second == P.OpId) Reserved.erase(It);
        }
        // Epoch/objects are untouched by Reserve, so the pre-reserve snapshot
        // digest is restored exactly by clearing only this proposal's holds.
    }

    FTxResult Execute(const FTxProposal& P, bool bInjectFailAfterReserve = false)
    {
        const EStatus V = Validate(P);
        if (V != EStatus::Ok)
        {
            ETxCode C = ETxCode::RejectedValidation;
            if (V == EStatus::StaleEpoch) C = ETxCode::RejectedStaleEpoch;
            else if (V == EStatus::OwnerConflict) C = ETxCode::RejectedOwnerConflict;
            else if (V == EStatus::AlreadyReserved) C = ETxCode::RejectedAlreadyReserved;
            return {false, C, StateDigest(), false};
        }
        if (Applied.find(P.IdemKey) != Applied.end())
        {
            return {true, ETxCode::IdempotentReplay, StateDigest(), true};
        }
        const EStatus R = Reserve(P);
        if (R != EStatus::Ok) return {false, ETxCode::RejectedValidation, StateDigest(), false};
        if (bInjectFailAfterReserve)
        {
            Rollback(P);
            return {false, ETxCode::RolledBack, StateDigest(), false};
        }
        // commit is applied only after all reservations are verified
        for (const FTransfer& T : P.Transfers)
        {
            auto It = Reserved.find(T.Object);
            if (It == Reserved.end() || It->second != P.OpId)
            {
                Rollback(P);
                return {false, ETxCode::ReservationMissing, StateDigest(), false};
            }
        }
        for (const FTransfer& T : P.Transfers)
        {
            Objects[T.Object].Owner = T.ToOwner;
            Objects[T.Object].Version += 1;
            Reserved.erase(T.Object);
        }
        ++Epoch;
        Applied.insert(P.IdemKey);
        return {true, ETxCode::Committed, StateDigest(), false};
    }

    uint64_t StateDigest() const
    {
        std::string S = std::to_string(Epoch) + "|";
        for (const auto& Kv : Objects)
        {
            S += Kv.first + ":" + Kv.second.Owner + ":" + std::to_string(Kv.second.Version)
               + ":" + std::to_string(Kv.second.Generation) + ";";
        }
        S += "|R:";
        for (const auto& Kv : Reserved) S += Kv.first + ":" + Kv.second + ";";
        return Fnv1a64(S);
    }

    // Deterministic conflict winner: smallest OpId.
    static EventId CanonicalConflictWinner(const std::vector<FTxProposal>& Proposals)
    {
        if (Proposals.empty()) return "";
        EventId Best = Proposals[0].OpId;
        for (const FTxProposal& P : Proposals)
        {
            if (P.OpId < Best) Best = P.OpId;
        }
        return Best;
    }

    uint64_t Epoch = 0;
    std::map<ObjectId, FObjectState> Objects;
    std::map<ObjectId, EventId> Reserved;
    std::set<std::string> Applied;
};
} // namespace CrossSystemCoupling
