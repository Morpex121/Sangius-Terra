// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: offline adaptive-time / cross-system benchmark.
#include "exp_thermal.hpp"
#include "exp_wave.hpp"
#include "exp_reaction.hpp"
#include "exp_queue.hpp"
#include "exp_combined.hpp"
#include <cstdlib>
#include <new>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace AdaptiveTimeRD;

static uint64 gNewCalls = 0, gNewBytes = 0;
void* operator new(std::size_t N)
{
    ++gNewCalls; gNewBytes += N;
    void* P = std::malloc(N ? N : 1);
    if (!P) throw std::bad_alloc();
    return P;
}
void operator delete(void* P) noexcept { std::free(P); }
void operator delete(void* P, std::size_t) noexcept { std::free(P); }
void* operator new[](std::size_t N) { return operator new(N); }
void operator delete[](void* P) noexcept { std::free(P); }
void operator delete[](void* P, std::size_t) noexcept { std::free(P); }

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string Only = (argc > 1) ? argv[1] : "";
    std::vector<ScenarioResult> Out;
    if (Only.empty() || Only == "E1") RunE1(Out);
    if (Only.empty() || Only == "E2") RunE2(Out);
    if (Only.empty() || Only == "E3") RunE3(Out);
    if (Only.empty() || Only == "E4") RunE4(Out);
    if (Only.empty() || Only == "E5") RunE5(Out);
    if (Only.empty() || Only == "E6") RunE6(Out);
    if (Only.empty() || Only == "E7") RunE7(Out);
    if (Only.empty() || Only == "E8") RunE8(Out);
    if (Only.empty() || Only == "E9") RunE9(Out);
    if (Only.empty() || Only == "E10") RunE10(Out);
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Mem; Mem.cb = sizeof(Mem);
    unsigned long long Peak = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&Mem, sizeof(Mem)))
        Peak = (unsigned long long)Mem.PeakWorkingSetSize;
    std::printf("{\"type\":\"meta\",\"benchmark\":\"ADAPTIVE-TIME-CROSS-SYSTEM-RD-1\",\"timer\":\"steady_clock\",\"unit\":\"ns/ms in field names\","
        "\"process_peak_working_set_bytes\":%llu,\"base_sha\":\"edf378e7\","
        "\"cpu\":\"Intel Core i5-10200H @ 2.40GHz (4C/8T)\",\"memory_gb\":31.83,"
        "\"gpu\":\"RTX 3060 Laptop 6GB (NOT_RUN)\",\"ue_ubt_run\":false}\n", Peak);
#endif
    return 0;
}
