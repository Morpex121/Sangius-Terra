// CROSS-SYSTEM-COUPLING-NATIVE-3 source-only remediation-2 contracts.
// Default OFF, standard C++17, no UE headers, NOT COMPILED (BUILD=NOT_RUN).
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace CrossSystemRemediation2
{
enum class EStatus : uint8_t
{
    Ok = 0,
    InvalidInput,
    StaleEpoch,
    IdemConflict,
    OwnerConflict,
    Overdraw,
    DuplicateObject,
    InjectedFailure,
    NotFound,
    Duplicate,
    UnsupportedPolicy,
    RejectedTopology
};

struct FVec3
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

struct FObject
{
    std::string Id;
    std::string Owner;
    uint64_t Version = 0;
    double Mass = 0.0;
    double EnthalpyJ = 0.0;
    double VolumeM3 = 0.0;
    FVec3 MomentumKgMps;
    FVec3 AngularMomentumKgM2ps;
    std::map<std::string, double> SpeciesMol;
};

struct FTransfer
{
    std::string Object;
    std::string FromOwner;
    std::string ToOwner;
    std::string ToObject;
    double Fraction = 0.0; // > 0 moves fraction of source state
    double MassKg = 0.0;   // used when Fraction == 0
};

struct FProposal
{
    std::string OpId;
    std::string IdemKey;
    uint64_t ExpectedEpoch = 0;
    std::vector<FTransfer> Transfers;
};

struct FResult
{
    EStatus Code = EStatus::InvalidInput;
    bool bReplayed = false;
};

struct FJournalEntry
{
    uint64_t Seq = 0;
    uint64_t Epoch = 0;
    std::string OpId;
    std::string IdemKey;
    std::string CanonicalTransfers;
};

class FStateStore
{
public:
    std::map<std::string, FObject> Objects;
    uint64_t Epoch = 0;
    uint64_t Seq = 0;
    std::map<std::string, std::string> IdemSig;
    std::map<std::string, FResult> IdemResult;
    std::map<std::string, std::vector<std::string>> Pending;
    std::vector<FJournalEntry> Journal;
    uint64_t SideEffects = 0;

    struct FRegionMoveRequest
    {
        std::string Key;
        std::string Object;
        std::string ToOwner;
        std::string Signature;
        uint64_t ExpectedEpoch = 0;
        int64_t Tick = 0;
        uint64_t EventId = 0;
    };
    struct FRegionMoveOutcome
    {
        std::string Key;
        std::string Object;
        std::string ToOwner;
        uint64_t ExpectedEpoch = 0;
        int64_t Tick = 0;
        uint64_t EventId = 0;
        EStatus Code = EStatus::InvalidInput;
        bool bReplayed = false;
    };
    std::vector<FRegionMoveRequest> PendingMoves;
    std::map<std::string, FRegionMoveOutcome> MoveReceipts;
    std::map<std::string, uint64_t> MoveClaims;

    void AddObject(const FObject& InObject);
    bool TryAddObject(const FObject& InObject);
    EStatus SubmitRegionMove(const std::string& Key, const std::string& Object,
        const std::string& ToOwner, uint64_t ExpectedEpoch, int64_t Tick, uint64_t EventId,
        bool* bOutReplayed = nullptr);
    std::vector<FRegionMoveOutcome> ResolveRegionMoves(int64_t ConfirmedTick);
    bool GetRegionMoveOutcome(const std::string& Key, FRegionMoveOutcome& Out) const;
    std::string CanonicalState() const;
    uint64_t StateDigest() const;
    FResult Execute(const FProposal& InProposal, bool bInjectFailAfterReserve = false);
    bool Serialize(std::string& OutText) const;
    bool Restore(const std::string& InText);
    EStatus SplitTopology(const std::string& ParentId,
        const std::vector<std::vector<std::string>>& Groups, std::string& OutError);
    bool HasObject(const std::string& Id) const;
};

class FEnergyEventLedger
{
public:
    struct FEntry
    {
        std::string Producer;
        std::string PayloadSignature;
        double AmountJ = 0.0;
    };
    std::map<std::string, FEntry> Entries;
    EStatus CommitEvent(const std::string& EventId, const std::string& Producer,
        const std::string& PayloadSignature, double AmountJ);
    double TotalJ() const;
};

class FPortalClockState
{
public:
    std::map<std::string, uint64_t> CrossedSeq;
    uint64_t NextSeq = 0;
    uint64_t ExternalWorkCount = 0;
    EStatus TryCross(const std::string& EventId, uint64_t Epoch, uint64_t ExpectedEpoch,
        int CooldownTicks, bool bTopologyValid, bool bPolicySupported);
};

struct FBudgetEvent
{
    std::string Id;
    int Cost = 0;
};

class FBudgetQueue
{
public:
    std::vector<FBudgetEvent> Backlog;
    EStatus RunPhase(const std::vector<FBudgetEvent>& Input, int Budget,
        std::vector<FBudgetEvent>& OutCommitted, std::string& OutToken);
};

std::string CanonicalTransfers(const std::vector<FTransfer>& Transfers);
double SumSpecies(const FObject& Object);
bool RunAllContractTests(std::string& OutFailure);
} // namespace CrossSystemRemediation2
