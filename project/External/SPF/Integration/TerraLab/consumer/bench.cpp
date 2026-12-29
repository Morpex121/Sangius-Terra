// SPF-INTEGRATION-READINESS-1 public consumer/facade benchmark (public headers only).
#include "spf/PublicApi.h"
#include "spf/StatefulFacade.h"
#include "spf/RLC.h"
#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
using namespace spf::em;
using Clock = std::chrono::high_resolution_clock;

#ifndef SPF_DEFAULT_CATALOG_PATH
#define SPF_DEFAULT_CATALOG_PATH "Data/Materials/materials.csv"
#endif
static std::string Catalog = SPF_DEFAULT_CATALOG_PATH;

static CoupledE2Protocol Base()
{
    CoupledE2Protocol p;
    p.StateId = "bench_coupled";
    p.ECapacityJ = 100000.0; p.EAvailableJ = 100000.0; p.VocV = 10.0; p.RintOhm = 1.0;
    p.RcoilOhm = 0.2; p.RloadOhm = 1.0; p.ImaxA = 100.0; p.PterminalMaxW = 100000.0;
    p.L0H = 1.0; p.LqHPerM = 0.1; p.MassKg = 1.0; p.Q0 = 0.1; p.V0 = 0.0; p.I0 = 0.0;
    p.QMin = 0.0; p.QMax = 1.0; p.VMax = 100.0;
    p.ThermalMassKg = 0.2; p.ThermalInitialK = 300.0; p.ThermalValidMaxK = 400.0;
    p.ThermalCatalogCsv = Catalog; p.JournalMaxEntries = 256;
    return p;
}
static long long Mem(bool peak)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX c{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c)))
        return static_cast<long long>(peak ? c.PeakWorkingSetSize : c.WorkingSetSize);
#endif
    return -1;
}
static double One(const std::string& stage, int n)
{
    double checksum = 0.0;
    EmStatus St; TxResult R;
    if (stage == "coupled_seq_steps")
    {
        CoupledE2Session s; s.Init(Base(), St);
        for (int k = 0; k < n; ++k)
        {
            std::string id = "r" + std::to_string(k);
            s.Step(id, 0.0001, nullptr, R, St);
            checksum += R.Metrics["E_after_J"];
        }
    }
    else if (stage == "conduction_chain_cells")
    {
        ConductionTxProtocol p; p.StateId = "bench_cond"; p.Cells = n;
        for (int i = 0; i < n; ++i)
        {
            p.C_JPerK.push_back(1000.0); p.T0K.push_back(300.0 + 0.01 * (i % 10));
            p.TMinK.push_back(1.0); p.TMaxK.push_back(2000.0);
            if (i + 1 < n) { p.Edges.push_back({i, i + 1}); p.G_WPerK.push_back(1.0); }
        }
        ConductionTxSession s; s.Init(p, St); s.Step("s", 1.0, nullptr, R, St);
        checksum += R.Metrics["total_internal_energy_J"];
    }
    else if (stage == "conduction_snapshot_roundtrip")
    {
        ConductionTxProtocol p; p.StateId = "bench_cond_rt"; p.Cells = 2;
        p.C_JPerK = {1000.0, 1000.0}; p.T0K = {300.0, 400.0}; p.TMinK = {1.0, 1.0}; p.TMaxK = {2000.0, 2000.0};
        p.Edges = {{0, 1}}; p.G_WPerK = {10.0};
        ConductionTxSession s; s.Init(p, St); s.Step("s", 1.0, nullptr, R, St);
        const std::string snap = s.SerializeSnapshot(St);
        for (int k = 0; k < n; ++k)
        {
            ConductionTxSession r; r.DeserializeSnapshot(snap, St); checksum += r.T[0];
        }
    }
    else if (stage == "coupled_snapshot_serialize")
    {
        CoupledE2Session s; s.Init(Base(), St); s.Step("r", 0.0001, nullptr, R, St);
        for (int k = 0; k < n; ++k)
        {
            std::string snap = s.SerializeSnapshot(St); checksum += static_cast<double>(snap.size());
        }
    }
    else if (stage == "journal_replay")
    {
        CoupledE2Session s; s.Init(Base(), St); s.Step("r", 0.0001, nullptr, R, St);
        for (int k = 0; k < n; ++k)
        {
            s.Step("r", 0.0001, nullptr, R, St); checksum += static_cast<double>(s.Env.Revision);
        }
    }
    else if (stage == "stateless_rlc")
    {
        RlcProtocol p; p.Topology = ERlcTopology::RC; p.Steps = 1; p.DtS = 0.001;
        p.RCoilOhm = 1.0; p.RLoadOhm = 1.0; p.CF = 1.0; p.VoltageInitialV = 1.0; p.Q0C = 0.0; p.I0A = 0.0;
        for (int k = 0; k < n; ++k)
        {
            RlcResult r; SimulateRlc(p, r, St); checksum += r.FinalQC;
        }
    }
    return checksum;
}

int main(int argc, char** argv)
{
    if (argc > 1) Catalog = argv[1];
    std::ios::sync_with_stdio(false); std::cout.precision(17);
    const int W = 5, Rp = 30;
    std::cout << "{\"harness\":\"spf_terralab_consumer_bench\",\"warmup\":5,\"repeats\":30,\"threads\":1,"
              << "\"compiler_msvc\":" << _MSC_VER << ",\"api_version\":\"" << spf::integration::kPublicApiVersion
              << "\",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":"
              << Mem(true) << ",\"cases\":{";
    bool first = true;
    auto Run = [&](const std::string& name, const char* stage, int n)
    {
        double ck = One(stage, n);
        for (int i = 0; i < W; ++i) ck += One(stage, n);
        std::vector<double> raw;
        for (int r = 0; r < Rp; ++r)
        {
            auto t0 = Clock::now();
            ck += One(stage, n);
            raw.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
        }
        if (!first) std::cout << ",";
        first = false;
        std::cout << "\"" << name << "\":{\"raw_ms\":[";
        for (size_t i = 0; i < raw.size(); ++i) { if (i) std::cout << ","; std::cout << raw[i]; }
        std::cout << "],\"checksum\":" << ck << ",\"loops\":" << n << "}";
    };
    for (int n : {1, 10, 100, 1000}) Run("coupled_seq_steps_" + std::to_string(n), "coupled_seq_steps", n);
    for (int n : {1, 10, 100, 1000, 10000}) Run("conduction_chain_cells_" + std::to_string(n), "conduction_chain_cells", n);
    for (int n : {1, 10, 100, 1000}) Run("conduction_snapshot_roundtrip_" + std::to_string(n), "conduction_snapshot_roundtrip", n);
    for (int n : {1, 10, 100, 1000}) Run("coupled_snapshot_serialize_" + std::to_string(n), "coupled_snapshot_serialize", n);
    for (int n : {1, 10, 100, 1000}) Run("journal_replay_" + std::to_string(n), "journal_replay", n);
    for (int n : {1, 10, 100, 1000}) Run("stateless_rlc_" + std::to_string(n), "stateless_rlc", n);
    std::cout << "},\"process_peak_working_set_bytes_after\":" << Mem(true) << "}\n";
    return 0;
}
