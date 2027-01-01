#include "WorldSimNative/WorldSimNativeEvents.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <cmath>
#include <limits>
#include <set>

namespace WorldSimNative
{
    namespace WsEventDetail
    {
        const std::string GWsGenesisHash(64, '0');

        FWsJson BodyWithoutHash(const FWsJson& Stored)
        {
            FWsJson Body = FWsJson::MakeObject();
            for (const auto& Pair : Stored.ObjectValue)
            {
                if (Pair.first == "prev_hash" || Pair.first == "event_hash") continue;
                Body.ObjectValue.emplace(Pair.first, Pair.second);
            }
            return Body;
        }

        std::string EventHashValue(const std::string& PrevHash, const FWsJson& Stored)
        {
            if (WsIsFault(EWsFault::EventSkipHashChain)) return std::string(64, '0');
            return WsCryptoSha256Hex(PrevHash + "|" + WsCanonicalJsonOrEmpty(BodyWithoutHash(Stored)));
        }

        bool JsonContainsString(const FWsJson& Arr, const std::string& Value)
        {
            if (!Arr.IsArray()) return false;
            for (const auto& Item : Arr.ArrayValue)
                if (Item.IsString() && Item.StringValue == Value) return true;
            return false;
        }

        std::string PayloadKeyStringOrEmpty(const FWsJson& Event)
        {
            const FWsJson* K = Event.Find("idempotency_key");
            return (K && K->IsString()) ? K->StringValue : std::string();
        }

        std::string FloatJsonKey(const FWsJson& Value)
        {
            return Value.IsString() ? Value.StringValue : WsCanonicalJsonOrEmpty(Value);
        }
    }

    const char* WsEventErrorName(EWsEventError Error)
    {
        switch (Error)
        {
        case EWsEventError::None: return "None";
        case EWsEventError::EventError: return "EventError";
        case EWsEventError::Conflict: return "ConflictError";
        case EWsEventError::OutOfOrder: return "OutOfOrderError";
        case EWsEventError::Chain: return "ChainError";
        case EWsEventError::UnsupportedSchemaVersion: return "UnsupportedSchemaVersion";
        case EWsEventError::Schema: return "SchemaError";
        }
        return "EventError";
    }

    const char* WsEventGenesisHash() { return WsEventDetail::GWsGenesisHash.c_str(); }
    int32_t WsCurrentSnapshotSchema() { return 2; }

    std::string WsStateHash(const FWsJson& State)
    {
        return WsCryptoBlake2bHex("state\x1f" + WsCanonicalJsonOrEmpty(State), 16);
    }

    std::string WsStableId(const std::string& Prefix, const std::string& Namespace, const FWsJson& KeyObj)
    {
        return Prefix + "_" + WsCryptoBlake2bHex(Namespace + "\x1f" + WsCanonicalJsonOrEmpty(KeyObj), 16);
    }

    std::string WsEventDigest(const std::string& Type, const FWsJson& Payload)
    {
        FWsJson Doc = FWsJson::MakeObject();
        Doc.Set("type", FWsJson::MakeString(Type));
        Doc.Set("payload", Payload);
        return WsCryptoSha256Hex(WsCanonicalJsonOrEmpty(Doc));
    }

    FWsJson WsMakeEvent(const std::string& Type, const FWsJson& Payload, double TimeS,
        const std::string& IdempotencyKey, const std::string& Stream)
    {
        const std::string Key = IdempotencyKey.empty() ? ("body:" + WsEventDigest(Type, Payload)) : IdempotencyKey;
        FWsJson KeyObj = FWsJson::MakeObject();
        KeyObj.Set("stream", FWsJson::MakeString(Stream));
        KeyObj.Set("idempotency_key", FWsJson::MakeString(Key));
        FWsJson Ev = FWsJson::MakeObject();
        Ev.Set("schema", FWsJson::MakeInt(1));
        Ev.Set("stream", FWsJson::MakeString(Stream));
        Ev.Set("event_id", FWsJson::MakeString(WsStableId("evt", "worldsim/event/v1", KeyObj)));
        Ev.Set("idempotency_key", FWsJson::MakeString(Key));
        Ev.Set("time_s", FWsJson::MakeDouble(TimeS));
        Ev.Set("type", FWsJson::MakeString(Type));
        Ev.Set("payload", Payload);
        return Ev;
    }

