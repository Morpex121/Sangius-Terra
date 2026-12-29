// Native C++17 Release in-process benchmark for SPF-EM-RLC-DYNAMICS-REFERENCE-1.
#include "spf/RLC.h"
#include "spf/ThermalSnapshot.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
using namespace spf::em;
using Clock = std::chrono::high_resolution_clock;

long long MemBytes(bool bPeak)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX C{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&C), sizeof(C)))
        return static_cast<long long>(bPeak ? C.PeakWorkingSetSize : C.WorkingSetSize);
#endif
    return -1;
}
RlcProtocol Base(ERlcTopology T, int Steps, double Dt)
{
    RlcProtocol P; P.Topology = T; P.Steps = Steps; P.DtS = Dt;
    return P;
}
double RunOne(const RlcProtocol& P, int& WorkSteps, int& WorkTrans)
{
    RlcResult R; EmStatus St;
    if (!SimulateRlc(P, R, St)) return -1.0e300;
    WorkSteps += R.Substeps;
    WorkTrans += R.StateTransitionCalls;
    return R.FinalQC * 1e6 + R.FinalIA * 1e3 + R.WSourceTotalJ * 1e3 +
           R.QCoilTotalJ * 1e4 + R.QTotalJ * 1e4 + R.EnergyResidualJ;
}
void PrintCase(const char* Name, const std::vector<double>& Raw, double ColdMs, double Checksum,
               int Loops, int Steps, long long WorkSteps, long long WorkTrans, bool bFirst)
{
    if (!bFirst) std::cout << ",";
    std::cout << "\"" << Name << "\":{\"raw_ms\":[";
    for (std::size_t I = 0; I < Raw.size(); ++I) { if (I) std::cout << ","; std::cout << Raw[I]; }
    std::cout << "],\"cold_ms\":" << ColdMs << ",\"checksum\":" << Checksum
              << ",\"loops\":" << Loops << ",\"steps\":" << Steps
              << ",\"work_substeps\":" << WorkSteps << ",\"work_transition_calls\":" << WorkTrans << "}";
}
}

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    const int Warmup = 5, Repeats = 30;
    std::cout << "{\"harness\":\"spf_rlc_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":1,\"compiler_msvc\":" << _MSC_VER
              << ",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"cases\":{";
    bool First = true;
    auto RunCase = [&](const char* Name, const std::vector<RlcProtocol>& Ps, int StepsLabel)
    {
        double Checksum = 0.0; long long Ws = 0, Wt = 0;
        int ColdA = 0, ColdB = 0;
        auto T0 = Clock::now();
        for (const auto& P : Ps) Checksum += RunOne(P, ColdA, ColdB);
        const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
        for (int I = 0; I < Warmup; ++I)
            for (const auto& P : Ps) { int a = 0, b = 0; Checksum += RunOne(P, a, b); }
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now();
            double V = 0.0; int ra = 0, rb = 0;
            for (const auto& P : Ps) V += RunOne(P, ra, rb);
            Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
            Checksum += V;
            if (R == 0) { Ws = ra; Wt = rb; }
        }
        PrintCase(Name, Raw, ColdMs, Checksum, static_cast<int>(Ps.size()), StepsLabel, Ws, Wt, First);
        First = false;
    };
    auto RunSingle = [&](const char* Name, const RlcProtocol& P)
    {
        double Checksum = 0.0;
        int WorkSteps = 0, WorkTrans = 0;
        auto T0 = Clock::now();
        Checksum += RunOne(P, WorkSteps, WorkTrans);
        const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
        const int ColdWorkSteps = WorkSteps, ColdWorkTrans = WorkTrans;
        for (int I = 0; I < Warmup; ++I) { int a = 0, b = 0; Checksum += RunOne(P, a, b); }
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now();
            int a = 0, b = 0;
            Checksum += RunOne(P, a, b);
            Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
        }
        PrintCase(Name, Raw, ColdMs, Checksum, 1, P.Steps, ColdWorkSteps, ColdWorkTrans, First);
        First = false;
    };
    // RC active/idle/decay 1/10/100/1000 independent circuits (1000 selected for safe bounded step count 5).
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<RlcProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            RlcProtocol P = Base(ERlcTopology::RC, 5, 0.05);
            P.RCoilOhm = 2.0 + 0.001 * (I % 17); P.CF = 0.5; P.Q0C = 0.0; P.VoltageInitialV = 10.0;
            Ps.push_back(P);
        }
        RunCase(("rlc_rc_charge_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<RlcProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            RlcProtocol P = Base(ERlcTopology::RL, 5, 0.05);
            P.RCoilOhm = 2.0; P.RLoadOhm = 0.5 + 0.001 * (I % 17); P.LH = 1.5;
            P.I0A = 2.0; P.VoltageInitialV = 0.0;
            Ps.push_back(P);
        }
        RunCase(("rlc_rl_decay_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<RlcProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            RlcProtocol P = Base(ERlcTopology::RLC, 5, 0.01);
            P.RCoilOhm = 0.4; P.RLoadOhm = 0.2; P.LH = 0.1; P.CF = 1e-4;
            P.VoltageInitialV = 10.0;
            Ps.push_back(P);
        }
        RunCase(("rlc_rlc_underdamped_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<RlcProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            RlcProtocol P = Base(ERlcTopology::RLC, 4, 1.0);
            P.RCoilOhm = 0.0; P.RLoadOhm = 0.0; P.LH = 1.0; P.CF = 1.0;
            P.Q0C = 1.0; P.I0A = 0.0; P.VoltageInitialV = 0.0;
            Ps.push_back(P);
        }
        RunCase(("rlc_rlc_lossless_oscillation_" + std::to_string(N) + "_circuits").c_str(), Ps, 4);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<RlcProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            RlcProtocol P = Base(ERlcTopology::RLC, 5, 0.1);
            P.RCoilOhm = 0.5; P.LH = 1.0; P.CF = 1.0; P.Q0C = 0.0; P.I0A = 0.0; P.VoltageInitialV = 0.0;
            Ps.push_back(P);
        }
        RunCase(("rlc_idle_zero_residual_noop_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
    }
    {
        RlcProtocol P = Base(ERlcTopology::RL, 1, 1000.0);
        P.RCoilOhm = 0.6; P.RLoadOhm = 0.0; P.LH = 1.5; P.I0A = 2.0; P.VoltageInitialV = 0.0;
        RunSingle("rlc_long_decay_single_step", P);
        RlcProtocol Q = Base(ERlcTopology::RLC, 1, 1000.0);
        Q.RCoilOhm = 0.0; Q.RLoadOhm = 0.0; Q.LH = 1.0; Q.CF = 1.0;
        Q.Q0C = 1.0; Q.I0A = 0.0; Q.VoltageInitialV = 0.0;
        RunSingle("rlc_lossless_long_step_single", Q);
    }
    spf::FThermalSession Session; spf::FThermalOpStatus TSt;
    const bool bThermalInit = spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk;
    if (bThermalInit)
    {
        for (int N : {1, 10, 100, 1000})
        {
            spf::FThermalStateView Before{}, After{}; spf::FThermalLedgerView Ledger{};
            auto T0 = Clock::now();
            for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
            const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
            for (int I = 0; I < Warmup; ++I)
                for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
            std::vector<double> Raw; double Checksum = 0.0;
            for (int R = 0; R < Repeats; ++R)
            {
                T0 = Clock::now();
                for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
                Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
                Checksum += After.TemperatureK + Ledger.AppliedHeatJ;
            }
            std::string Label = "thermal_apply_only_" + std::to_string(N) + "_loops";
            PrintCase(Label.c_str(), Raw, ColdMs, Checksum, N, 1, N, 0, First);
            First = false;
        }
    }
    std::cout << "},\"thermal_init_ok\":" << (bThermalInit ? "true" : "false")
              << ",\"process_peak_working_set_bytes_after\":" << MemBytes(true) << "}\n";
    return 0;
}
