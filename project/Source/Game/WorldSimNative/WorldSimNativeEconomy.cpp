#include "WorldSimNative/WorldSimNativeEconomy.h"

#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <algorithm>
#include <cmath>

namespace WorldSimNative
{
    namespace WsEconDetail
    {
        const double GWsEconEps = 1e-12;

        double RateFromSchedule(const std::vector<FWsSchedulePoint>& Schedule, double T)
        {
            double Rate = 0.0;
            for (const auto& P : Schedule)
            {
                if (P.T <= T + 1e-9) Rate = P.Rate;
                else break;
            }
            return Rate;
        }

        double NextScheduleChange(const std::vector<FWsSchedulePoint>& Schedule, double T, double TEnd)
        {
            for (const auto& P : Schedule)
                if (P.T > T + 1e-9) return std::min(P.T, TEnd);
            return TEnd;
        }

        void ApplyRatesDt(const FWsEconNetwork& Net, std::map<std::string, double>& Stocks,
            std::map<std::string, FWsEconLedgerEntry>& Ledger, const FWsEconRates& Rates, double Dt)
        {
            for (const auto& M : Net.Materials)
            {
                double& V = Stocks[M];
                V = V + Rates.Derivative.at(M) * Dt;
                if (V > -1e-9 && V < 0.0) V = 0.0;
            }
            for (const auto& Src : Net.Sources)
            {
                const double Q = Rates.Sources.at(Src.Id);
                Ledger[Src.Material].SourceIn += Q * Dt;
            }
            const double Fac = WsIsFault(EWsFault::EconomyCreateMass) ? 1.05 : 1.0;
            for (const auto& P : Net.Processes)
            {
                const double Q = Rates.Processes.at(P.Id);
                Ledger[P.Input].ProcessIn += Q * Dt;
                for (const auto& Out : P.Outputs)
                    Ledger[Out.first].ProcessOut += Q * Out.second * Fac * Dt;
            }
            for (const auto& Sk : Net.Sinks)
            {
                const double Q = Rates.Sinks.at(Sk.Id);
                Ledger[Sk.Material].SinkOut += Q * Dt;
            }
        }

        FWsJson RatesToJson(const FWsEconRates& Rates, const FWsEconNetwork& Net)
        {
            FWsJson Obj = FWsJson::MakeObject();
            auto MakeMap = [](const std::map<std::string, double>& Map, const std::vector<std::string>& Keys)
            {
                FWsJson O = FWsJson::MakeObject();
                if (!Keys.empty())
                {
                    for (const auto& K : Keys) O.Set(K, FWsJson::MakeDouble(Map.at(K)));
                }
                else
                {
                    for (const auto& P : Map) O.Set(P.first, FWsJson::MakeDouble(P.second));
                }
                return O;
            };
            std::vector<std::string> SrcIds, ProcIds, SinkIds;
            for (const auto& S : Net.Sources) SrcIds.push_back(S.Id);
            for (const auto& P : Net.Processes) ProcIds.push_back(P.Id);
            for (const auto& S : Net.Sinks) SinkIds.push_back(S.Id);
            Obj.Set("sources", MakeMap(Rates.Sources, SrcIds));
            Obj.Set("processes", MakeMap(Rates.Processes, ProcIds));
            Obj.Set("sinks", MakeMap(Rates.Sinks, SinkIds));
            Obj.Set("avail", MakeMap(Rates.Avail, Net.Materials));
            Obj.Set("consumption", MakeMap(Rates.Consumption, Net.Materials));
            Obj.Set("derivative", MakeMap(Rates.Derivative, Net.Materials));
            return Obj;
        }

        FWsJson MapToJson(const std::map<std::string, double>& Map)
        {
            FWsJson O = FWsJson::MakeObject();
            for (const auto& P : Map) O.Set(P.first, FWsJson::MakeDouble(P.second));
            return O;
        }

        FWsJson LedgerToJson(const FWsEconNetwork& Net, const std::map<std::string, FWsEconLedgerEntry>& Ledger)
        {
            FWsJson O = FWsJson::MakeObject();
            for (const auto& M : Net.Materials)
            {
                const auto& E = Ledger.at(M);
                FWsJson Eo = FWsJson::MakeObject();
                Eo.Set("initial", FWsJson::MakeDouble(E.Initial));
                Eo.Set("source_in", FWsJson::MakeDouble(E.SourceIn));
                Eo.Set("process_in", FWsJson::MakeDouble(E.ProcessIn));
                Eo.Set("process_out", FWsJson::MakeDouble(E.ProcessOut));
                Eo.Set("sink_out", FWsJson::MakeDouble(E.SinkOut));
                Eo.Set("final", FWsJson::MakeDouble(E.Final));
                O.Set(M, Eo);
            }
            return O;
        }