    FWsEventLog::FWsEventLog(const std::string& InStream, int64_t InFirstSeq)
        : Stream(InStream), HeadHash(WsEventDetail::GWsGenesisHash),
          FirstSeq(InFirstSeq > 0 ? InFirstSeq : 1)
    {
    }

    int64_t FWsEventLog::NextSeq() const
    {
        if (FirstSeq <= 0 || FirstSeq == std::numeric_limits<int64_t>::max()) return 0;
        if (Events.size() > static_cast<size_t>(std::numeric_limits<int64_t>::max() - FirstSeq))
            return 0;
        return FirstSeq + static_cast<int64_t>(Events.size());
    }

    bool FWsEventLog::Append(const FWsJson& Event, FWsAppendResult& Out, bool bHasExpectedSeq, int64_t ExpectedSeq)
    {
        using namespace WsEventDetail;
        Out = FWsAppendResult();
        if (!Event.IsObject())
        {
            Out.Error = EWsEventError::EventError; Out.Message = "event must be an object"; return false;
        }
        const FWsJson* Schema = Event.Find("schema");
        if (!Schema || !Schema->IsInt() || Schema->IntValue != 1)
        {
            Out.Error = EWsEventError::UnsupportedSchemaVersion; Out.Message = "unsupported event schema"; return false;
        }
        const FWsJson* StreamField = Event.Find("stream");
        if (!StreamField || !StreamField->IsString() || StreamField->StringValue != Stream)
        {
            Out.Error = EWsEventError::EventError; Out.Message = "event stream mismatch"; return false;
        }
        const FWsJson* TypeField = Event.Find("type");
        const FWsJson* PayloadField = Event.Find("payload");
        if (!TypeField || !TypeField->IsString() || !PayloadField || !PayloadField->IsObject()
            || !Event.Find("time_s") || !Event.Find("time_s")->IsNumber()
            || !std::isfinite(Event.Find("time_s")->AsDouble()))
        {
            Out.Error = EWsEventError::EventError; Out.Message = "event fields missing or non-finite"; return false;
        }
        const int64_t NextSequence = NextSeq();
        const std::string Type = TypeField->StringValue;
        const std::string Key = PayloadKeyStringOrEmpty(Event).empty()
            ? ("body:" + WsEventDigest(Type, *PayloadField)) : PayloadKeyStringOrEmpty(Event);
        const FWsJson* EidField = Event.Find("event_id");
        const std::string Eid = (EidField && EidField->IsString() && !EidField->StringValue.empty())
            ? EidField->StringValue : [&]()
            {
                FWsJson KeyObj = FWsJson::MakeObject();
                KeyObj.Set("stream", FWsJson::MakeString(Stream));
                KeyObj.Set("idempotency_key", FWsJson::MakeString(Key));
                return WsStableId("evt", "worldsim/event/v1", KeyObj);
            }();
        const std::string Digest = WsEventDigest(Type, *PayloadField);

        if (!WsIsFault(EWsFault::EventNoDedupe))
        {
            const auto SeenIt = Seen.find(Eid);
            if (SeenIt != Seen.end())
            {
                if (SeenIt->second.first != Digest)
                {
                    Out.Error = EWsEventError::Conflict;
                    Out.Message = "event_id " + Eid + " reused with different payload";
                    return false;
                }
                Out.Status = "duplicate_noop";
                Out.Seq = SeenIt->second.second;
                Out.EventId = Eid;
                return true;
            }
            const auto KeyIt = KeyIndex.find(Key);
            if (KeyIt != KeyIndex.end())
            {
                if (KeyIt->second.second != Digest)
                {
                    Out.Error = EWsEventError::Conflict;
                    Out.Message = "idempotency_key " + Key + " reused with different payload";
                    return false;
                }
                const std::string OldEid = KeyIt->second.first;
                Out.Status = "duplicate_noop";
                Out.Seq = Seen[OldEid].second;
                Out.EventId = OldEid;
                return true;
            }
            if (bHasExpectedSeq && ExpectedSeq != NextSequence)
            {
                Out.Error = EWsEventError::OutOfOrder;
                Out.Message = "expected seq mismatch";
                return false;
            }
            const FWsJson* SeqField = Event.Find("seq");
            if (SeqField && !SeqField->IsNull() && (!SeqField->IsInt() || SeqField->IntValue != NextSequence))
            {
                Out.Error = EWsEventError::OutOfOrder;
                Out.Message = "event seq mismatch";
                return false;
            }
        }

        if (NextSequence < FirstSeq || NextSequence >= std::numeric_limits<int64_t>::max())
        {
            Out.Error = EWsEventError::OutOfOrder;
            Out.Message = "event sequence exhausted";
            return false;
        }
        const int64_t Seq = NextSequence;
        FWsJson Stored = FWsJson::MakeObject();
        Stored.Set("schema", FWsJson::MakeInt(1));
        Stored.Set("stream", FWsJson::MakeString(Stream));
        Stored.Set("seq", FWsJson::MakeInt(Seq));
        Stored.Set("event_id", FWsJson::MakeString(Eid));
        Stored.Set("idempotency_key", FWsJson::MakeString(Key));
        Stored.Set("time_s", FWsJson::MakeDouble(Event.Find("time_s")->AsDouble()));
        Stored.Set("type", FWsJson::MakeString(Type));
        Stored.Set("payload", *PayloadField);
        Stored.Set("prev_hash", FWsJson::MakeString(HeadHash));
        const std::string EventHash = EventHashValue(HeadHash, Stored);
        Stored.Set("event_hash", FWsJson::MakeString(EventHash));
        Events.push_back(Stored);
        HeadHash = EventHash;
        Seen.emplace(Eid, std::make_pair(Digest, Seq));
        KeyIndex.emplace(Key, std::make_pair(Eid, Digest));
        Out.Status = "appended";
        Out.Seq = Seq;
        Out.EventId = Eid;
        Out.EventHash = EventHash;
        return true;
    }

