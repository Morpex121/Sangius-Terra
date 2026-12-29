// Native C++17 Release in-process benchmark for SPF-EM-FINITE-ENERGY-STORAGE-1.
#include "spf/FiniteStorage.h"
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
FiniteStorageProtocol Base(EFiniteTopology T, int Steps, double Dt)
{
    FiniteStorageProtocol P;
    P.Topology = T; P.Steps = Steps; P.DtS = Dt;
    P.ECapacityJ = 1.0e7; P.EAvailableJ = 1.0e7; P.VocV = 10.0; P.RintOhm = 1.0;
    P.ImaxA = 100.0; P.PterminalMaxW = 10000.0; P.RcoilOhm = 0.0; P.RloadOhm = 9.0;
    return P;
}
double RunOne(const FiniteStorageProtocol& P, int& WorkSteps)
{
    FiniteStorageResult R; EmStatus St;
    if (!SimulateFiniteStorage(P, R, St))
    {
        WorkSteps += 1;
        return 1.0;
    }
    WorkSteps += static_cast<int>(R.StepsDetail.size());
    return R.FinalReservoirEnergyJ * 1e-6 + R.WSourceOcTotalJ * 1e3 + R.WTerminalTotalJ * 1e3 +
           R.QInternalTotalJ * 1e4 + R.QLoadTotalJ * 1e4 + R.FinalQC * 1e6 + R.FullLedgerResidualJ;
}
void PrintCase(const char* Name, const std::vector<double>& Raw, double ColdMs, double Checksum,
               int Loops, int Steps, long long WorkSteps, bool bFirst)
{
    if (!bFirst) std::cout << ",";
    std::cout << "\"" << Name << "\":{\"raw_ms\":[";
    for (std::size_t I = 0; I < Raw.size(); ++I) { if (I) std::cout << ","; std::cout << Raw[I]; }
    std::cout << "],\"cold_ms\":" << ColdMs << ",\"checksum\":" << Checksum
              << ",\"loops\":" << Loops << ",\"steps\":" << Steps
              << ",\"work_steps\":" << WorkSteps << "}";
}
}

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    const int Warmup = 5, Repeats = 30;
    std::cout << "{\"harness\":\"spf_finite_storage_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":1,\"compiler_msvc\":" << _MSC_VER
              << ",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"cases\":{";
    bool First = true;
    auto RunCase = [&](const char* Name, const std::vector<FiniteStorageProtocol>& Ps, int StepsLabel)
    {
        double Checksum = 0.0; long long Ws = 0;
        int ColdA = 0;
        auto T0 = Clock::now();
        for (const auto& P : Ps) Checksum += RunOne(P, ColdA);
        const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
        for (int I = 0; I < Warmup; ++I)
            for (const auto& P : Ps) { int a = 0; Checksum += RunOne(P, a); }
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now();
            double V = 0.0; int ra = 0;
            for (const auto& P : Ps) V += RunOne(P, ra);
            Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
            Checksum += V;
            if (R == 0) Ws = ra;
        }
        PrintCase(Name, Raw, ColdMs, Checksum, static_cast<int>(Ps.size()), StepsLabel, Ws, First);
        First = false;
    };
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P = Base(EFiniteTopology::Resistor, 5, 0.01);
            P.RloadOhm = 9.0 + 0.001 * (I % 17); Ps.push_back(P);
        }
        RunCase(("fs_resistor_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P = Base(EFiniteTopology::RC, 2, 0.25);
            P.RintOhm = 0.5; P.RloadOhm = 0.5; P.CF = 1.0; Ps.push_back(P);
        }
        RunCase(("fs_rc_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 2);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P = Base(EFiniteTopology::RL, 2, 0.1);
            P.LH = 1.0; Ps.push_back(P);
        }
        RunCase(("fs_rl_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 2);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P = Base(EFiniteTopology::RLC, 2, 0.2);
            P.VocV = 1.0; P.RintOhm = 2.0; P.RloadOhm = 2.0; P.LH = 1.0; P.CF = 0.25; Ps.push_back(P);
        }
        RunCase(("fs_rlc_critical_active_" + std::to_string(N) + "_circuits").c_str(), Ps, 2);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P;
            P.Topology = EFiniteTopology::Resistor; P.Steps = 1; P.DtS = 0.2;
            P.ECapacityJ = 2.0; P.EAvailableJ = 1.0; P.VocV = 10.0; P.RintOhm = 1.0;
            P.ImaxA = 2.0; P.PterminalMaxW = 20.0; P.RloadOhm = 9.0;
            Ps.push_back(P);
        }
        RunCase(("fs_resistor_depletion_event_split_" + std::to_string(N) + "_circuits").c_str(), Ps, 1);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P;
            P.Topology = EFiniteTopology::Resistor; P.Steps = 1; P.DtS = 0.2;
            P.ECapacityJ = 2.0; P.EAvailableJ = 1.0; P.VocV = 10.0; P.RintOhm = 1.0;
            P.ImaxA = 2.0; P.PterminalMaxW = 20.0; P.RloadOhm = 9.0;
            P.DepletionPolicy = EFiniteDepletionPolicy::Rollback;
            Ps.push_back(P);
        }
        RunCase(("fs_resistor_rollback_refusal_" + std::to_string(N) + "_circuits").c_str(), Ps, 1);
    }
    for (int N : {1, 10, 100, 1000})
    {
        std::vector<FiniteStorageProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            FiniteStorageProtocol P = Base(EFiniteTopology::RC, 5, 0.1);
            P.RintOhm = 0.5; P.RloadOhm = 0.5; P.CF = 1.0; P.Q0C = P.CF * P.VocV;
            Ps.push_back(P);
        }
        RunCase(("fs_rc_zero_draw_steady_noop_" + std::to_string(N) + "_circuits").c_str(), Ps, 5);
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
            PrintCase(Label.c_str(), Raw, ColdMs, Checksum, N, 1, N, First);
            First = false;
        }
    }
    std::cout << "},\"thermal_init_ok\":" << (bThermalInit ? "true" : "false")
              << ",\"process_peak_working_set_bytes_after\":" << MemBytes(true) << "}\n";
    return 0;
}
