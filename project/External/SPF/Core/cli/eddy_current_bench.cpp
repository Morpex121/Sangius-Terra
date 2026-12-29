// Native in-process Release benchmark harness for SPF-EM-EDDY-CURRENT-1 diagnostics (Pack 3 P1/P2).
#include "spf/EddyCurrent.h"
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

EddyProtocol ActiveProto()
{
    EddyProtocol P;
    P.Steps = 20; P.DtS = 0.002; P.Mode = EEddyMode::TimeFlux; P.FluxMode = EEddyFluxMode::Ramp;
    P.LH = 0.7; P.RCoilOhm = 0.2; P.RLoadOhm = 0.1; P.I0 = 0.8;
    P.LambdaRateWbPerS = -1.5;
    return P;
}
EddyProtocol IdleProto()
{
    EddyProtocol P;
    P.Steps = 20; P.DtS = 0.002; P.Mode = EEddyMode::TimeFlux; P.FluxMode = EEddyFluxMode::Constant;
    P.LH = 0.7; P.RCoilOhm = 0.2; P.RLoadOhm = 0.1; P.I0 = 0.0; P.Lambda0Wb = 2.0;
    return P;
}
EddyProtocol StaticCurrentProto()
{
    EddyProtocol P = IdleProto();
    P.I0 = 0.8;
    return P;
}
double RunOne(const EddyProtocol& P)
{
    EddyResult R; EmStatus St;
    if (!SimulateEddyCurrent(P, R, St)) return -1.0e300;
    return R.FinalCurrentA * 1.0e2 + R.QCoilTotalJ * 1.0e6 + R.EnergyResidualJ;
}
void PrintCase(const char* Name, const std::vector<double>& Raw, double ColdMs, double Checksum, int Loops, int Steps, bool bFirst)
{
    if (!bFirst) std::cout << ",";
    std::cout << "\"" << Name << "\":{\"raw_ms\":[";
    for (std::size_t I = 0; I < Raw.size(); ++I) { if (I) std::cout << ","; std::cout << Raw[I]; }
    std::cout << "],\"cold_ms\":" << ColdMs << ",\"checksum\":" << Checksum
              << ",\"loops\":" << Loops << ",\"steps\":" << Steps << "}";
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    const int Warmup = 5, Repeats = 30;
    std::cout << "{\"harness\":\"spf_eddy_current_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":1,\"compiler_msvc\":" << _MSC_VER
              << ",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"cases\":{";
    bool First = true;
    auto RunCase = [&](const char* Name, const EddyProtocol& P, int Loops)
    {
        double Checksum = 0.0;
        auto T0 = Clock::now();
        for (int K = 0; K < Loops; ++K) Checksum += RunOne(P);
        const auto TCold = Clock::now();
        const double ColdMs = std::chrono::duration<double, std::milli>(TCold - T0).count();
        for (int I = 0; I < Warmup; ++I)
            for (int K = 0; K < Loops; ++K) Checksum += RunOne(P);
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now();
            double V = 0.0;
            for (int K = 0; K < Loops; ++K) V += RunOne(P);
            const auto T1 = Clock::now();
            Raw.push_back(std::chrono::duration<double, std::milli>(T1 - T0).count());
            Checksum += V;
        }
        PrintCase(Name, Raw, ColdMs, Checksum, Loops, P.Steps, First);
        First = false;
    };
    for (int N : {1, 10, 100})
    {
        std::string Label = "eddy_active_" + std::to_string(N) + "_loops";
        RunCase(Label.c_str(), ActiveProto(), N);
    }
    for (int N : {1, 10, 100})
    {
        std::string Label = "eddy_idle_static_zero_current_" + std::to_string(N) + "_loops";
        RunCase(Label.c_str(), IdleProto(), N);
    }
    for (int N : {1, 10, 100})
    {
        std::string Label = "eddy_static_flux_nonzero_current_" + std::to_string(N) + "_loops";
        RunCase(Label.c_str(), StaticCurrentProto(), N);
    }
    // Full thermal path: initialize once outside timed region, apply staged Q_coil heat per loop.
    spf::FThermalSession Session;
    spf::FThermalOpStatus TSt;
    const bool bThermalInit = spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk;
    if (bThermalInit)
    {
        for (int N : {1, 10, 100})
        {
            spf::FThermalStateView Before{}, After{};
            spf::FThermalLedgerView Ledger{};
            auto T0 = Clock::now();
            for (int K = 0; K < N; ++K)
                spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
            const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
            for (int I = 0; I < Warmup; ++I)
                for (int K = 0; K < N; ++K)
                    spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
            std::vector<double> Raw;
            double Checksum = 0.0;
            for (int R = 0; R < Repeats; ++R)
            {
                T0 = Clock::now();
                for (int K = 0; K < N; ++K)
                    spf::ApplyThermalEnergy(Session, 1.0e-5, Before, After, Ledger, TSt);
                Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
                Checksum += After.TemperatureK + Ledger.AppliedHeatJ;
            }
            std::string Label = "thermal_apply_only_" + std::to_string(N) + "_loops";
            PrintCase(Label.c_str(), Raw, ColdMs, Checksum, N, 1, First);
            First = false;
        }
    }
    std::cout << "},\"thermal_init_ok\":" << (bThermalInit ? "true" : "false")
              << ",\"process_peak_working_set_bytes_after\":" << MemBytes(true) << "}\n";
    return 0;
}