        FWsJson IntervalToJson(const FWsEconInterval& Iv, const FWsEconNetwork& Net)
        {
            FWsJson O = FWsJson::MakeObject();
            O.Set("t0", FWsJson::MakeDouble(Iv.T0));
            O.Set("t1", FWsJson::MakeDouble(Iv.T1));
            O.Set("rates", RatesToJson(Iv.Rates, Net));
            O.Set("stocks_start", MapToJson(Iv.StocksStart));
            O.Set("stocks_end", MapToJson(Iv.StocksEnd));
            return O;
        }
    }

    bool FWsEconNetwork::Validate(std::string& OutError)
    {
        using namespace WsEconDetail;
        auto HasMaterial = [this](const std::string& M)
        {
            return std::find(Materials.begin(), Materials.end(), M) != Materials.end();
        };
        for (auto& S : Sources)
        {
            if (!HasMaterial(S.Material)) { OutError = "unknown source material " + S.Material; return false; }
            std::sort(S.Schedule.begin(), S.Schedule.end(),
                [](const FWsSchedulePoint& A, const FWsSchedulePoint& B) { return A.T < B.T; });
        }
        for (auto& Sk : Sinks)
        {
            if (!HasMaterial(Sk.Material)) { OutError = "unknown sink material " + Sk.Material; return false; }
            std::sort(Sk.Schedule.begin(), Sk.Schedule.end(),
                [](const FWsSchedulePoint& A, const FWsSchedulePoint& B) { return A.T < B.T; });
        }
        std::vector<std::string> DoneMats;
        for (const auto& S : Sources)
            if (std::find(DoneMats.begin(), DoneMats.end(), S.Material) == DoneMats.end()) DoneMats.push_back(S.Material);
        std::vector<FWsEconProcess> Ordered;
        std::vector<FWsEconProcess> Remaining = Processes;
        int32_t Guard = 0;
        while (!Remaining.empty() && Guard < 1000)
        {
            ++Guard;
            bool bProgressed = false;
            const std::vector<FWsEconProcess> Copy = Remaining;
            for (const auto& P : Copy)
            {
                const bool bStillRemaining = std::any_of(Remaining.begin(), Remaining.end(),
                    [&P](const FWsEconProcess& R) { return R.Id == P.Id; });
                if (!bStillRemaining) continue;
                if (std::find(DoneMats.begin(), DoneMats.end(), P.Input) != DoneMats.end())
                {
                    Ordered.push_back(P);
                    for (const auto& Out : P.Outputs)
                        if (std::find(DoneMats.begin(), DoneMats.end(), Out.first) == DoneMats.end())
                            DoneMats.push_back(Out.first);
                    Remaining.erase(std::remove_if(Remaining.begin(), Remaining.end(),
                        [&P](const FWsEconProcess& R) { return R.Id == P.Id; }), Remaining.end());
                    bProgressed = true;
                }
            }
            if (!bProgressed) break;
        }
        if (!Remaining.empty())
        {
            OutError = "process cycle or missing source for inputs: " + Remaining.front().Id;
            return false;
        }
        Processes = Ordered;
        for (const auto& P : Processes)
        {
            double Total = 0.0;
            for (const auto& Out : P.Outputs) Total += Out.second;
            if (std::fabs(Total - 1.0) > 1e-12)
            {
                OutError = "process " + P.Id + " outputs do not sum to 1";
                return false;
            }
        }
        return true;
    }

    double FWsEconNetwork::SourceRate(const FWsEconSource& Src, double T) const
    {
        using namespace WsEconDetail;
        return std::min(Src.CapacityKgS, std::max(0.0, RateFromSchedule(Src.Schedule, T)));
    }

    double FWsEconNetwork::SinkDemand(const FWsEconSink& Sink, double T) const
    {
        using namespace WsEconDetail;
        return std::max(0.0, RateFromSchedule(Sink.Schedule, T));
    }

    double FWsEconNetwork::NextChange(double T, double TEnd) const
    {
        using namespace WsEconDetail;
        double Nxt = TEnd;
        for (const auto& S : Sources) Nxt = std::min(Nxt, NextScheduleChange(S.Schedule, T, TEnd));
        for (const auto& Sk : Sinks) Nxt = std::min(Nxt, NextScheduleChange(Sk.Schedule, T, TEnd));
        return Nxt;
    }

