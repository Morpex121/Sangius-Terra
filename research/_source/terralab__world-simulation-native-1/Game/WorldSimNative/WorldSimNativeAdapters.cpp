#include "WorldSimNative/WorldSimNativeAdapters.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeRegion.h"

#include <algorithm>
#include <cmath>

namespace WorldSimNative
{
    namespace WsAdapterDetail
    {
        bool ContainsSavedSegment(const std::string& Path)
        {
            std::string Lower;
            Lower.reserve(Path.size());
            for (char C : Path)
                Lower.push_back((C >= 'A' && C <= 'Z') ? static_cast<char>(C - 'A' + 'a') : C);
            if (Lower.find("saved") == std::string::npos) return false;
            size_t Pos = 0;
            while ((Pos = Lower.find("saved", Pos)) != std::string::npos)
            {
                const bool bStart = Pos == 0 || Lower[Pos - 1] == '/' || Lower[Pos - 1] == '\\'
                    || Lower[Pos - 1] == ':';
                const size_t End = Pos + 5;
                const bool bEnd = End == Lower.size() || Lower[End] == '/' || Lower[End] == '\\';
                if (bStart && bEnd) return true;
                Pos = End;
            }
            return false;
        }
    }

    std::string WsAdapterEntityId(const std::string& Namespace, const FWsJson& Key)
    {
        return WsStableId("ent", Namespace, Key);
    }

    bool WsAdapterValidateIdentity(const FWsEntityIdentity& Identity, std::string& OutError)
    {
        if (Identity.Id.empty()) { OutError = "empty entity id"; return false; }
        if (Identity.Generation == 0) { OutError = "generation must be >= 1"; return false; }
        OutError.clear();
        return true;
    }

    bool WsAdapterBumpGeneration(FWsEntityIdentity& Identity, std::string& OutError)
    {
        if (!WsAdapterValidateIdentity(Identity, OutError)) return false;
        if (Identity.Generation == 0xffffffffu) { OutError = "generation overflow"; return false; }
        ++Identity.Generation;
        return true;
    }

    uint64_t WsAdapterDomainSeedU64(const std::string& Domain, int32_t BaseSeed)
    {
        const std::string Payload = "worldsim-domain\x1f" + Domain + "\x1f" + std::to_string(BaseSeed);
        return WsCryptoBlake2bU64(Payload);
    }

    int32_t WsAdapterDomainSeed32(const std::string& Domain, int32_t BaseSeed)
    {
        return static_cast<int32_t>(WsAdapterDomainSeedU64(Domain, BaseSeed) & 0x7fffffffULL);
    }

    FWsJson WsAdapterMaterializationRequestToJson(const FWsMaterializationRequest& Request)
    {
        FWsJson O = FWsJson::MakeObject();
        O.Set("request_id", FWsJson::MakeString(Request.RequestId));
        O.Set("generator_version", FWsJson::MakeString(Request.GeneratorVersion));
        O.Set("seed", FWsJson::MakeInt(Request.Seed));
        O.Set("domain", FWsJson::MakeString(Request.Domain));
        O.Set("chunk", FWsJson::MakeString(std::to_string(Request.ChunkIx) + "," + std::to_string(Request.ChunkIy)));
        O.Set("approved", FWsJson::MakeBool(Request.bApproved));
        O.Set("water_shape_resolved", FWsJson::MakeBool(Request.bWaterShapeResolved));
        O.Set("chunk_projection", Request.ChunkProjection);
        return O;
    }

