#include "WorldSimNative/WorldSimNativeRegion.h"

#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <cmath>

namespace WorldSimNative
{
    namespace WsRegionDetail
    {
        FWsJson MakeObjectEntry(double XM, double MassKg, double CargoKg)
        {
            FWsJson Obj = FWsJson::MakeObject();
            Obj.Set("x_m", FWsJson::MakeDouble(XM));
            Obj.Set("mass_kg", FWsJson::MakeDouble(MassKg));
            Obj.Set("cargo_kg", FWsJson::MakeDouble(CargoKg));
            return Obj;
        }

        void DoTransfer(FWsJson& State, const std::string& Src, const std::string& Dst, double CrossingTime)
        {
            FWsJson& Obj = *State.Find("object");
            const std::string Oid = Obj.Find("id")->StringValue;
            const double Cargo = Obj.Find("cargo_kg")->AsDouble();
            FWsJson& Regions = *State.Find("regions");
            FWsJson& SrcReg = *Regions.Find(Src);
            FWsJson& DstReg = *Regions.Find(Dst);
            FWsJson& SrcObjects = *SrcReg.Find("objects");
            const auto It = SrcObjects.ObjectValue.find(Oid);
            if (It == SrcObjects.ObjectValue.end()) return;
            FWsJson Entry = It->second;
            SrcObjects.ObjectValue.erase(It);
            DstReg.Find("objects")->Set(Oid, Entry);
            SrcReg.Set("cargo_kg", FWsJson::MakeDouble(SrcReg.Find("cargo_kg")->AsDouble() - Cargo));
            DstReg.Set("cargo_kg", FWsJson::MakeDouble(DstReg.Find("cargo_kg")->AsDouble() + Cargo));
            if (WsIsFault(EWsFault::RegionCrossDuplicate))
            {
                DstReg.Set("cargo_kg", FWsJson::MakeDouble(DstReg.Find("cargo_kg")->AsDouble() + Cargo));
            }
            Obj.Set("region", FWsJson::MakeString(Dst));
            const int32_t Count = WsIsFault(EWsFault::RegionCrossDuplicate) ? 2 : 1;
            for (int32_t i = 0; i < Count; ++i)
            {
                FWsJson Key = FWsJson::MakeObject();
                Key.Set("object", FWsJson::MakeString(Oid));
                Key.Set("from", FWsJson::MakeString(Src));
                Key.Set("to", FWsJson::MakeString(Dst));
                Key.Set("time_s", FWsJson::MakeDouble(WsPythonRound(CrossingTime, 9)));
                FWsJson Rec = FWsJson::MakeObject();
                Rec.Set("event_id", FWsJson::MakeString(WsStableId("rgt", "worldsim/region-transfer/v1", Key)));
                Rec.Set("object_id", FWsJson::MakeString(Oid));
                Rec.Set("from", FWsJson::MakeString(Src));
                Rec.Set("to", FWsJson::MakeString(Dst));
                Rec.Set("time_s", FWsJson::MakeDouble(CrossingTime));
                Rec.Set("cargo_kg", FWsJson::MakeDouble(Cargo));
                State.Find("transfers")->Push(std::move(Rec));
            }
        }

        bool ValidateWorld(const FWsJson& State)
        {
            return State.IsObject() && State.Find("time_s") && State.Find("object")
                && State.Find("regions") && State.Find("transfers")
                && State.Find("object")->IsObject() && State.Find("regions")->IsObject();
        }
    }

    std::string WsRegionDefaultObjectId()
    {
        using namespace WsRegionDetail;
        FWsJson Key = FWsJson::MakeObject();
        Key.Set("name", FWsJson::MakeString("caravan_0"));
        return WsStableId("ent", "worldsim/moving-object/v1", Key);
    }

    std::string WsRegionOfX(double XM) { return XM < 0.0 ? "R_A" : "R_B"; }

    FWsJson WsRegionNewWorld(const std::string& ObjectId)
    {
        using namespace WsRegionDetail;
        const std::string Oid = ObjectId.empty() ? WsRegionDefaultObjectId() : ObjectId;
        FWsJson Obj = FWsJson::MakeObject();
        Obj.Set("id", FWsJson::MakeString(Oid));
        Obj.Set("x_m", FWsJson::MakeDouble(-50.0));
        Obj.Set("v_m_s", FWsJson::MakeDouble(20.0));
        Obj.Set("mass_kg", FWsJson::MakeDouble(100.0));
        Obj.Set("cargo_kg", FWsJson::MakeDouble(50.0));
        Obj.Set("region", FWsJson::MakeString("R_A"));

        FWsJson RegA = FWsJson::MakeObject();
        FWsJson ObjA = FWsJson::MakeObject();
        ObjA.Set(Oid, MakeObjectEntry(-50.0, 100.0, 50.0));
        RegA.Set("objects", ObjA);
        RegA.Set("cargo_kg", FWsJson::MakeDouble(50.0));
        FWsJson RegB = FWsJson::MakeObject();
        RegB.Set("objects", FWsJson::MakeObject());
        RegB.Set("cargo_kg", FWsJson::MakeDouble(0.0));
        FWsJson Regions = FWsJson::MakeObject();
        Regions.Set("R_A", RegA);
        Regions.Set("R_B", RegB);

        FWsJson State = FWsJson::MakeObject();
        State.Set("schema_version", FWsJson::MakeInt(1));
        State.Set("time_s", FWsJson::MakeDouble(0.0));
        State.Set("object", Obj);
        State.Set("regions", Regions);
        State.Set("transfers", FWsJson::MakeArray());
        return State;
    }