    FWsChainResult WsVerifyEventChain(const std::vector<FWsJson>& Events, int64_t FirstSeq, const std::string& ExpectedPrev)
    {
        using namespace WsEventDetail;
        FWsChainResult Result;
        std::string Prev = ExpectedPrev;
        int64_t Seq = FirstSeq;
        const bool bSkipHash = WsIsFault(EWsFault::EventSkipHashChain);
        std::set<std::string> SeenIds;
        for (const FWsJson& Ev : Events)
        {
            const FWsJson* Schema = Ev.Find("schema");
            if (!Schema || !Schema->IsInt() || Schema->IntValue != 1)
            {
                Result.Error = EWsEventError::UnsupportedSchemaVersion;
                Result.Message = "unsupported event schema";
                return Result;
            }
            const FWsJson* SeqField = Ev.Find("seq");
            if (!SeqField || !SeqField->IsInt() || SeqField->IntValue != Seq)
            {
                Result.Error = EWsEventError::OutOfOrder;
                Result.Message = "out-of-order event at seq " + std::to_string(Seq);
                return Result;
            }
            const FWsJson* EidField = Ev.Find("event_id");
            const std::string Eid = (EidField && EidField->IsString()) ? EidField->StringValue : std::string();
            if (!bSkipHash)
            {
                const FWsJson* PrevField = Ev.Find("prev_hash");
                if (!PrevField || !PrevField->IsString() || PrevField->StringValue != Prev)
                {
                    Result.Error = EWsEventError::Chain;
                    Result.Message = "prev_hash mismatch at seq " + std::to_string(Seq);
                    return Result;
                }
                if (SeenIds.count(Eid))
                {
                    Result.Error = EWsEventError::Conflict;
                    Result.Message = "duplicate event_id in log at seq " + std::to_string(Seq);
                    return Result;
                }
                const std::string ExpectedHash = WsCryptoSha256Hex(Prev + "|" + WsCanonicalJsonOrEmpty(BodyWithoutHash(Ev)));
                const FWsJson* HashField = Ev.Find("event_hash");
                if (!HashField || !HashField->IsString() || HashField->StringValue != ExpectedHash)
                {
                    Result.Error = EWsEventError::Chain;
                    Result.Message = "event hash mismatch at seq " + std::to_string(Seq);
                    return Result;
                }
                FWsJson KeyObj = FWsJson::MakeObject();
                const FWsJson* StreamField = Ev.Find("stream");
                const FWsJson* KeyField = Ev.Find("idempotency_key");
                KeyObj.Set("stream", StreamField ? *StreamField : FWsJson::MakeNull());
                KeyObj.Set("idempotency_key", KeyField ? *KeyField : FWsJson::MakeNull());
                const std::string ExpectedId = WsStableId("evt", "worldsim/event/v1", KeyObj);
                if (Eid != ExpectedId)
                {
                    Result.Error = EWsEventError::Chain;
                    Result.Message = "event_id mismatch at seq " + std::to_string(Seq);
                    return Result;
                }
            }
            SeenIds.insert(Eid);
            const FWsJson* HashField = Ev.Find("event_hash");
            if (HashField && HashField->IsString()) Prev = HashField->StringValue;
            ++Seq;
        }
        Result.HeadHash = Prev;
        return Result;
    }