    FWsEconNetwork WsEconMakeDefaultNetwork(double HorizonS)
    {
        FWsEconNetwork Net;
        Net.Materials = {"grain", "flour", "bran", "bread"};
        Net.InitialStocks = {{"grain", 0.0}, {"flour", 0.0}, {"bran", 0.0}, {"bread", 0.0}};
        Net.HorizonS = HorizonS;
        FWsEconSource Field;
        Field.Id = "grain_field"; Field.Material = "grain"; Field.CapacityKgS = 3.0;
        Field.Schedule = {{0.0, 1.5}, {172800.0, 0.5}, {259200.0, 1.5}};
        Net.Sources.push_back(Field);
        FWsEconProcess Mill;
        Mill.Id = "mill"; Mill.Input = "grain"; Mill.CapacityInputKgS = 2.0;
        Mill.Outputs = {{"flour", 0.75}, {"bran", 0.25}};
        FWsEconProcess Bakery;
        Bakery.Id = "bakery"; Bakery.Input = "flour"; Bakery.CapacityInputKgS = 1.0;
        Bakery.Outputs = {{"bread", 1.0}};
        Net.Processes = {Mill, Bakery};
        FWsEconSink Waste;
        Waste.Id = "bran_waste"; Waste.Material = "bran"; Waste.Schedule = {{0.0, 5.0}};
        FWsEconSink Ration;
        Ration.Id = "bread_ration_sink"; Ration.Material = "bread"; Ration.Schedule = {{0.0, 1.0}};
        Net.Sinks = {Waste, Ration};
        return Net;
    }

    FWsEconRates WsEconComputeRates(const FWsEconNetwork& Net, const std::map<std::string, double>& Stocks, double T)
    {
        using namespace WsEconDetail;
        FWsEconRates R;
        for (const auto& M : Net.Materials) { R.Avail[M] = 0.0; R.Consumption[M] = 0.0; }
        for (const auto& Src : Net.Sources)
        {
            const double Q = Net.SourceRate(Src, T);
            R.Sources[Src.Id] = Q;
            R.Avail[Src.Material] += Q;
        }
        for (const auto& P : Net.Processes)
        {
            const std::string& Mat = P.Input;
            const double Cap = P.CapacityInputKgS;
            double Q;
            if (Stocks.at(Mat) > GWsEconEps) Q = Cap;
            else Q = std::min(Cap, std::max(0.0, R.Avail.at(Mat) - R.Consumption.at(Mat)));
            R.Processes[P.Id] = Q;
            R.Consumption[Mat] += Q;
            for (const auto& Out : P.Outputs) R.Avail[Out.first] += Q * Out.second;
        }
        for (const auto& Sk : Net.Sinks)
        {
            const std::string& Mat = Sk.Material;
            const double Dem = Net.SinkDemand(Sk, T);
            double Q;
            if (Stocks.at(Mat) > GWsEconEps) Q = Dem;
            else Q = std::min(Dem, std::max(0.0, R.Avail.at(Mat) - R.Consumption.at(Mat)));
            R.Sinks[Sk.Id] = Q;
            R.Consumption[Mat] += Q;
        }
        for (const auto& M : Net.Materials) R.Derivative[M] = R.Avail.at(M) - R.Consumption.at(M);
        return R;
    }

    FWsJson FWsEconResidual::ToJson() const
    {
        FWsJson O = FWsJson::MakeObject();
        O.Set("worst_rel", FWsJson::MakeDouble(WorstRel));
        O.Set("per_material", PerMaterial);
        O.Set("total_mass_residual_rel", FWsJson::MakeDouble(TotalMassResidualRel));
        O.Set("min_stock", FWsJson::MakeDouble(MinStock));
        return O;
    }