    bool WsAdapterBuildMaterializationRequest(const FWsWorldgenResult& Generated, int32_t ChunkIx, int32_t ChunkIy,
        const std::string& Domain, bool bApproved, bool bWaterShapeResolved,
        FWsMaterializationRequest& OutRequest, std::string& OutError)
    {
        if (!Generated.bOk)
        {
            OutError = "worldgen result is not valid";
            return false;
        }
        if (!bApproved)
        {
            OutError = "materialization request is not approved";
            return false;
        }
        const FWsJson* Chunks = Generated.State.Find("chunks");
        const FWsJson* Chunk = nullptr;
        if (Chunks)
        {
            for (const auto& C : Chunks->ArrayValue)
            {
                const FWsJson* Coord = C.Find("coord");
                if (Coord && Coord->ArrayValue.size() == 2
                    && Coord->ArrayValue[0].IntValue == ChunkIx && Coord->ArrayValue[1].IntValue == ChunkIy)
                {
                    Chunk = &C;
                    break;
                }
            }
        }
        if (!Chunk)
        {
            OutError = "chunk coordinate is not part of generated world";
            return false;
        }
        const std::string Biome = Chunk->Find("biome")->StringValue;
        if (Biome == "water" && !bWaterShapeResolved)
        {
            OutError = "water_shape_unresolved";
            return false;
        }
        OutRequest = FWsMaterializationRequest();
        OutRequest.Seed = Generated.State.Find("seed")->IntValue;
        OutRequest.Domain = Domain;
        OutRequest.ChunkIx = ChunkIx;
        OutRequest.ChunkIy = ChunkIy;
        OutRequest.bApproved = bApproved;
        OutRequest.bWaterShapeResolved = bWaterShapeResolved;
        OutRequest.ChunkProjection = *Chunk;
        FWsJson Key = FWsJson::MakeObject();
        Key.Set("seed", FWsJson::MakeInt(OutRequest.Seed));
        Key.Set("domain", FWsJson::MakeString(Domain));
        Key.Set("ix", FWsJson::MakeInt(ChunkIx));
        Key.Set("iy", FWsJson::MakeInt(ChunkIy));
        Key.Set("state_hash", FWsJson::MakeString(Generated.StateHash));
        OutRequest.RequestId = WsStableId("wmr", "worldsim/materialization-request/v1", Key);
        OutError.clear();
        return true;
    }

    bool WsAdapterAdvanceClock(FWsClockCursor& Cursor, const IWsAbsoluteClockSource& Clock,
        EWsSimMode NewMode, std::vector<FWsClockInterval>& OutIntervals, std::string& OutError)
    {
        OutIntervals.clear();
        double Now = 0.0;
        if (!Clock.TryNowSeconds(Now) || !std::isfinite(Now))
        {
            OutError = "clock source unavailable or non-finite";
            return false;
        }
        if (!Cursor.bInitialized)
        {
            Cursor.LastIntegratedS = Now;
            Cursor.Mode = NewMode;
            Cursor.bInitialized = true;
            OutError.clear();
            return true;
        }
        if (!std::isfinite(Cursor.LastIntegratedS))
        {
            OutError = "cursor time non-finite";
            return false;
        }
        if (Now < Cursor.LastIntegratedS - 1e-12)
        {
            OutError = "clock moved backwards";
            return false;
        }
        if (Now > Cursor.LastIntegratedS)
        {
            FWsClockInterval Iv;
            Iv.T0 = Cursor.LastIntegratedS;
            Iv.T1 = Now;
            Iv.Mode = NewMode;
            OutIntervals.push_back(Iv);
            Cursor.LastIntegratedS = Now;
            Cursor.Mode = NewMode;
            ++Cursor.IntervalCount;
        }
        else
        {
            Cursor.Mode = NewMode;
        }
        OutError.clear();
        return true;
    }

    bool WsAdapterRejectProductionSavePath(const std::string& Path, std::string& OutError)
    {
        if (Path.empty())
        {
            OutError = "empty store path";
            return false;
        }
        if (WsAdapterDetail::ContainsSavedSegment(Path))
        {
            OutError = "refusing production Saved path";
            return false;
        }
        OutError.clear();
        return true;
    }

    FWsTestStoreJournal::FWsTestStoreJournal(const std::string& InRoot) : Store(InRoot) {}

    bool FWsTestStoreJournal::CommitGeneration(const FWsJson& Payload, std::string& OutError)
    {
        if (!WsAdapterRejectProductionSavePath(Store.GetRoot(), OutError)) return false;
        const FWsStoreCommitResult R = Store.Commit(Payload);
        if (!R.bOk || R.bCrashed)
        {
            OutError = R.Error.empty() ? "commit failed" : R.Error;
            return false;
        }
        OutError.clear();
        return true;
    }

    bool FWsTestStoreJournal::RecoverLatest(FWsJson& OutPayload, std::string& OutError)
    {
        if (!WsAdapterRejectProductionSavePath(Store.GetRoot(), OutError)) return false;
        const FWsStoreRecoverResult R = Store.Recover();
        if (!R.bOk)
        {
            OutError = R.Error;
            return false;
        }
        OutPayload = R.Payload;
        OutError.clear();
        return true;
    }

