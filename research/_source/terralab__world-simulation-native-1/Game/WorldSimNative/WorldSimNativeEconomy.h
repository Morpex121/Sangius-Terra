// WORLD-SIMULATION-NATIVE-1: production network with explicit sources/sinks,
// per-material ledger, event-driven/active/aggregated clocks and causal trace.
// Port of prototype/worldsim/economy.py. Units: kg, s, kg/s, J not used here.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WorldSimNative
{
    struct FWsSchedulePoint { double T = 0.0; double Rate = 0.0; };
    struct FWsEconSource { std::string Id; std::string Material; double CapacityKgS = 0.0; std::vector<FWsSchedulePoint> Schedule; };
    struct FWsEconProcess
    {
        std::string Id;
        std::string Input;
        double CapacityInputKgS = 0.0;
        std::vector<std::pair<std::string, double>> Outputs;
    };
    struct FWsEconSink { std::string Id; std::string Material; std::vector<FWsSchedulePoint> Schedule; };

    struct FWsEconNetwork
    {
        std::vector<std::string> Materials;
        std::map<std::string, double> InitialStocks;
        std::vector<FWsEconSource> Sources;
        std::vector<FWsEconProcess> Processes;
        std::vector<FWsEconSink> Sinks;
        double HorizonS = 604800.0;

        bool Validate(std::string& OutError);
        double SourceRate(const FWsEconSource& Src, double T) const;
        double SinkDemand(const FWsEconSink& Sink, double T) const;
        double NextChange(double T, double TEnd) const;
    };

    FWsEconNetwork WsEconMakeDefaultNetwork(double HorizonS = 604800.0);

    struct FWsEconLedgerEntry
    {
        double Initial = 0.0, SourceIn = 0.0, ProcessIn = 0.0, ProcessOut = 0.0, SinkOut = 0.0, Final = 0.0;
    };

    struct FWsEconRates
    {
        std::map<std::string, double> Sources;
        std::map<std::string, double> Processes;
        std::map<std::string, double> Sinks;
        std::map<std::string, double> Avail;
        std::map<std::string, double> Consumption;
        std::map<std::string, double> Derivative;
    };

    FWsEconRates WsEconComputeRates(const FWsEconNetwork& Net, const std::map<std::string, double>& Stocks, double T);

    struct FWsEconResidual
    {
        double WorstRel = 0.0;
        double TotalMassResidualRel = 0.0;
        double MinStock = 0.0;
        FWsJson PerMaterial;
        FWsJson ToJson() const;
    };

    FWsEconResidual WsEconLedgerResidual(const FWsEconNetwork& Net, const std::map<std::string, double>& Stocks,
        const std::map<std::string, FWsEconLedgerEntry>& Ledger);

    struct FWsEconInterval
    {
        double T0 = 0.0, T1 = 0.0;
        FWsEconRates Rates;
        std::map<std::string, double> StocksStart;
        std::map<std::string, double> StocksEnd;
    };

    struct FWsEconSim
    {
        FWsEconNetwork Net;
        std::map<std::string, double> Stocks;
        std::map<std::string, FWsEconLedgerEntry> Ledger;
        double TimeS = 0.0;
        double TotalIntegratedS = 0.0;
        int64_t Steps = 0;
        std::vector<FWsEconInterval> Intervals;
        std::string LastMode;
        double LastDt = 0.0;
        bool bHasLastMode = false;

        void Init(const FWsEconNetwork& InNet);
        int64_t AdvanceEvent(double TTarget, bool& bOk, std::string& OutError);
        int64_t AdvanceActive(double TTarget, double Dt, bool& bOk, std::string& OutError);
        FWsJson StateJson() const;
        std::string StateHash() const;
    };

    // Result of a simulation: JSON-friendly snapshot plus typed fields for tests.
    struct FWsEconResult
    {
        FWsEconSim Sim;
        FWsEconResidual Residual;
        std::string StateHash;
        FWsJson ToJson() const;
    };

    FWsEconResult WsEconSimulateFullTick(const FWsEconNetwork& Net, double Dt, double HorizonOrNegative = -1.0,
        bool& bOk, std::string& OutError);
    FWsEconResult WsEconSimulateEventDriven(const FWsEconNetwork& Net, double HorizonOrNegative = -1.0,
        bool& bOk, std::string& OutError);

    struct FWsTankAnalytic
    {
        double Stock = 0.0, CumIn = 0.0, CumOut = 0.0, TEmptyS = 0.0;
        bool bHasTEmpty = false;
    };
    FWsTankAnalytic WsEconSingleTankAnalytic(double Initial, double Inflow, double Outflow, double TEnd);
    FWsEconNetwork WsEconSingleTankNetwork(double Initial, double Inflow, double Outflow, double Horizon);

    struct FWsCausalTrace
    {
        std::string RootCause;
        std::vector<std::string> Path;
        double SinkDeficitKg = 0.0;
        double ConvertedGrainKg = 0.0;
        double ObservedSourceShortfallKg = 0.0;
        double DeficitStartS = 0.0;
        bool bHasDeficitStart = false;
        double NominalSourceRateKgS = 0.0;
        bool bAttributionComplete = false;
        FWsJson IntervalsJson;
        FWsJson ToJson() const;
    };

    FWsCausalTrace WsEconCausalTrace(const FWsEconNetwork& Net, const FWsEconSim& Sim,
        const std::string& SinkId = "bread_ration_sink", const std::string& SourceId = "grain_field");

    double WsEconRelErrorVsOracle(const FWsEconResult& Actual, const FWsEconResult& Oracle, double TotalSourceKg);
}