    FWsEconResidual WsEconLedgerResidual(const FWsEconNetwork& Net, const std::map<std::string, double>& Stocks,
        const std::map<std::string, FWsEconLedgerEntry>& Ledger)
    {
        FWsEconResidual Out;
        FWsJson Per = FWsJson::MakeObject();
        double Worst = 0.0;
        for (const auto& M : Net.Materials)
        {
            const FWsEconLedgerEntry& L = Ledger.at(M);
            const double Predicted = L.Initial + L.SourceIn + L.ProcessOut - L.ProcessIn - L.SinkOut;
            const double Scale = std::max(1.0, std::fabs(L.Initial) + L.SourceIn + L.ProcessOut + L.ProcessIn + L.SinkOut);
            const double Res = std::fabs(Predicted - Stocks.at(M)) / Scale;
            FWsJson P = FWsJson::MakeObject();
            P.Set("predicted", FWsJson::MakeDouble(Predicted));
            P.Set("actual", FWsJson::MakeDouble(Stocks.at(M)));
            P.Set("residual_rel", FWsJson::MakeDouble(Res));
            Per.Set(M, P);
            Worst = std::max(Worst, Res);
        }
        double TotalInitial = 0.0, TotalSource = 0.0, TotalSink = 0.0, TotalStock = 0.0;
        for (const auto& M : Net.Materials)
        {
            const FWsEconLedgerEntry& L = Ledger.at(M);
            TotalInitial += L.Initial;
            TotalSource += L.SourceIn;
            TotalSink += L.SinkOut;
            TotalStock += Stocks.at(M);
        }
        const double TotalPred = TotalInitial + TotalSource - TotalSink;
        const double TotalScale = std::max(1.0, std::fabs(TotalInitial) + TotalSource + TotalSink);
        const double TotalRes = std::fabs(TotalPred - TotalStock) / TotalScale;
        Out.WorstRel = std::max(Worst, TotalRes);
        Out.TotalMassResidualRel = TotalRes;
        Out.PerMaterial = Per;
        double MinStock = 0.0;
        if (!Net.Materials.empty())
        {
            MinStock = Stocks.at(Net.Materials.front());
            for (const auto& M : Net.Materials) MinStock = std::min(MinStock, Stocks.at(M));
        }
        Out.MinStock = MinStock;
        return Out;
    }

    void FWsEconSim::Init(const FWsEconNetwork& InNet)
    {
        Net = InNet;
        Stocks = InNet.InitialStocks;
        Ledger.clear();
        for (const auto& M : InNet.Materials)
        {
            FWsEconLedgerEntry E;
            E.Initial = InNet.InitialStocks.at(M);
            E.Final = E.Initial;
            Ledger[M] = E;
        }
        TimeS = 0.0; TotalIntegratedS = 0.0; Steps = 0;
        Intervals.clear(); LastMode.clear(); LastDt = 0.0; bHasLastMode = false;
    }

    int64_t FWsEconSim::AdvanceEvent(double TTarget, bool& bOk, std::string& OutError)
    {
        using namespace WsEconDetail;
        bOk = false;
        if (Net.Materials.empty()) { OutError = "sim not initialized"; return 0; }
        if (!std::isfinite(TTarget)) { OutError = "time must be finite"; return 0; }
        if (TTarget < TimeS - 1e-9) { OutError = "time must not go backwards"; return 0; }
        if (WsIsFault(EWsFault::TransitionDoubleTick) && bHasLastMode && LastMode != "event")
            TimeS = std::max(0.0, TimeS - LastDt);
        const double StartTime = TimeS;
        double T = TimeS;
        const int64_t StepsBefore = Steps;
        while (T < TTarget - 1e-9)
        {
            const FWsEconRates Rates = WsEconComputeRates(Net, Stocks, T);
            double TNext = std::min(TTarget, Net.NextChange(T, TTarget));
            std::vector<std::string> Exhausting;
            for (const auto& M : Net.Materials)
            {
                const double D = Rates.Derivative.at(M);
                if (D < -1e-15 && Stocks[M] > GWsEconEps)
                {
                    const double Te = T + Stocks[M] / (-D);
                    if (Te > T + 1e-15)
                    {
                        if (Te <= TNext + 1e-9) Exhausting.push_back(M);
                        TNext = std::min(TNext, Te);
                    }
                }
            }
            if (TNext <= T + 1e-13)
            {
                for (const auto& M : Net.Materials)
                    if (Rates.Derivative.at(M) < 0.0 && Stocks[M] <= GWsEconEps) Stocks[M] = 0.0;
                TNext = std::min(TTarget, T + 1e-9);
            }
            const double Dt = TNext - T;
            const std::map<std::string, double> St0 = Stocks;
            ApplyRatesDt(Net, Stocks, Ledger, Rates, Dt);
            for (const auto& M : Exhausting)
            {
                if (std::fabs(Stocks[M]) < 1e-6 * std::max(1.0, std::fabs(Rates.Derivative.at(M))))
                    Stocks[M] = 0.0;
            }
            for (const auto& M : Net.Materials)
                if (Stocks[M] < 0.0 && Stocks[M] > -1e-8) Stocks[M] = 0.0;
            ++Steps;
            FWsEconInterval Iv;
            Iv.T0 = T; Iv.T1 = TNext; Iv.Rates = Rates; Iv.StocksStart = St0; Iv.StocksEnd = Stocks;
            Intervals.push_back(std::move(Iv));
            TotalIntegratedS += Dt;
            T = TNext;
        }
        TimeS = TTarget;
        LastMode = "event";
        bHasLastMode = true;
        LastDt = TTarget - StartTime;
        bOk = true;
        OutError.clear();
        return Steps - StepsBefore;
    }

