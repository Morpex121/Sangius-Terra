// Native C++17 Release in-process benchmark for SPF-SPATIAL-THERMAL-CONDUCTION-1.
#include "spf/SpatialThermal.h"

#include <algorithm>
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
ThermalGraphProtocol Slab(int N, bool bActive, int Steps = 1, double Dt = 1.0)
{
    ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = Steps; P.DtS = Dt;
    P.Cells.reserve(static_cast<std::size_t>(N));
    P.Edges.reserve(static_cast<std::size_t>((std::max)(0, N - 1)));
    for (int I = 0; I < N; ++I)
    {
        ThermalCellSpec C; C.bConstantCapacity = true; C.MassKg = 1.0; C.VolumeM3 = 1e-3;
        C.CFixtureJPerK = 1000.0; C.T0K = bActive ? (300.0 + 0.01 * (I % 1000)) : 300.0;
        C.TminK = 1.0; C.TmaxK = 2000.0; C.bHasK = false; P.Cells.push_back(C);
    }
    for (int I = 0; I + 1 < N; ++I)
    {
        ThermalEdgeSpec E; E.I = I; E.J = I + 1; E.bExplicitG = true; E.G_WPerK = 1.0; P.Edges.push_back(E);
    }
    return P;
}
double RunOne(const ThermalGraphProtocol& P, int& OutEdges, int& OutCells)
{
    ThermalGraphResult R; EmStatus St;
    if (!SimulateThermalGraph(P, R, St)) return -1.0e300;
    OutEdges += static_cast<int>(R.EdgeCountEvaluated);
    OutCells += static_cast<int>(R.CellUpdateCount);
    double V = R.TotalInternalEnergyJ * 1e-6 + R.EnergyResidualJ;
    for (double T : R.FinalTemperatureK) V += T * 1e-6;
    return V;
}
void PrintVec(const std::vector<double>& V)
{
    for (std::size_t I = 0; I < V.size(); ++I) { if (I) std::cout << ","; std::cout << V[I]; }
}
}

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    const int Warmup = 5, Repeats = 30;
    std::cout << "{\"harness\":\"spf_spatial_thermal_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":1,\"compiler_msvc\":" << _MSC_VER
              << ",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"cases\":{";
    bool First = true;
    auto RunCase = [&](const char* Name, const ThermalGraphProtocol& P, const char* Stage)
    {
        int ColdEdges = 0, ColdCells = 0;
        double Checksum = 0.0;
        auto T0 = Clock::now();
        Checksum += RunOne(P, ColdEdges, ColdCells);
        const double ColdMs = std::chrono::duration<double, std::milli>(Clock::now() - T0).count();
        for (int I = 0; I < Warmup; ++I) { int a = 0, b = 0; Checksum += RunOne(P, a, b); }
        std::vector<double> Raw; int WorkE = 0, WorkC = 0;
        for (int R = 0; R < Repeats; ++R)
        {
            T0 = Clock::now(); int a = 0, b = 0;
            Checksum += RunOne(P, a, b);
            Raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - T0).count());
            if (R == 0) { WorkE = a; WorkC = b; }
        }
        if (!First) std::cout << ",";
        First = false;
        std::cout << "\"" << Name << "\":{\"raw_ms\":[";
        PrintVec(Raw);
        std::cout << "],\"cold_ms\":" << ColdMs << ",\"checksum\":" << Checksum
                  << ",\"stage\":\"" << Stage << "\",\"cells\":" << P.Cells.size()
                  << ",\"edges\":" << P.Edges.size() << ",\"steps\":" << P.Steps
                  << ",\"work_edge_evaluations\":" << WorkE << ",\"work_cell_updates\":" << WorkC << "}";
    };
    for (int N : {1, 10, 100, 1000, 10000})
    {
        std::string L = "thermal_assembly_validation_" + std::to_string(N) + "_cells";
        RunCase(L.c_str(), Slab(N, false, 1, 0.01), "assembly_validation");
    }
    for (int N : {1, 10, 100, 1000, 10000})
    {
        std::string L = "thermal_step_active_" + std::to_string(N) + "_cells";
        RunCase(L.c_str(), Slab(N, true, 1, 1.0), "step_active");
    }
    for (int N : {1, 10, 100, 1000, 10000})
    {
        std::string L = "thermal_step_idle_equilibrium_" + std::to_string(N) + "_cells";
        RunCase(L.c_str(), Slab(N, false, 1, 1.0), "step_idle_equilibrium");
    }
    // thermal mapping stage: verified Copper material cells 1/10/100 with explicit G geometry
    for (int N : {1, 10, 100})
    {
        ThermalGraphProtocol P; P.GraphType = EThermalGraphType::Slab1D; P.Steps = 1; P.DtS = 1.0;
        for (int I = 0; I < N; ++I)
        {
            ThermalCellSpec C; C.bConstantCapacity = false; C.MaterialId = "Copper"; C.MassKg = 1.0;
            C.VolumeM3 = 1e-4; C.T0K = 300.0 + 0.01 * (I % 10); C.TminK = 280.0; C.TmaxK = 400.0;
            C.bHasK = true; C.K_WPerMK = 400.0; P.Cells.push_back(C);
        }
        for (int I = 0; I + 1 < N; ++I)
        {
            ThermalEdgeSpec E; E.I = I; E.J = I + 1; E.AreaM2 = 0.01; E.LengthIM = 0.01; E.LengthJM = 0.01;
            P.Edges.push_back(E);
        }
        std::string L = "thermal_mapping_verified_copper_" + std::to_string(N) + "_cells";
        RunCase(L.c_str(), P, "thermal_mapping");
    }
    std::cout << "},\"process_peak_working_set_bytes_after\":" << MemBytes(true) << "}\n";
    return 0;
}