    FWsChainResult FWsEventLog::Verify() const
    {
        return WsVerifyEventChain(Events, 1, WsEventDetail::GWsGenesisHash);
    }

    std::vector<FWsJson> FWsEventLog::TailAfter(int64_t Seq) const
    {
        std::vector<FWsJson> Out;
        for (const auto& Ev : Events)
        {
            const FWsJson* S = Ev.Find("seq");
            if (S && S->IsInt() && S->IntValue > Seq) Out.push_back(Ev);
        }
        return Out;
    }

    FWsJson FWsEventLog::ToJson() const
    {
        FWsJson Doc = FWsJson::MakeObject();
        Doc.Set("schema", FWsJson::MakeInt(1));
        Doc.Set("stream", FWsJson::MakeString(Stream));
        Doc.Set("head_hash", FWsJson::MakeString(HeadHash));
        FWsJson Arr = FWsJson::MakeArray();
        for (const auto& Ev : Events) Arr.Push(Ev);
        Doc.Set("events", Arr);
        return Doc;
    }

    FWsJson WsNewEventState()
    {
        FWsJson St = FWsJson::MakeObject();
        St.Set("time_s", FWsJson::MakeDouble(0.0));
        St.Set("entities", FWsJson::MakeObject());
        St.Set("stocks", FWsJson::MakeObject());
        St.Set("applied", FWsJson::MakeArray());
        return St;
    }