    FWsZoneApplyResult WsAdapterValidateZoneDelta(const FWsZoneStateDelta& Delta)
    {
        FWsZoneApplyResult R;
        if (Delta.Snapshot.IsNull() || Delta.ZoneId.empty() || Delta.BaseRevision < 0)
        {
            R.Error = "schema_invalid_delta";
            return R;
        }
        const FWsJson* Ver = Delta.Snapshot.Find("schema_version");
        if (!Ver || !Ver->IsInt())
        {
            R.bUnknownSchema = true;
            R.Error = "unknown_snapshot_schema_version";
            return R;
        }
        if (Ver->IntValue != WsCurrentSnapshotSchema())
        {
            R.bUnknownSchema = true;
            R.Error = "unknown_snapshot_schema_version";
            return R;
        }
        const FWsReplayResult Replay = WsReplayFromSnapshot(Delta.Snapshot, Delta.Tail);
        if (Replay.Error != EWsEventError::None)
        {
            R.Error = std::string("validate_failed:") + WsEventErrorName(Replay.Error);
            return R;
        }
        if (Replay.LastSeq < Delta.BaseRevision)
        {
            R.Error = "revision_regression";
            return R;
        }
        R.bOk = true;
        R.NewSnapshot = WsMakeSnapshot(Replay.State, Replay.HeadHash, Replay.LastSeq, WsCurrentSnapshotSchema());
        R.StateHash = Replay.StateHash;
        R.Revision = Replay.LastSeq;
        return R;
    }

    bool WsAdapterCommitZoneDelta(const FWsZoneStateDelta& Delta, IWsJournalDurableStore& Store,
        FWsZoneApplyResult& OutResult, std::string& OutError)
    {
        OutResult = WsAdapterValidateZoneDelta(Delta);
        if (!OutResult.bOk)
        {
            OutError = OutResult.Error;
            return false;
        }
        FWsJson Envelope = FWsJson::MakeObject();
        Envelope.Set("kind", FWsJson::MakeString("worldsim.zone-delta/v1"));
        Envelope.Set("zone_id", FWsJson::MakeString(Delta.ZoneId));
        Envelope.Set("revision", FWsJson::MakeInt(OutResult.Revision));
        Envelope.Set("state_hash", FWsJson::MakeString(OutResult.StateHash));
        Envelope.Set("snapshot", OutResult.NewSnapshot);
        const bool bCommitted = Store.CommitGeneration(Envelope, OutError);
        if (!bCommitted) return false;
        FWsJson Recovered;
        if (!Store.RecoverLatest(Recovered, OutError))
        {
            if (OutError.empty()) OutError = "recovered_state_unavailable";
            return false;
        }
        const FWsJson* StoredHash = Recovered.Find("state_hash");
        if (!StoredHash || StoredHash->StringValue != OutResult.StateHash)
        {
            OutError = "recovered_state_hash_mismatch";
            return false;
        }
        return true;
    }

    bool WsAdapterPrepareHandoff(FWsJson& State, const std::string& FromRegion, const std::string& ToRegion,
        double TimeS, uint32_t Generation, FWsHandoffTxn& OutTxn, std::string& OutError)
    {
        OutTxn = FWsHandoffTxn();
        if (!State.IsObject() || !State.Find("object") || !State.Find("regions"))
        {
            OutError = "region state malformed";
            return false;
        }
        if (Generation == 0)
        {
            OutError = "generation must be >= 1";
            return false;
        }
        const FWsJson* Obj = State.Find("object");
        const std::string Oid = Obj->Find("id")->StringValue;
        const FWsJson* Regions = State.Find("regions");
        const FWsJson* SrcReg = Regions->Find(FromRegion);
        const FWsJson* DstReg = Regions->Find(ToRegion);
        if (!SrcReg || !DstReg)
        {
            OutError = "unknown region";
            return false;
        }
        const FWsJson* SrcObjects = SrcReg->Find("objects");
        if (!SrcObjects || !SrcObjects->Find(Oid))
        {
            OutError = "object is not owned by source region";
            return false;
        }
        const FWsJson* DstObjects = DstReg->Find("objects");
        if (DstObjects && DstObjects->Find(Oid))
        {
            OutError = "object already present in destination region";
            return false;
        }
        OutTxn.ObjectId = Oid;
        OutTxn.FromRegion = FromRegion;
        OutTxn.ToRegion = ToRegion;
        OutTxn.TimeS = TimeS;
        OutTxn.CargoKg = Obj->Find("cargo_kg")->AsDouble();
        OutTxn.Generation = Generation;
        OutTxn.SnapshotBefore = State;
        FWsJson Key = FWsJson::MakeObject();
        Key.Set("object", FWsJson::MakeString(Oid));
        Key.Set("from", FWsJson::MakeString(FromRegion));
        Key.Set("to", FWsJson::MakeString(ToRegion));
        Key.Set("time_s", FWsJson::MakeDouble(WsPythonRound(TimeS, 9)));
        Key.Set("generation", FWsJson::MakeInt(static_cast<int64_t>(Generation)));
        OutTxn.TxnId = WsStableId("hnd", "worldsim/handoff/v1", Key);
        OutTxn.bPrepared = true;
        OutError.clear();
        return true;
    }

