// SAR standalone C++ CLI. JSON to stdout; diagnostics to stderr.
#include "sar/Scenarios.h"
#include "sar/SpfContractV2.h"
#include "sar/SpfScenario.h"
#include "sar/TraceRunner.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>

uint64_t gSarAllocCount = 0;
uint64_t gSarLiveAllocs = 0;
uint64_t gSarPeakLiveAllocs = 0;

namespace {
inline void NoteAlloc() {
    ++gSarAllocCount;
    ++gSarLiveAllocs;
    if (gSarLiveAllocs > gSarPeakLiveAllocs) { gSarPeakLiveAllocs = gSarLiveAllocs; }
}
}

void* operator new(std::size_t sz) {
    void* p = std::malloc(sz == 0 ? 1 : sz);
    if (!p) { throw std::bad_alloc(); }
    NoteAlloc();
    return p;
}
void* operator new[](std::size_t sz) { return ::operator new(sz); }
void* operator new(std::size_t sz, const std::nothrow_t&) noexcept {
    void* p = std::malloc(sz == 0 ? 1 : sz);
    if (p) { NoteAlloc(); }
    return p;
}
void* operator new[](std::size_t sz, const std::nothrow_t& nt) noexcept { return ::operator new(sz, nt); }
void operator delete(void* p) noexcept {
    if (!p) { return; }
    if (gSarLiveAllocs > 0) { --gSarLiveAllocs; }
    std::free(p);
}
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

namespace {
void SyncAllocGlobals() {}

void PrintUsage() {
    std::cerr << "usage: sar-core <command> [options]\n"
              << "  describe | profiles\n"
              << "  simulate --profile <name> --trace <csv> [--scenario <label>] [--no-actuators]\n"
              << "  analyze-trace --trace <csv>\n"
              << "  scenario-e | scenario-i | scenario-j | scenario-spf-legacy | benchmark\n"
              << "  spf-v2-session-legacy (HISTORICAL v2.0 test-only ledger; not current wire boundary)\n"
              << "  SPF-SAR-2.1 public boundary: python CLI/sar.py spf-v21-* commands\n";
}

std::string ArgValue(int argc, char** argv, const std::string& flag, const std::string& def = "") {
    for (int i = 2; i + 1 < argc; ++i) {
        if (flag == argv[i]) { return argv[i + 1]; }
    }
    return def;
}
bool HasFlag(int argc, char** argv, const std::string& flag) {
    for (int i = 2; i < argc; ++i) {
        if (flag == argv[i]) { return true; }
    }
    return false;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { PrintUsage(); return 2; }
    const std::string cmd = argv[1];
    if (cmd == "describe") {
        std::cout << sar::DescribeJson() << "\n";
        return 0;
    }
    if (cmd == "profiles") {
        std::cout << sar::ProfilesJson() << "\n";
        return 0;
    }
    if (cmd == "simulate") {
        const std::string profile = ArgValue(argc, argv, "--profile", "terralab_33ms");
        const std::string trace = ArgValue(argc, argv, "--trace", "");
        const std::string scenario = ArgValue(argc, argv, "--scenario", "");
        if (trace.empty()) {
            std::cout << "{\"ok\":false,\"error\":\"--trace is required\"}\n";
            return 2;
        }
        const bool actuators = !HasFlag(argc, argv, "--no-actuators");
        const sar::SimulationResult r = sar::RunTraceSimulation(profile, trace, scenario, actuators);
        std::cout << sar::SimulationResultToJson(r) << "\n";
        return r.ok ? 0 : 1;
    }
    if (cmd == "analyze-trace") {
        const std::string trace = ArgValue(argc, argv, "--trace", "");
        if (trace.empty()) {
            std::cout << "{\"ok\":false,\"error\":\"--trace is required\"}\n";
            return 2;
        }
        std::cout << sar::AnalyzeTraceJson(trace) << "\n";
        return 0;
    }
    if (cmd == "scenario-e") { std::cout << sar::RunScenarioE() << "\n"; return 0; }
    if (cmd == "scenario-i") { std::cout << sar::RunScenarioI() << "\n"; return 0; }
    if (cmd == "scenario-j") { SyncAllocGlobals(); std::cout << sar::RunScenarioJ() << "\n"; return 0; }
    if (cmd == "scenario-spf" || cmd == "scenario-spf-legacy") {
        std::cout << sar::RunScenarioSpf() << "\n";
        return 0;
    }
    if (cmd == "spf-v2-session") {
        // Historical v2.0 raw session is NOT a public current wire boundary.
        // SPF-SAR-2.1 public boundary is the validated Python boundary
        // (Core/python/sar/spf_contract_v21.py / `python CLI/sar.py spf-v21-session`).
        // Refuse before reading stdin or constructing any adapter/ledger.
        std::cout << "{\"ok\":false,\"code\":\"LEGACY_V2_SESSION_DISABLED\","
                     "\"error\":\"unvalidated raw C++ v2.0 session is disabled; "
                     "use SPF-SAR-2.1 public validated boundary\"}\n";
        return 2;
    }
    if (cmd == "spf-v2-session-legacy") {
        // HISTORICAL V2.0 TEST-ONLY legacy ledger; isolated from current v2.1 state
        // and never exposed as the current public wire endpoint.
        sar::SpfContractV2 adapter;
        std::string line;
        while (std::getline(std::cin, line)) {
            if (line.empty()) { continue; }
            try {
                sar::JsonValue cmd = sar::JsonValue::Parse(line);
                sar::JsonValue out = adapter.HandleCommand(cmd);
                std::cout << out.Dump() << "\n" << std::flush;
            } catch (const std::exception& exc) {
                sar::JsonValue err = sar::JsonValue::Object();
                err.Set("ok", false);
                err.Set("error", std::string("adapter_error: ") + exc.what());
                std::cout << err.Dump() << "\n" << std::flush;
            }
        }
        return 0;
    }
    if (cmd == "benchmark") {
        std::cout << sar::RunBenchmark() << "\n";
        return 0;
    }
    PrintUsage();
    return 2;
}
