// WORLD-SIMULATION-NATIVE-1: event-sourced journal, snapshot/replay, idempotency, migration.
// Port of WORLD-SIMULATION-RD-1 prototype/worldsim/events.py.
// Error semantics are explicit result codes (UE builds with exceptions disabled).
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace WorldSimNative
{
    enum class EWsEventError : uint8_t
    {
        None = 0,
        EventError,
        Conflict,
        OutOfOrder,
        Chain,
        UnsupportedSchemaVersion,
        Schema,
    };

    const char* WsEventErrorName(EWsEventError Error);

    const char* WsEventGenesisHash();
    int32_t WsCurrentSnapshotSchema();

    std::string WsStateHash(const FWsJson& State);
    std::string WsStableId(const std::string& Prefix, const std::string& Namespace, const FWsJson& KeyObj);
    std::string WsEventDigest(const std::string& Type, const FWsJson& Payload);

    FWsJson WsMakeEvent(const std::string& Type, const FWsJson& Payload, double TimeS,
        const std::string& IdempotencyKey = std::string(), const std::string& Stream = "world");

    struct FWsAppendResult
    {
        EWsEventError Error = EWsEventError::None;
        std::string Status;
        int64_t Seq = 0;
        std::string EventId;
        std::string EventHash;
        std::string Message;
    };

    struct FWsChainResult
    {
        EWsEventError Error = EWsEventError::None;
        std::string HeadHash;
        std::string Message;
    };

    class FWsEventLog
    {
    public:
        explicit FWsEventLog(const std::string& InStream = "world", int64_t InFirstSeq = 1);

        int64_t NextSeq() const;
        const std::string& GetStream() const { return Stream; }
        const std::string& GetHeadHash() const { return HeadHash; }
        const std::vector<FWsJson>& GetEvents() const { return Events; }

        bool Append(const FWsJson& Event, FWsAppendResult& Out, bool bHasExpectedSeq = false, int64_t ExpectedSeq = 0);
        FWsChainResult Verify() const;
        std::vector<FWsJson> TailAfter(int64_t Seq) const;
        FWsJson ToJson() const;

    private:
        std::string Stream;
        std::string HeadHash;
        int64_t FirstSeq = 1;
        std::vector<FWsJson> Events;
        std::map<std::string, std::pair<std::string, int64_t>> Seen;      // event_id -> (digest, seq)
        std::map<std::string, std::pair<std::string, std::string>> KeyIndex; // key -> (event_id, digest)
    };

    FWsChainResult WsVerifyEventChain(const std::vector<FWsJson>& Events, int64_t FirstSeq = 1,
        const std::string& ExpectedPrev = std::string(64, '0'));

    FWsJson WsNewEventState();
    bool WsApplyEvent(FWsJson& State, const FWsJson& Event, EWsEventError& OutError, std::string& OutMessage);

    struct FWsReplayResult
    {
        EWsEventError Error = EWsEventError::None;
        FWsJson State;
        std::string StateHash;
        std::string HeadHash;
        int64_t LastSeq = 0;
        std::string Message;
    };

    FWsReplayResult WsReplayFromGenesis(const std::vector<FWsJson>& Events, const FWsJson* InitialState = nullptr);

    FWsJson WsMakeSnapshot(const FWsJson& State, const std::string& LogHeadHash, int64_t LastSeq, int32_t SchemaVersion = 1);
    FWsReplayResult WsReplayFromSnapshot(const FWsJson& Snapshot, const std::vector<FWsJson>& Tail);

    FWsJson WsMakeLegacyV1State(const FWsJson& State);
    FWsJson WsMakeLegacyV1Snapshot(const FWsJson& State, const std::string& LogHeadHash, int64_t LastSeq);

    struct FWsMigrateResult
    {
        EWsEventError Error = EWsEventError::None;
        FWsJson Snapshot;
        std::string Message;
    };

    FWsMigrateResult WsMigrateSnapshot(const FWsJson& Snapshot);
}