    bool WsRegionAdvanceTo(FWsJson& State, double TTarget, std::string& OutError)
    {
        using namespace WsRegionDetail;
        if (!ValidateWorld(State))
        {
            OutError = "region state is malformed";
            return false;
        }
        if (!std::isfinite(TTarget))
        {
            OutError = "time must be finite";
            return false;
        }
        const double T0 = State.Find("time_s")->AsDouble();
        if (TTarget < T0 - 1e-12)
        {
            OutError = "time must not go backwards";
            return false;
        }
        FWsJson& Obj = *State.Find("object");
        const double V = Obj.Find("v_m_s")->AsDouble();
        const double X0 = Obj.Find("x_m")->AsDouble();
        const double X1 = X0 + V * (TTarget - T0);
        if (X0 < 0.0 && X1 >= 0.0)
        {
            const double Tc = T0 + (-X0) / V;
            DoTransfer(State, "R_A", "R_B", Tc);
        }
        else if (X0 >= 0.0 && X1 < 0.0)
        {
            const double Tc = T0 + X0 / (-V);
            DoTransfer(State, "R_B", "R_A", Tc);
        }
        Obj.Set("x_m", FWsJson::MakeDouble(X1));
        const std::string NewRegion = WsRegionOfX(X1);
        Obj.Set("region", FWsJson::MakeString(NewRegion));
        FWsJson& Regions = *State.Find("regions");
        FWsJson& Reg = *Regions.Find(NewRegion);
        FWsJson& RegObjects = *Reg.Find("objects");
        const std::string Oid = Obj.Find("id")->StringValue;
        if (FWsJson* Existing = RegObjects.Find(Oid))
        {
            Existing->Set("x_m", FWsJson::MakeDouble(X1));
        }
        else
        {
            for (auto& Pair : Regions.ObjectValue)
            {
                Pair.second.Find("objects")->ObjectValue.erase(Oid);
            }
            RegObjects.Set(Oid, MakeObjectEntry(X1, Obj.Find("mass_kg")->AsDouble(), Obj.Find("cargo_kg")->AsDouble()));
        }
        State.Set("time_s", FWsJson::MakeDouble(TTarget));
        OutError.clear();
        return true;
    }

    std::string WsRegionSerializeState(const FWsJson& State)
    {
        return WsCanonicalJsonOrEmpty(State);
    }

    bool WsRegionDeserializeState(const std::string& Bytes, FWsJson& OutState, std::string& OutError)
    {
        if (!WsParseJsonStrict(Bytes, OutState, OutError)) return false;
        if (!WsRegionDetail::ValidateWorld(OutState))
        {
            OutError = "region state is malformed";
            return false;
        }
        return true;
    }

    FWsJson WsRegionSnapshotView(const FWsJson& State)
    {
        FWsJson View = FWsJson::MakeObject();
        View.Set("schema_version", *State.Find("schema_version"));
        View.Set("time_s", *State.Find("time_s"));
        View.Set("object", *State.Find("object"));
        View.Set("regions", *State.Find("regions"));
        View.Set("transfers", *State.Find("transfers"));
        return View;
    }

    std::string WsRegionWorldHash(const FWsJson& State) { return WsStateHash(State); }

    double WsRegionTotalCargo(const FWsJson& State)
    {
        double Sum = 0.0;
        const FWsJson* Regions = State.Find("regions");
        if (!Regions || !Regions->IsObject()) return 0.0;
        for (const auto& Pair : Regions->ObjectValue)
            Sum += Pair.second.Find("cargo_kg")->AsDouble();
        return Sum;
    }

    int32_t WsRegionObjectMembershipCount(const FWsJson& State)
    {
        const FWsJson* Obj = State.Find("object");
        const FWsJson* Regions = State.Find("regions");
        if (!Obj || !Regions || !Regions->IsObject()) return 0;
        const std::string Oid = Obj->Find("id")->StringValue;
        int32_t Count = 0;
        for (const auto& Pair : Regions->ObjectValue)
        {
            const FWsJson* Objects = Pair.second.Find("objects");
            if (Objects && Objects->Find(Oid)) ++Count;
        }
        return Count;
    }
}
