// Native C++17 Release in-process benchmark for SPF-EM-MAGNETIC-MATERIAL-RESPONSE-1.
#include "spf/MagneticMaterials.h"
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

MagMaterialProtocol Base(EMagMaterialOp Op, EMagMaterialModel M)
{
    MagMaterialProtocol P;
    P.Operation = Op; P.Model = M;
    P.NDemag = 1.0 / 3.0; P.VolumeM3 = 2e-4; P.TemperatureK = 300.0; P.TempMinK = 280.0; P.TempMaxK = 400.0;
    return P;
}
double RunOnce(const MagMaterialProtocol& P)
{
    MagMaterialResult R; EmStatus St;
    if (!SimulateMagneticMaterial(P, R, St)) return -1.0e300;
    return R.FinalM * 1e-3 + R.FinalB * 1e3 + R.WSourceTotalJ * 1e3 + R.QDissTotalJ * 1e2;
}
void PrintCase(const char* Name, const std::vector<double>& Raw, double ColdMs, double Checksum, int Count, bool bFirst)
{
    if (!bFirst) std::cout << ",";
    std::cout << "\"" << Name << "\":{\"raw_ms\":[";
    for (std::size_t I = 0; I < Raw.size(); ++I) { if (I) std::cout << ","; std::cout << Raw[I]; }
    std::cout << "],\"cold_ms\":" << ColdMs << ",\"checksum\":" << Checksum << ",\"loops\":" << Count << "}";
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    const int Warmup = 5, Repeats = 30;
    std::cout << "{\"harness\":\"spf_magnetic_materials_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":1,\"compiler_msvc\":" << _MSC_VER
              << ",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"cases\":{";
    bool First = true;
    auto RunCases = [&](const char* Name, const std::vector<MagMaterialProtocol>& Protos)
    {
        double Checksum = 0.0;
        auto T0 = Clock::now();
        for (const auto& P : Protos) Checksum += RunOnce(P);
        const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
        for (int I = 0; I < Warmup; ++I)
            for (const auto& P : Protos) Checksum += RunOnce(P);
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now();
            double V = 0.0;
            for (const auto& P : Protos) V += RunOnce(P);
            Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
            Checksum += V;
        }
        PrintCase(Name, Raw, ColdMs, Checksum, static_cast<int>(Protos.size()), First);
        First = false;
    };
    // Reversible point linear/tanh 1/10/100 independent points.
    for (int N : {1, 10, 100})
    {
        std::vector<MagMaterialProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            MagMaterialProtocol P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Linear);
            P.Chi = 20.0 + I; P.History = {1e4 * (I % 2 ? -1.0 : 1.0) + 100.0 * I};
            Ps.push_back(P);
        }
        RunCases(("rev_linear_point_" + std::to_string(N)).c_str(), Ps);
    }
    for (int N : {1, 10, 100})
    {
        std::vector<MagMaterialProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            MagMaterialProtocol P = Base(EMagMaterialOp::RevPoint, EMagMaterialModel::Tanh);
            P.Ms = 1.2e6; P.Hs = 5e4; P.History = {1e4 * (I % 2 ? -1.0 : 1.0) + 100.0 * I};
            Ps.push_back(P);
        }
        RunCases(("rev_tanh_point_" + std::to_string(N)).c_str(), Ps);
    }
    // Reversible history 1/10/100 states.
    for (int N : {1, 10, 100})
    {
        std::vector<MagMaterialProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            MagMaterialProtocol P = Base(EMagMaterialOp::RevHistory, EMagMaterialModel::Tanh);
            P.Ms = 1.2e6; P.Hs = 5e4; P.History = {0.0, 1e4, -1e4, 1e4, 0.0};
            P.NDemag = 0.1 + 0.002 * I;
            Ps.push_back(P);
        }
        RunCases(("rev_tanh_history_" + std::to_string(N)).c_str(), Ps);
    }
    // Hysteresis history 1/10/100 states with 8 play elements and reversal cycle.
    for (int N : {1, 10, 100})
    {
        std::vector<MagMaterialProtocol> Ps;
        for (int I = 0; I < N; ++I)
        {
            MagMaterialProtocol P = Base(EMagMaterialOp::HystHistory, EMagMaterialModel::Play);
            P.Weights = {0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8};
            P.Thresholds = {500.0, 1000.0, 2000.0, 3500.0, 5000.0, 7500.0, 1e4, 1.5e4};
            P.History = {0.0, 2e4, -2e4, 2e4};
            P.NDemag = 0.05 + 0.001 * I;
            Ps.push_back(P);
        }
        RunCases(("hysteresis_play_history_" + std::to_string(N)).c_str(), Ps);
    }
    spf::FThermalSession Session; spf::FThermalOpStatus TSt;
    const bool bThermalInit = spf::InitializeThermalSession("Data/Materials/materials.csv", "Copper", 0.2, 300.0, Session, TSt) && TSt.bOk;
    if (bThermalInit)
    {
        for (int N : {1, 10, 100})
        {
            spf::FThermalStateView Before{}, After{}; spf::FThermalLedgerView Ledger{};
            auto T0 = Clock::now();
            for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1e-5, Before, After, Ledger, TSt);
            const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
            for (int I = 0; I < Warmup; ++I)
                for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1e-5, Before, After, Ledger, TSt);
            std::vector<double> Raw; double Checksum = 0.0;
            for (int R = 0; R < Repeats; ++R)
            {
                T0 = Clock::now();
                for (int K = 0; K < N; ++K) spf::ApplyThermalEnergy(Session, 1e-5, Before, After, Ledger, TSt);
                Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
                Checksum += After.TemperatureK + Ledger.AppliedHeatJ;
            }
            std::string Label = "thermal_apply_only_" + std::to_string(N) + "_loops";
            PrintCase(Label.c_str(), Raw, ColdMs, Checksum, N, First);
            First = false;
        }
    }
    std::cout << "},\"thermal_init_ok\":" << (bThermalInit ? "true" : "false")
              << ",\"process_peak_working_set_bytes_after\":" << MemBytes(true) << "}\n";
    return 0;
}