    bool WsAdapterCommitHandoff(FWsJson& State, const FWsHandoffTxn& Txn, std::string& OutError)
    {
        if (!Txn.bPrepared)
        {
            OutError = "handoff not prepared";
            return false;
        }
        if (!State.IsObject() || !State.Find("regions") || !State.Find("transfers") || !State.Find("object"))
        {
            OutError = "region state malformed";
            return false;
        }
        const FWsJson& Obj = *State.Find("object");
        if (Obj.Find("id")->StringValue != Txn.ObjectId)
        {
            OutError = "object id mismatch";
            return false;
        }
        // Exactly-once: a duplicate commit of the same txn is a no-op.
        const FWsJson* Transfers = State.Find("transfers");
        for (const auto& Tr : Transfers->ArrayValue)
        {
            const FWsJson* Eid = Tr.Find("event_id");
            if (Eid && Eid->IsString() && Eid->StringValue == Txn.TxnId)
            {
                OutError.clear();
                return true;
            }
        }
        FWsJson& Regions = *State.Find("regions");
        FWsJson* SrcReg = Regions.Find(Txn.FromRegion);
        FWsJson* DstReg = Regions.Find(Txn.ToRegion);
        if (!SrcReg || !DstReg)
        {
            OutError = "unknown region";
            return false;
        }
        FWsJson* SrcObjects = SrcReg->Find("objects");
        if (!SrcObjects || !SrcObjects->Find(Txn.ObjectId))
        {
            OutError = "object not owned by source region";
            return false;
        }
        const FWsJson* DestObjects = DstReg->Find("objects");
        if (DestObjects && DestObjects->Find(Txn.ObjectId))
        {
            OutError = "object already present in destination region";
            return false;
        }
        const double SrcBefore = SrcReg->Find("cargo_kg")->AsDouble();
        const double DstBefore = DstReg->Find("cargo_kg")->AsDouble();
        const double Cargo = Txn.CargoKg;
        if (SrcBefore < Cargo - 1e-12 || Cargo < 0.0)
        {
            OutError = "cargo conservation violated";
            return false;
        }
        FWsJson Entry = *SrcObjects->Find(Txn.ObjectId);
        SrcObjects->ObjectValue.erase(Txn.ObjectId);
        DstReg->Find("objects")->Set(Txn.ObjectId, Entry);
        SrcReg->Set("cargo_kg", FWsJson::MakeDouble(SrcBefore - Cargo));
        DstReg->Set("cargo_kg", FWsJson::MakeDouble(DstBefore + Cargo));
        FWsJson& MutableObj = *State.Find("object");
        MutableObj.Set("region", FWsJson::MakeString(Txn.ToRegion));
        FWsJson Rec = FWsJson::MakeObject();
        Rec.Set("event_id", FWsJson::MakeString(Txn.TxnId));
        Rec.Set("object_id", FWsJson::MakeString(Txn.ObjectId));
        Rec.Set("from", FWsJson::MakeString(Txn.FromRegion));
        Rec.Set("to", FWsJson::MakeString(Txn.ToRegion));
        Rec.Set("time_s", FWsJson::MakeDouble(Txn.TimeS));
        Rec.Set("cargo_kg", FWsJson::MakeDouble(Cargo));
        Rec.Set("generation", FWsJson::MakeInt(static_cast<int64_t>(Txn.Generation)));
        State.Find("transfers")->Push(std::move(Rec));
        OutError.clear();
        return true;
    }

    bool WsAdapterRollbackHandoff(FWsJson& State, const FWsHandoffTxn& Txn, std::string& OutError)
    {
        if (!Txn.bPrepared)
        {
            OutError = "handoff not prepared";
            return false;
        }
        State = Txn.SnapshotBefore;
        OutError.clear();
        return true;
    }
}
