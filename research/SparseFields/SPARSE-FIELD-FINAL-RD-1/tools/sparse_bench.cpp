// SPARSE-FIELD-FINAL-RD-1: offline sparse-field/adaptive/solver benchmark.
#include "exp_sparse.hpp"
#include "exp_adaptive.hpp"
#include "exp_elliptic.hpp"
#include "exp_time_adverse.hpp"
#include <cstdlib>
#include <new>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace SparseRD;

static uint64 gNewCalls = 0, gNewBytes = 0;
void* operator new(std::size_t N)
{
    ++gNewCalls; gNewBytes += N; void* P = std::malloc(N ? N : 1);
    if (!P) throw std::bad_alloc(); return P;
}
void operator delete(void* P) noexcept { std::free(P); }
void operator delete(void* P, std::size_t) noexcept { std::free(P); }
void* operator new[](std::size_t N) { return operator new(N); }
void operator delete[](void* P) noexcept { std::free(P); }
void operator delete[](void* P, std::size_t) noexcept { std::free(P); }

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string Only = argc > 1 ? argv[1] : "";
    if (Only.empty() || Only == "E1") { EmitE1(); EmitE1AosSoa(); }
    if (Only.empty() || Only == "E2") EmitE2();
    if (Only.empty() || Only == "E3") EmitE3();
    if (Only.empty() || Only == "E4") EmitE4();
    if (Only.empty() || Only == "E5" || Only == "E11") EmitE5E11();
    if (Only.empty() || Only == "E6") EmitE6();
    if (Only.empty() || Only == "E7") EmitE7();
    if (Only.empty() || Only == "E8") EmitE8();
    if (Only.empty() || Only == "E9") EmitE9();
    if (Only.empty() || Only == "E10") EmitE10();
    if (Only.empty() || Only == "E12") EmitE12();
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Mem; Mem.cb = sizeof(Mem); unsigned long long Peak = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&Mem, sizeof(Mem))) Peak = (unsigned long long)Mem.PeakWorkingSetSize;
    std::printf("{\"type\":\"meta\",\"benchmark\":\"SPARSE-FIELD-FINAL-RD-1\",\"timer\":\"steady_clock\",\"unit\":\"ms/bytes in fields\","
        "\"process_peak_working_set_bytes\":%llu,\"base_sha\":\"edf378e7\","
        "\"cpu\":\"Intel Core i5-10200H @ 2.40GHz (4C/8T)\",\"memory_gb\":31.83,"
        "\"gpu\":\"RTX 3060 Laptop 6GB (NOT_RUN)\",\"ue_ubt_run\":false}\n", Peak);
#endif
    return 0;
}