    bool WsApplyEvent(FWsJson& State, const FWsJson& Event, EWsEventError& OutError, std::string& OutMessage)
    {
        OutError = EWsEventError::None;
        OutMessage.clear();
        if (!State.IsObject() || !State.Find("applied"))
        {
            OutError = EWsEventError::EventError; OutMessage = "state missing applied"; return false;
        }
        const FWsJson* EidField = Event.Find("event_id");
        if (!EidField || !EidField->IsString())
        {
            OutError = EWsEventError::EventError; OutMessage = "event missing event_id"; return false;
        }
        const std::string Eid = EidField->StringValue;
        if (!WsIsFault(EWsFault::EventNoDedupe) && WsEventDetail::JsonContainsString(*State.Find("applied"), Eid))
        {
            return true;
        }
        const FWsJson* TypeField = Event.Find("type");
        const FWsJson* Payload = Event.Find("payload");
        if (!TypeField || !Payload || !Payload->IsObject())
        {
            OutError = EWsEventError::EventError; OutMessage = "event missing type/payload"; return false;
        }
        const std::string Type = TypeField->StringValue;
        FWsJson& Applied = *State.Find("applied");
        FWsJson& Entities = *State.Find("entities");
        FWsJson& Stocks = *State.Find("stocks");
        if (Type == "entity.created")
        {
            const FWsJson* Id = Payload->Find("id");
            const FWsJson* X = Payload->Find("x_m");
            const FWsJson* Region = Payload->Find("region");
            if (!Id || !Id->IsString() || !X || !X->IsNumber() || !std::isfinite(X->AsDouble())
                || !Region || !Region->IsString())
            {
                OutError = EWsEventError::EventError; OutMessage = "entity.created payload invalid"; return false;
            }
            FWsJson Ent = FWsJson::MakeObject();
            Ent.Set("x_m", FWsJson::MakeDouble(X->AsDouble()));
            Ent.Set("region", *Region);
            Entities.Set(Id->StringValue, Ent);
        }
        else if (Type == "entity.moved")
        {
            const FWsJson* Id = Payload->Find("id");
            const FWsJson* X = Payload->Find("x_m");
            const FWsJson* Region = Payload->Find("region");
            if (!Id || !Id->IsString() || !X || !X->IsNumber() || !std::isfinite(X->AsDouble())
                || !Region || !Region->IsString())
            {
                OutError = EWsEventError::EventError; OutMessage = "entity.moved payload invalid"; return false;
            }
            FWsJson* Existing = Entities.Find(Id->StringValue);
            if (!Existing)
            {
                OutError = EWsEventError::EventError; OutMessage = "unknown entity " + Id->StringValue; return false;
            }
            Existing->Set("x_m", FWsJson::MakeDouble(X->AsDouble()));
            Existing->Set("region", *Region);
        }
        else if (Type == "stock.transferred")
        {
            const FWsJson* Mat = Payload->Find("material");
            const FWsJson* Amt = Payload->Find("amount_kg");
            if (!Mat || !Mat->IsString() || !Amt || !Amt->IsNumber())
            {
                OutError = EWsEventError::EventError; OutMessage = "stock.transferred payload invalid"; return false;
            }
            const double Amount = Amt->AsDouble();
            if (!std::isfinite(Amount) || Amount < 0.0)
            {
                OutError = EWsEventError::EventError; OutMessage = "invalid transfer amount"; return false;
            }
            const FWsJson* Old = Stocks.Find(Mat->StringValue);
            const double Base = Old ? Old->AsDouble() : 0.0;
            const double NewAmount = Base + Amount;
            if (!std::isfinite(Base) || !std::isfinite(NewAmount))
            {
                OutError = EWsEventError::EventError; OutMessage = "transfer overflow"; return false;
            }
            Stocks.Set(Mat->StringValue, FWsJson::MakeDouble(NewAmount));
        }
        else if (Type == "clock.advanced")
        {
            const FWsJson* Sec = Payload->Find("seconds");
            if (!Sec || !Sec->IsNumber() || !std::isfinite(Sec->AsDouble()))
            {
                OutError = EWsEventError::EventError; OutMessage = "clock.advanced payload invalid"; return false;
            }
            const FWsJson* Time = State.Find("time_s");
            const double BaseTime = Time ? Time->AsDouble() : 0.0;
            const double NewTime = BaseTime + Sec->AsDouble();
            if (!std::isfinite(BaseTime) || !std::isfinite(NewTime))
            {
                OutError = EWsEventError::EventError; OutMessage = "clock overflow"; return false;
            }
            State.Set("time_s", FWsJson::MakeDouble(NewTime));
        }
        else
        {
            OutError = EWsEventError::EventError; OutMessage = "unknown event type " + Type; return false;
        }
        Applied.Push(FWsJson::MakeString(Eid));
        return true;
    }

