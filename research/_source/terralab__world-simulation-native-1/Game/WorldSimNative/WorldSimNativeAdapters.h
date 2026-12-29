// WORLD-SIMULATION-NATIVE-1: narrow local adapters / PROPOSED contracts.
// None of these types is called by production game code. They exist so the
// offline cores can be driven by a future owner-approved integration gate:
//   - domain-separated seed for WGS (no duplicate generation pipeline);
//   - approved materialization request (water shape unresolved is explicit);
//   - absolute clock cursor contract (GameTimeSubsystem is the clock authority);
//   - journal/zone delta adapter over an injected durable store (never a real
//     production save slot) with fail-closed validate/apply;
//   - ownership handoff transaction guard with generation and rollback.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"
#include "WorldSimNative/WorldSimNativeStore.h"
#include "WorldSimNative/WorldSimNativeWorldgen.h"

#include <cstdint>
#include <string>
#include <vector>

namespace WorldSimNative
{
    // ---- stable IDs and generation guard -----------------------------------
    struct FWsEntityIdentity
    {
        std::string Id;
        uint32_t Generation = 1;
    };

    std::string WsAdapterEntityId(const std::string& Namespace, const FWsJson& Key);
    bool WsAdapterBumpGeneration(FWsEntityIdentity& Identity, std::string& OutError);
    bool WsAdapterValidateIdentity(const FWsEntityIdentity& Identity, std::string& OutError);

    // ---- WGS domain-separated seed and approved materialization request ----
    uint64_t WsAdapterDomainSeedU64(const std::string& Domain, int32_t BaseSeed);
    int32_t WsAdapterDomainSeed32(const std::string& Domain, int32_t BaseSeed);

    struct FWsMaterializationRequest
    {
        std::string RequestId;
        std::string GeneratorVersion = "wgs-ref-1.0.0";
        int32_t Seed = 1337;
        std::string Domain = "worldgen";
        int32_t ChunkIx = 0;
        int32_t ChunkIy = 0;
        bool bApproved = false;
        bool bWaterShapeResolved = false;
        FWsJson ChunkProjection; // read-only projection of an existing chunk; no pipeline duplicate
    };

    bool WsAdapterBuildMaterializationRequest(const FWsWorldgenResult& Generated, int32_t ChunkIx, int32_t ChunkIy,
        const std::string& Domain, bool bApproved, bool bWaterShapeResolved,
        FWsMaterializationRequest& OutRequest, std::string& OutError);
    FWsJson WsAdapterMaterializationRequestToJson(const FWsMaterializationRequest& Request);

    // ---- absolute clock cursor (PROPOSED GameTimeSubsystem seam) -----------
    class IWsAbsoluteClockSource
    {
    public:
        virtual ~IWsAbsoluteClockSource() = default;
        virtual bool TryNowSeconds(double& OutNowSeconds) const = 0;
    };

    enum class EWsSimMode : uint8_t { Active = 0, RemoteEvent = 1, Aggregated = 2 };

    struct FWsClockCursor
    {
        std::string RegionId;
        double LastIntegratedS = 0.0;
        EWsSimMode Mode = EWsSimMode::Active;
        bool bInitialized = false;
        int64_t IntervalCount = 0;
    };

    struct FWsClockInterval
    {
        double T0 = 0.0;
        double T1 = 0.0;
        EWsSimMode Mode = EWsSimMode::Active;
    };

    bool WsAdapterAdvanceClock(FWsClockCursor& Cursor, const IWsAbsoluteClockSource& Clock,
        EWsSimMode NewMode, std::vector<FWsClockInterval>& OutIntervals, std::string& OutError);

    // ---- journal / zone delta adapter over injected durable store ----------
    class IWsJournalDurableStore
    {
    public:
        virtual ~IWsJournalDurableStore() = default;
        virtual bool CommitGeneration(const FWsJson& Payload, std::string& OutError) = 0;
        virtual bool RecoverLatest(FWsJson& OutPayload, std::string& OutError) = 0;
    };

    // Test-only store backed by FWsTestStore. Refuses production Saved paths.
    class FWsTestStoreJournal final : public IWsJournalDurableStore
    {
    public:
        explicit FWsTestStoreJournal(const std::string& InRoot);
        virtual bool CommitGeneration(const FWsJson& Payload, std::string& OutError) override;
        virtual bool RecoverLatest(FWsJson& OutPayload, std::string& OutError) override;
        const std::string& GetRoot() const { return Store.GetRoot(); }
        void Cleanup() const { Store.Cleanup(); }

    private:
        FWsTestStore Store;
    };

    bool WsAdapterRejectProductionSavePath(const std::string& Path, std::string& OutError);

    struct FWsZoneStateDelta
    {
        std::string ZoneId;
        int64_t BaseRevision = 0;
        FWsJson Snapshot;          // schema_version 2 (see WsMigrateSnapshot)
        std::vector<FWsJson> Tail; // contiguous events after snapshot.last_seq
    };

    struct FWsZoneApplyResult
    {
        bool bOk = false;
        bool bUnknownSchema = false;
        std::string Error;
        FWsJson NewSnapshot;
        std::string StateHash;
        int64_t Revision = 0;
    };

    // Validates snapshot hash/schema and tail chain BEFORE applying any mutation,
    // then builds the new snapshot. On failure the committed store is untouched.
    FWsZoneApplyResult WsAdapterValidateZoneDelta(const FWsZoneStateDelta& Delta);
    bool WsAdapterCommitZoneDelta(const FWsZoneStateDelta& Delta, IWsJournalDurableStore& Store,
        FWsZoneApplyResult& OutResult, std::string& OutError);

    // ---- ownership handoff transaction with rollback -----------------------
    struct FWsHandoffTxn
    {
        std::string TxnId;
        std::string ObjectId;
        std::string FromRegion;
        std::string ToRegion;
        double TimeS = 0.0;
        double CargoKg = 0.0;
        uint32_t Generation = 0;
        FWsJson SnapshotBefore;
        bool bPrepared = false;
    };

    bool WsAdapterPrepareHandoff(FWsJson& State, const std::string& FromRegion, const std::string& ToRegion,
        double TimeS, uint32_t Generation, FWsHandoffTxn& OutTxn, std::string& OutError);
    bool WsAdapterCommitHandoff(FWsJson& State, const FWsHandoffTxn& Txn, std::string& OutError);
    bool WsAdapterRollbackHandoff(FWsJson& State, const FWsHandoffTxn& Txn, std::string& OutError);
}
