#include "SMS/SmsConnectivity.h"
#include "SMS/SmsLattice.h"
#include "SMS/SmsNodeBeam.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <cstdint>
#include <random>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE6ConnectivityTest, "Game.SMS.Native.E6Connectivity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE6ConnectivityTest::RunTest(const FString&)
{
    using namespace SmsNative;
    int GraphMismatches = 0, VoxelMismatches = 0;
    int ChainWork = 0, PlaneSplits = 0, PlaneWork = 0;
    for (unsigned Seed = 0; Seed < 3; ++Seed)
    {
        std::mt19937 Rng(Seed);
        std::uniform_real_distribution<double> U01(0.0, 1.0);
        const int N = 50;
        std::vector<std::pair<int, int>> Edges;
        for (int I = 0; I < N; ++I)
        {
            for (int J = I + 1; J < N; ++J)
            {
                if (U01(Rng) < 0.08) Edges.push_back(std::make_pair(I, J));
            }
        }
        FSmsLocalGraphConnectivity Local(N, Edges);
        std::vector<int> FullLab;
        int FullCount = 0;
        SmsComponentsFull(N, Edges, FullLab, FullCount);
        if (FullCount != Local.NComp || SmsCanonicalPartition(FullLab) != Local.Canonical()) ++GraphMismatches;
        std::vector<std::pair<int, int>> Remaining = Edges;
        std::vector<int> Order(Edges.size());
        for (int I = 0; I < static_cast<int>(Order.size()); ++I) Order[static_cast<std::size_t>(I)] = I;
        std::shuffle(Order.begin(), Order.end(), Rng);
        const int Events = std::min(30, static_cast<int>(Order.size()));
        for (int E = 0; E < Events; ++E)
        {
            const auto& Edge = Edges[static_cast<std::size_t>(Order[static_cast<std::size_t>(E)])];
            Local.RemoveEdge(Edge.first, Edge.second);
            Remaining.erase(std::remove(Remaining.begin(), Remaining.end(), Edge), Remaining.end());
            SmsComponentsFull(N, Remaining, FullLab, FullCount);
            if (FullCount != Local.NComp || SmsCanonicalPartition(FullLab) != Local.Canonical()) ++GraphMismatches;
        }
    }
    for (unsigned Seed = 0; Seed < 2; ++Seed)
    {
        std::mt19937 Rng(100 + Seed);
        const int Nx = 7, Ny = 7, Nz = 7;
        std::vector<std::uint8_t> Mask(static_cast<std::size_t>(Nx * Ny * Nz), 1);
        FSmsLocalVoxelConnectivity Local(Nx, Ny, Nz, Mask);
        std::vector<int> FullLab;
        int FullCount = 0;
        SmsVoxelFullComponents(Nx, Ny, Nz, Local.Active, FullLab, FullCount);
        if (FullCount != Local.NComp || SmsCanonicalPartition(FullLab) != Local.Canonical()) ++VoxelMismatches;
        std::vector<int> Cells(static_cast<std::size_t>(Nx * Ny * Nz));
        for (int I = 0; I < static_cast<int>(Cells.size()); ++I) Cells[static_cast<std::size_t>(I)] = I;
        std::shuffle(Cells.begin(), Cells.end(), Rng);
        int Events = 0;
        for (int Flat : Cells)
        {
            if (Events >= 120) break;
            const int X = Flat / (Ny * Nz);
            const int Rem = Flat % (Ny * Nz);
            const int Y = Rem / Nz;
            const int Z = Rem % Nz;
            if (!Local.IsActive(X, Y, Z)) continue;
            Local.Remove(X, Y, Z);
            ++Events;
            SmsVoxelFullComponents(Nx, Ny, Nz, Local.Active, FullLab, FullCount);
            if (FullCount != Local.NComp || SmsCanonicalPartition(FullLab) != Local.Canonical())
            {
                ++VoxelMismatches;
                break;
            }
        }
    }
    TestTrue(TEXT("graph random deletion partition equality"), GraphMismatches == 0);
    TestTrue(TEXT("voxel random deletion partition equality"), VoxelMismatches == 0);

    // Voxel plane cut (8^3): honest worst-case split cost is O(component).
    {
        const int Nx = 8, Ny = 8, Nz = 8;
        std::vector<std::uint8_t> Mask(static_cast<std::size_t>(Nx * Ny * Nz), 1);
        FSmsLocalVoxelConnectivity Local(Nx, Ny, Nz, Mask);
        for (int Y = 0; Y < Ny; ++Y)
        {
            for (int Z = 0; Z < Nz; ++Z)
            {
                if (Local.Remove(4, Y, Z)) ++PlaneSplits;
            }
        }
        std::vector<int> FullLab;
        int FullCount = 0;
        SmsVoxelFullComponents(Nx, Ny, Nz, Local.Active, FullLab, FullCount);
        TestTrue(TEXT("plane cut partition equality"), FullCount == Local.NComp &&
            SmsCanonicalPartition(FullLab) == Local.Canonical() && PlaneSplits == 1);
        PlaneWork = static_cast<int>(Local.LocalWorkNodes);
        AddInfo(FString::Printf(TEXT("SMS_E6 voxel plane cut splits=%d local_work_nodes=%d"), PlaneSplits, PlaneWork));
    }
    // Worst-case chain middle break: local maintenance costs O(component), not O(1).
    {
        const int N = 256;
        std::vector<std::pair<int, int>> Edges;
        for (int I = 0; I < N - 1; ++I) Edges.push_back(std::make_pair(I, I + 1));
        FSmsLocalGraphConnectivity Local(N, Edges);
        const bool bSplit = Local.RemoveEdge(N / 2 - 1, N / 2);
        TestTrue(TEXT("chain middle break splits"), bSplit && Local.NComp == 2);
        ChainWork = static_cast<int>(Local.LocalWorkNodes);
        TestTrue(TEXT("worst-case local work is O(component)>=N/2"), ChainWork >= N / 2);
        AddInfo(FString::Printf(TEXT("SMS_E6 chain middle break local_work_nodes=%d (honest worst-case)"), ChainWork));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE7BenchmarkTest, "Game.SMS.Native.E7CostBenchmark",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE7BenchmarkTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const std::vector<double> AList = {0.04, 0.02, 0.0125, 0.008};
    for (double A : AList)
    {
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Bonds;
        SmsTriangularGeometry(0.8, 0.08, A, Nodes, Bonds);
        const double K = 25.98e9;
        const double M = 1.0;
        FSmsNodeBeamSystem Sys;
        Sys.Init(Nodes, Bonds, K, M, 0.0, false, 0.0, false, 0.0);
        std::vector<FVec2> V0(Nodes.size(), FVec2(0.0, 0.0));
        Sys.SetState(Nodes, V0);
        const double T0 = FPlatformTime::Seconds();
        FSmsForceDiag Diag;
        for (int Step = 0; Step < 50; ++Step) Sys.Step(1e-7, Diag);
        const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
        AddInfo(FString::Printf(TEXT("SMS_E7 NB nodes=%d bonds=%d steps=50 wall_ms=%.6g"),
            static_cast<int>(Nodes.size()), static_cast<int>(Bonds.size()), Ms));
        TestTrue(TEXT("benchmark measured finite non-negative"), Nodes.size() > 0 && Ms >= 0.0 && std::isfinite(Ms));
    }
    // Full vs local voxel work counters (not a universal UE speedup claim).
    const int Nx = 16, Ny = 16, Nz = 16;
    std::vector<std::uint8_t> Mask(static_cast<std::size_t>(Nx * Ny * Nz), 1);
    FSmsLocalVoxelConnectivity Local(Nx, Ny, Nz, Mask);
    const double T1 = FPlatformTime::Seconds();
    for (int I = 0; I < 10; ++I) Local.Remove(3 + I, 5, 5);
    const double LocalMs = (FPlatformTime::Seconds() - T1) * 1000.0;
    const double T2 = FPlatformTime::Seconds();
    std::vector<int> FullLab;
    int FullCount = 0;
    SmsVoxelFullComponents(Nx, Ny, Nz, Local.Active, FullLab, FullCount);
    const double FullMs = (FPlatformTime::Seconds() - T2) * 1000.0;
    AddInfo(FString::Printf(TEXT("SMS_E7 voxel 16^3 local_work=%d local_ms=%.6g full_ms=%.6g (work counters, not UE claim)"),
        static_cast<int>(Local.LocalWorkNodes), LocalMs, FullMs));
    TestTrue(TEXT("counter sanity"), Local.LocalWorkNodes > 0 && FullCount == Local.NComp);
    return true;
}

#endif