    FWsReplayResult WsReplayFromGenesis(const std::vector<FWsJson>& Events, const FWsJson* InitialState)
    {
        FWsReplayResult R;
        const FWsChainResult Chain = WsVerifyEventChain(Events);
        if (Chain.Error != EWsEventError::None)
        {
            R.Error = Chain.Error; R.Message = Chain.Message; return R;
        }
        R.State = InitialState ? *InitialState : WsNewEventState();
        for (const auto& Ev : Events)
        {
            EWsEventError E; std::string M;
            if (!WsApplyEvent(R.State, Ev, E, M)) { R.Error = E; R.Message = M; return R; }
        }
        R.StateHash = WsStateHash(R.State);
        R.HeadHash = Chain.HeadHash;
        if (!Events.empty()) R.LastSeq = Events.back().Find("seq")->IntValue;
        return R;
    }

    FWsJson WsMakeSnapshot(const FWsJson& State, const std::string& LogHeadHash, int64_t LastSeq, int32_t SchemaVersion)
    {
        FWsJson Snap = FWsJson::MakeObject();
        Snap.Set("schema_version", FWsJson::MakeInt(SchemaVersion));
        const FWsJson* Time = State.Find("time_s");
        Snap.Set("time_s", FWsJson::MakeDouble(Time ? Time->AsDouble() : 0.0));
        Snap.Set("last_seq", FWsJson::MakeInt(LastSeq));
        Snap.Set("log_head_hash", FWsJson::MakeString(LogHeadHash));
        Snap.Set("state", State);
        Snap.Set("state_hash", FWsJson::MakeString(WsStateHash(State)));
        return Snap;
    }

    FWsReplayResult WsReplayFromSnapshot(const FWsJson& Snapshot, const std::vector<FWsJson>& Tail)
    {
        FWsReplayResult R;
        if (!Snapshot.IsObject())
        {
            R.Error = EWsEventError::Schema; R.Message = "snapshot must be an object"; return R;
        }
        const FWsJson* Ver = Snapshot.Find("schema_version");
        if (!Ver || !Ver->IsInt() || (Ver->IntValue != 2 && Ver->IntValue != 1))
        {
            R.Error = EWsEventError::UnsupportedSchemaVersion; R.Message = "unsupported snapshot schema"; return R;
        }
        const FWsJson* State = Snapshot.Find("state");
        const FWsJson* Hash = Snapshot.Find("state_hash");
        if (!State || !Hash || !Hash->IsString())
        {
            R.Error = EWsEventError::Schema; R.Message = "snapshot missing state/state_hash"; return R;
        }
        if (WsStateHash(*State) != Hash->StringValue)
        {
            R.Error = EWsEventError::Schema; R.Message = "snapshot state_hash mismatch"; return R;
        }
        R.State = *State;
        const int64_t SnapLast = Snapshot.Find("last_seq")->IntValue;
        const std::string SnapHead = Snapshot.Find("log_head_hash")->StringValue;
        const int64_t FirstSeq = SnapLast + 1;
        if (!Tail.empty())
        {
            const FWsJson* First = Tail.front().Find("seq");
            if (!First || !First->IsInt() || First->IntValue != FirstSeq)
            {
                R.Error = EWsEventError::OutOfOrder; R.Message = "tail start seq mismatch"; return R;
            }
            const FWsChainResult Chain = WsVerifyEventChain(Tail, FirstSeq, SnapHead);
            if (Chain.Error != EWsEventError::None)
            {
                R.Error = Chain.Error; R.Message = Chain.Message; return R;
            }
            for (const auto& Ev : Tail)
            {
                EWsEventError E; std::string M;
                if (!WsApplyEvent(R.State, Ev, E, M)) { R.Error = E; R.Message = M; return R; }
            }
            R.HeadHash = Chain.HeadHash;
            R.LastSeq = Tail.back().Find("seq")->IntValue;
        }
        else
        {
            R.HeadHash = SnapHead;
            R.LastSeq = SnapLast;
        }
        R.StateHash = WsStateHash(R.State);
        return R;
    }