    int64_t FWsEconSim::AdvanceActive(double TTarget, double Dt, bool& bOk, std::string& OutError)
    {
        bOk = false;
        if (Net.Materials.empty()) { OutError = "sim not initialized"; return 0; }
        if (!(Dt > 0.0) || !std::isfinite(Dt)) { OutError = "dt must be positive"; return 0; }
        if (!std::isfinite(TTarget)) { OutError = "time must be finite"; return 0; }
        if (TTarget < TimeS - 1e-9) { OutError = "time must not go backwards"; return 0; }
        if (WsIsFault(EWsFault::TransitionDoubleTick) && bHasLastMode && LastMode != "active")
            TimeS = std::max(0.0, TimeS - LastDt);
        const double StartTime = TimeS;
        double T = TimeS;
        const int64_t StepsBefore = Steps;
        const double Fac = WsIsFault(EWsFault::EconomyCreateMass) ? 1.05 : 1.0;
        while (T < TTarget - 1e-12)
        {
            const double Step = std::min(Dt, TTarget - T);
            for (const auto& P : Net.Processes)
            {
                const std::string& Mat = P.Input;
                double Planned = P.CapacityInputKgS * Step;
                double Avail = Stocks[Mat];
                if (Planned > Avail) Planned = Avail > 0.0 ? Avail : 0.0;
                Stocks[Mat] = Avail - Planned;
                Ledger[Mat].ProcessIn += Planned;
                for (const auto& Out : P.Outputs)
                {
                    const double Amount = Planned * Out.second * Fac;
                    Stocks[Out.first] += Amount;
                    Ledger[Out.first].ProcessOut += Amount;
                }
            }
            for (const auto& Sk : Net.Sinks)
            {
                const std::string& Mat = Sk.Material;
                const double Demand = Net.SinkDemand(Sk, T) * Step;
                const double Avail = Stocks[Mat];
                const double Take = Demand < Avail ? Demand : (Avail > 0.0 ? Avail : 0.0);
                Stocks[Mat] = Avail - Take;
                Ledger[Mat].SinkOut += Take;
            }
            for (const auto& Src : Net.Sources)
            {
                const double Amount = Net.SourceRate(Src, T) * Step;
                Stocks[Src.Material] += Amount;
                Ledger[Src.Material].SourceIn += Amount;
            }
            ++Steps;
            TotalIntegratedS += Step;
            T += Step;
        }
        TimeS = TTarget;
        LastMode = "active";
        bHasLastMode = true;
        LastDt = TTarget - StartTime;
        bOk = true;
        OutError.clear();
        return Steps - StepsBefore;
    }

    FWsJson FWsEconSim::StateJson() const
    {
        using namespace WsEconDetail;
        FWsJson State = FWsJson::MakeObject();
        State.Set("schema_version", FWsJson::MakeInt(1));
        State.Set("kind", FWsJson::MakeString("economy"));
        State.Set("time_s", FWsJson::MakeDouble(TimeS));
        State.Set("total_integrated_s", FWsJson::MakeDouble(TotalIntegratedS));
        State.Set("steps", FWsJson::MakeInt(Steps));
        State.Set("stocks", MapToJson(Stocks));
        State.Set("ledger", LedgerToJson(Net, Ledger));
        return State;
    }

    std::string FWsEconSim::StateHash() const { return WsStateHash(StateJson()); }

    FWsJson FWsEconResult::ToJson() const
    {
        using namespace WsEconDetail;
        FWsJson O = FWsJson::MakeObject();
        O.Set("stocks", MapToJson(Sim.Stocks));
        O.Set("ledger", LedgerToJson(Sim.Net, Sim.Ledger));
        O.Set("time_s", FWsJson::MakeDouble(Sim.TimeS));
        O.Set("total_integrated_s", FWsJson::MakeDouble(Sim.TotalIntegratedS));
        O.Set("steps", FWsJson::MakeInt(Sim.Steps));
        O.Set("ledger_residual", Residual.ToJson());
        O.Set("state_hash", FWsJson::MakeString(StateHash));
        FWsJson Ivs = FWsJson::MakeArray();
        for (const auto& Iv : Sim.Intervals) Ivs.Push(IntervalToJson(Iv, Sim.Net));
        O.Set("intervals", Ivs);
        return O;
    }

