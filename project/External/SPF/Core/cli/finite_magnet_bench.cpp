// In-process C++17 Release benchmark harness for SPF-EM-FINITE-MAGNET-REFERENCE-1.
// Measures field query and pair interaction kernel separately from driver startup/JSON.
#include "spf/FiniteMagnet.h"

#include <chrono>
#include <cstdlib>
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

FiniteMagnetBodyIn Cuboid(double lx, double ly, double lz, double M, double cx, double cy, double cz)
{
    FiniteMagnetBodyIn B;
    B.Shape = EFiniteMagnetShape::Cuboid;
    B.D1 = lx; B.D2 = ly; B.D3 = lz; B.M_A_per_m = M;
    B.Center = {cx, cy, cz};
    B.bHasRotation = true;
    B.Rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    return B;
}

FiniteMagnetBodyIn Cylinder(double R, double L, double M, double cx, double cy, double cz)
{
    FiniteMagnetBodyIn B;
    B.Shape = EFiniteMagnetShape::Cylinder;
    B.D1 = R; B.D2 = L; B.D3 = 0.0; B.M_A_per_m = M;
    B.Center = {cx, cy, cz};
    B.bHasRotation = true;
    B.Rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    return B;
}

double FieldOnce(const FiniteMagnetProtocol& P)
{
    FiniteMagnetFieldResult R;
    EmStatus St;
    if (!EvaluateFiniteMagnetField(P, R, St)) return -1.0e300;
    return R.H_A_per_m[0] * 1.0e-5 + R.B_T[2] * 1.0e3 + R.H_A_per_m[2] * 1.0e-7;
}

double PairOnce(const FiniteMagnetProtocol& P)
{
    FiniteMagnetPairResult R;
    EmStatus St;
    if (!EvaluateFiniteMagnetPair(P, R, St)) return -1.0e300;
    return R.InteractionEnergyJ * 1.0e-3 + R.ForceOnA_N[0] * 1.0e-4 + R.TorqueOnA_Nm[1] * 1.0e-3;
}

void PrintRaw(const char* Name, const std::vector<double>& V, double Checksum, bool bFirst)
{
    if (!bFirst) std::cout << ",";
    std::cout << "\"" << Name << "\":{\"raw_ms\":[";
    for (std::size_t I = 0; I < V.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << V[I];
    }
    std::cout << "],\"checksum\":" << std::setprecision(17) << Checksum << "}";
}

long long MemBytes(bool bPeak)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX C{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&C), sizeof(C)))
        return static_cast<long long>(bPeak ? C.PeakWorkingSetSize : C.WorkingSetSize);