    FWsJson WsMakeLegacyV1State(const FWsJson& State)
    {
        FWsJson St = State;
        FWsJson Stocks = FWsJson::MakeObject();
        if (const FWsJson* Existing = St.Find("stocks")) Stocks = *Existing;
        St.ObjectValue.erase("stocks");
        St.ObjectValue.erase("units");
        St.Set("stock", Stocks);
        return St;
    }

    FWsJson WsMakeLegacyV1Snapshot(const FWsJson& State, const std::string& LogHeadHash, int64_t LastSeq)
    {
        const FWsJson Legacy = WsMakeLegacyV1State(State);
        const FWsJson* Time = Legacy.Find("time_s");
        FWsJson Snap = FWsJson::MakeObject();
        Snap.Set("schema_version", FWsJson::MakeInt(1));
        Snap.Set("time_s", FWsJson::MakeDouble(Time ? Time->AsDouble() : 0.0));
        Snap.Set("last_seq", FWsJson::MakeInt(LastSeq));
        Snap.Set("log_head_hash", FWsJson::MakeString(LogHeadHash));
        Snap.Set("state", Legacy);
        Snap.Set("state_hash", FWsJson::MakeString(WsStateHash(Legacy)));
        return Snap;
    }

    FWsMigrateResult WsMigrateSnapshot(const FWsJson& Snapshot)
    {
        FWsMigrateResult R;
        if (!Snapshot.IsObject())
        {
            R.Error = EWsEventError::Schema; R.Message = "snapshot must be an object"; return R;
        }
        const FWsJson* Ver = Snapshot.Find("schema_version");
        if (Ver && Ver->IsInt() && Ver->IntValue == 2)
        {
            R.Snapshot = Snapshot;
            return R;
        }
        if (!Ver || !Ver->IsInt() || Ver->IntValue != 1)
        {
            R.Error = EWsEventError::UnsupportedSchemaVersion; R.Message = "cannot migrate snapshot schema"; return R;
        }
        const FWsJson* State = Snapshot.Find("state");
        const FWsJson* Hash = Snapshot.Find("state_hash");
        if (!State || !Hash || !Hash->IsString() || WsStateHash(*State) != Hash->StringValue)
        {
            R.Error = EWsEventError::Schema; R.Message = "legacy snapshot state hash mismatch"; return R;
        }
        R.Snapshot = Snapshot;
        FWsJson& St = *R.Snapshot.Find("state");
        if (!St.Find("stocks"))
        {
            FWsJson Stock = FWsJson::MakeObject();
            if (const FWsJson* Old = St.Find("stock")) Stock = *Old;
            St.ObjectValue.erase("stock");
            St.Set("stocks", Stock);
        }
        else
        {
            St.ObjectValue.erase("stock");
        }
        St.Set("units", FWsJson::MakeString("SI"));
        if (WsIsFault(EWsFault::MigrationDropId))
        {
            FWsJson Entities = FWsJson::MakeObject();
            int32_t I = 0;
            if (const FWsJson* Old = St.Find("entities"))
            {
                for (const auto& Pair : Old->ObjectValue)
                    Entities.Set("ent_migrated_" + std::to_string(I++), Pair.second);
            }
            St.Set("entities", Entities);
        }
        R.Snapshot.Set("schema_version", FWsJson::MakeInt(2));
        R.Snapshot.Set("state_hash", FWsJson::MakeString(WsStateHash(St)));
        if (const FWsJson* Time = St.Find("time_s"))
        {
            R.Snapshot.Set("time_s", FWsJson::MakeDouble(Time->AsDouble()));
        }
        FWsJson Mig = FWsJson::MakeArray();
        Mig.Push(FWsJson::MakeString("v1_to_v2"));
        R.Snapshot.Set("migrations", Mig);
        return R;
    }
}