    FWsEconResult WsEconSimulateFullTick(const FWsEconNetwork& Net, double Dt, double HorizonOrNegative,
        bool& bOk, std::string& OutError)
    {
        FWsEconResult R;
        FWsEconNetwork Copy = Net;
        if (!Copy.Validate(OutError)) { bOk = false; return R; }
        R.Sim.Init(Copy);
        const double Target = HorizonOrNegative < 0.0 ? Copy.HorizonS : HorizonOrNegative;
        R.Sim.AdvanceActive(Target, Dt, bOk, OutError);
        if (bOk)
        {
            R.Residual = WsEconLedgerResidual(R.Sim.Net, R.Sim.Stocks, R.Sim.Ledger);
            R.StateHash = R.Sim.StateHash();
        }
        return R;
    }

    FWsEconResult WsEconSimulateEventDriven(const FWsEconNetwork& Net, double HorizonOrNegative,
        bool& bOk, std::string& OutError)
    {
        FWsEconResult R;
        FWsEconNetwork Copy = Net;
        if (!Copy.Validate(OutError)) { bOk = false; return R; }
        R.Sim.Init(Copy);
        const double Target = HorizonOrNegative < 0.0 ? Copy.HorizonS : HorizonOrNegative;
        R.Sim.AdvanceEvent(Target, bOk, OutError);
        if (bOk)
        {
            R.Residual = WsEconLedgerResidual(R.Sim.Net, R.Sim.Stocks, R.Sim.Ledger);
            R.StateHash = R.Sim.StateHash();
        }
        return R;
    }

    FWsTankAnalytic WsEconSingleTankAnalytic(double Initial, double Inflow, double Outflow, double TEnd)
    {
        FWsTankAnalytic R;
        if (Outflow <= Inflow)
        {
            R.Stock = Initial + (Inflow - Outflow) * TEnd;
            R.CumOut = Outflow * TEnd;
        }
        else
        {
            R.bHasTEmpty = true;
            R.TEmptyS = Initial / (Outflow - Inflow);
            if (TEnd <= R.TEmptyS)
            {
                R.Stock = Initial + (Inflow - Outflow) * TEnd;
                R.CumOut = Outflow * TEnd;
            }
            else
            {
                R.Stock = 0.0;
                R.CumOut = Initial + Inflow * TEnd;
            }
        }
        R.CumIn = Inflow * TEnd;
        R.Stock = std::max(0.0, R.Stock);
        return R;
    }

    FWsEconNetwork WsEconSingleTankNetwork(double Initial, double Inflow, double Outflow, double Horizon)
    {
        FWsEconNetwork Net;
        Net.Materials = {"water"};
        Net.InitialStocks = {{"water", Initial}};
        Net.HorizonS = Horizon;
        FWsEconSource Src;
        Src.Id = "spring"; Src.Material = "water"; Src.CapacityKgS = Inflow;
        Src.Schedule = {{0.0, Inflow}};
        Net.Sources.push_back(Src);
        FWsEconSink Sk;
        Sk.Id = "drain"; Sk.Material = "water"; Sk.Schedule = {{0.0, Outflow}};
        Net.Sinks.push_back(Sk);
        return Net;
    }

    double WsEconRelErrorVsOracle(const FWsEconResult& Actual, const FWsEconResult& Oracle, double TotalSourceKg)
    {
        double Err = 0.0;
        for (const auto& M : Oracle.Sim.Net.Materials)
        {
            const auto& AS = Actual.Sim.Stocks.at(M);
            const auto& OS = Oracle.Sim.Stocks.at(M);
            Err = std::max(Err, std::fabs(AS - OS));
            const auto& AL = Actual.Sim.Ledger.at(M);
            const auto& OL = Oracle.Sim.Ledger.at(M);
            Err = std::max(Err, std::fabs(AL.SourceIn - OL.SourceIn));
            Err = std::max(Err, std::fabs(AL.SinkOut - OL.SinkOut));
            Err = std::max(Err, std::fabs(AL.ProcessIn - OL.ProcessIn));
            Err = std::max(Err, std::fabs(AL.ProcessOut - OL.ProcessOut));
        }
        return Err / std::max(1.0, TotalSourceKg);
    }
}