#endif
    return -1;
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    const int Warmup = 5, Repeats = 30;
    std::cout << std::setprecision(17);
    std::cout << "{\"harness\":\"spf_finite_magnet_bench\",\"warmup\":" << Warmup << ",\"repeats\":" << Repeats
              << ",\"threads\":" << 1 << ",\"compiler_msvc\":" << _MSC_VER
              << ",\"process_peak_working_set_bytes_before\":" << MemBytes(true)
              << ",\"process_working_set_bytes_before\":" << MemBytes(false)
              << ",\"cases\":{";
    bool First = true;
    auto RunCase = [&](const std::string& Name, const FiniteMagnetProtocol& P, bool bPair, int Count)
    {
        double Checksum = 0.0;
        for (int I = 0; I < Warmup; ++I)
        {
            double V = 0.0;
            for (int K = 0; K < Count; ++K) V += bPair ? PairOnce(P) : FieldOnce(P);
            Checksum += V;
        }
        std::vector<double> Raw;
        Raw.reserve(Repeats);
        for (int R = 0; R < Repeats; ++R)
        {
            const auto T0 = Clock::now();
            double V = 0.0;
            for (int K = 0; K < Count; ++K) V += bPair ? PairOnce(P) : FieldOnce(P);
            const auto T1 = Clock::now();
            const double Ms = std::chrono::duration<double, std::milli>(T1 - T0).count();
            Raw.push_back(Ms);
            Checksum += V;
        }
        PrintRaw(Name.c_str(), Raw, Checksum, First);
        First = false;
    };
    // Single field query cylinder.
    {
        FiniteMagnetProtocol P;
        P.Operation = 0; P.Point = {1.7, 0.8, 4.2};
        P.Bodies = {Cylinder(1.2, 2.0, 8.0e5, 0.0, 0.0, 0.0)};
        RunCase("field_cylinder_1", P, false, 1);
    }
    {
        FiniteMagnetProtocol P;
        P.Operation = 0; P.Point = {2.0, 1.0, 3.0};
        P.Bodies = {Cuboid(1.0, 1.2, 2.0, 8.0e5, 0.0, 0.0, 0.0)};
        RunCase("field_cuboid_1", P, false, 1);
    }
    // 1/10/100 independent source field queries (protocol superposition limited to max_bodies=16).
    for (int N : {1, 10, 100})
    {
        FiniteMagnetProtocol P;
        P.Operation = 0; P.Point = {0.5, 0.3, 5.0};
        P.Bodies.push_back(Cuboid(0.5, 0.5, 0.8, 5.0e5, 0.1, 0.2, 0.0));
        RunCase("field_independent_sources_" + std::to_string(N), P, false, N);
    }
    // One in-protocol superposition case within max_bodies=16.
    {
        FiniteMagnetProtocol P;
        P.Operation = 0; P.Point = {0.5, 0.3, 5.0};
        for (int I = 0; I < kFiniteMagnetMaxBodies; ++I)
            P.Bodies.push_back(Cuboid(0.5, 0.5, 0.8, 5.0e5, 2.5 * I + 0.1, 0.2, 0.0));
        RunCase("field_superposition_16", P, false, 1);
    }
    // Pair interaction 1/10/100 independent pairs.
    for (int N : {1, 10, 100})
    {
        // N independent pair protocols (distinct centers/magnetizations); execute all N in one timed invocation.
        std::vector<FiniteMagnetProtocol> Pairs;
        for (int I = 0; I < N; ++I)
        {
            FiniteMagnetProtocol P;
            P.Operation = 1;
            const double S = 6.0 * I;
            P.Bodies = {Cuboid(1.0, 0.8, 1.2, 8.0e5 * (I % 2 ? -1.0 : 1.0), S, 0.0, 0.0),
                        Cuboid(0.7, 0.9, 1.0, 5.0e5, S + 2.2, 0.4, 0.2)};
            Pairs.push_back(P);
        }
        double Checksum = 0.0;
        for (int I = 0; I < Warmup; ++I)
            for (const auto& P : Pairs) Checksum += PairOnce(P);
        std::vector<double> Raw;
        for (int R = 0; R < Repeats; ++R)
        {
            const auto T0 = Clock::now();
            double V = 0.0;
            for (const auto& P : Pairs) V += PairOnce(P);
            const auto T1 = Clock::now();
            Raw.push_back(std::chrono::duration<double, std::milli>(T1 - T0).count());
            Checksum += V;
        }
        PrintRaw(("pair_cuboid_cuboid_" + std::to_string(N)).c_str(), Raw, Checksum, First);
        First = false;
    }
    for (int N : {1, 10})
    {
        FiniteMagnetProtocol P;
        P.Operation = 1;
        P.Bodies = {Cylinder(0.5, 1.0, 8.0e5, 0.0, 0.0, 0.0),
                    Cylinder(0.4, 0.8, 5.0e5, 2.3, 0.3, 0.2)};
        RunCase("pair_cylinder_cylinder_" + std::to_string(N), P, true, N);
    }
    std::cout << "},\"process_peak_working_set_bytes_after\":" << MemBytes(true)
              << ",\"process_working_set_bytes_after\":" << MemBytes(false)
              << ",\"checksum_consumed\":true}\n";
    return 0;
}
