#include "WorldSimNative/WorldSimNativeEconomy.h"

#include "WorldSimNative/WorldSimNativeFaults.h"

#include <cmath>

namespace WorldSimNative
{
    FWsJson FWsCausalTrace::ToJson() const
    {
        FWsJson O = FWsJson::MakeObject();
        O.Set("root_cause", FWsJson::MakeString(RootCause));
        FWsJson PathJson = FWsJson::MakeArray();
        for (const auto& P : Path) PathJson.Push(FWsJson::MakeString(P));
        O.Set("path", PathJson);
        O.Set("sink_deficit_kg", FWsJson::MakeDouble(SinkDeficitKg));
        O.Set("converted_grain_kg", FWsJson::MakeDouble(ConvertedGrainKg));
        O.Set("observed_source_shortfall_kg", FWsJson::MakeDouble(ObservedSourceShortfallKg));
        O.Set("deficit_start_s", bHasDeficitStart ? FWsJson::MakeDouble(DeficitStartS) : FWsJson::MakeNull());
        O.Set("nominal_source_rate_kg_s", FWsJson::MakeDouble(NominalSourceRateKgS));
        O.Set("intervals", IntervalsJson);
        O.Set("attribution_complete", FWsJson::MakeBool(bAttributionComplete));
        return O;
    }

    FWsCausalTrace WsEconCausalTrace(const FWsEconNetwork& Net, const FWsEconSim& Sim,
        const std::string& SinkId, const std::string& SourceId)
    {
        struct FProcessRef { std::string Id; std::string Input; double Fraction = 0.0; };
        std::map<std::string, FProcessRef> ProcessesByOutput;
        for (const auto& P : Net.Processes)
        {
            for (const auto& Out : P.Outputs)
            {
                if (Out.first == "bread" || Out.first == "flour" || Out.first == "grain")
                    ProcessesByOutput[Out.first] = FProcessRef{P.Id, P.Input, Out.second};
            }
        }
        const FWsEconSink* Sink = nullptr;
        for (const auto& S : Net.Sinks) if (S.Id == SinkId) Sink = &S;
        const FWsEconSource* Source = nullptr;
        for (const auto& S : Net.Sources) if (S.Id == SourceId) Source = &S;
        FWsCausalTrace Trace;
        if (!Sink || !Source)
        {
            Trace.RootCause = SourceId;
            Trace.Path = {SinkId};
            Trace.bAttributionComplete = false;
            return Trace;
        }
        const double Nominal = Net.SourceRate(*Source, 0.0);
        Trace.NominalSourceRateKgS = Nominal;
        double DeficitKg = 0.0;
        double ConvertedGrainKg = 0.0;
        double ObservedShortfall = 0.0;
        bool bHasDeficitStart = false;
        double DeficitStart = 0.0;
        Trace.IntervalsJson = FWsJson::MakeArray();
        for (const auto& Iv : Sim.Intervals)
        {
            const double T0 = Iv.T0, T1 = Iv.T1;
            const double Dt = T1 - T0;
            const double Dem = Net.SinkDemand(*Sink, T0);
            const double Actual = Iv.Rates.Sinks.at(SinkId);
            const double DRate = std::max(0.0, Dem - Actual);
            if (DRate > 1e-12)
            {
                const double D = DRate * Dt;
                DeficitKg += D;
                double Amount = D;
                std::string Mat = Sink->Material;
                double GrainEquiv = D;
                while (ProcessesByOutput.count(Mat))
                {
                    const FProcessRef& Ref = ProcessesByOutput.at(Mat);
                    const double AmountNeeded = Amount / Ref.Fraction;
                    Amount = AmountNeeded;
                    Mat = Ref.Input;
                    GrainEquiv = AmountNeeded;
                }
                if (WsIsFault(EWsFault::EconomyMutateCausalRoot)) GrainEquiv *= 0.5;
                ConvertedGrainKg += GrainEquiv;
                const double SrcRate = Iv.Rates.Sources.at(SourceId);
                const double Shortfall = std::max(0.0, Nominal - SrcRate) * Dt;
                ObservedShortfall += Shortfall;
                if (!bHasDeficitStart) { bHasDeficitStart = true; DeficitStart = T0; }
                FWsJson Rec = FWsJson::MakeObject();
                Rec.Set("t0", FWsJson::MakeDouble(T0));
                Rec.Set("t1", FWsJson::MakeDouble(T1));
                Rec.Set("demand_kg_s", FWsJson::MakeDouble(Dem));
                Rec.Set("actual_kg_s", FWsJson::MakeDouble(Actual));
                Rec.Set("deficit_kg", FWsJson::MakeDouble(D));
                Rec.Set("grain_equiv_kg", FWsJson::MakeDouble(GrainEquiv));
                Rec.Set("source_rate_kg_s", FWsJson::MakeDouble(SrcRate));
                Rec.Set("source_shortfall_kg", FWsJson::MakeDouble(Shortfall));
                Trace.IntervalsJson.Push(std::move(Rec));
            }
        }
        std::vector<std::string> Path;
        Path.push_back(SinkId);
        std::string Mat = Sink->Material;
        while (ProcessesByOutput.count(Mat))
        {
            const FProcessRef& Ref = ProcessesByOutput.at(Mat);
            Path.push_back(Ref.Id);
            Mat = Ref.Input;
        }
        Path.push_back(SourceId);
        Trace.RootCause = SourceId;
        Trace.Path = Path;
        Trace.SinkDeficitKg = DeficitKg;
        Trace.ConvertedGrainKg = ConvertedGrainKg;
        Trace.ObservedSourceShortfallKg = ObservedShortfall;
        Trace.DeficitStartS = DeficitStart;
        Trace.bHasDeficitStart = bHasDeficitStart;
        Trace.bAttributionComplete = std::fabs(ConvertedGrainKg * 0.75 - DeficitKg)
            <= 1e-6 * std::max(1.0, DeficitKg);
        return Trace;
    }
}
