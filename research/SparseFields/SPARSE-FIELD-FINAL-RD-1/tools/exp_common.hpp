// SPARSE-FIELD-FINAL-RD-1: measurement helper.
#pragma once
#include "report.hpp"
#include <functional>

namespace SparseRD
{
template <class Runner>
inline void MeasureVariant(const char* Exp, const char* Scenario, const char* Variant, const char* Note,
    int N, int Seed, int Samples, Runner&& Run)
{
    Result Res; Res.Experiment = Exp; Res.Scenario = Scenario; Res.Variant = Variant; Res.Note = Note;
    Res.N = N; Res.Seed = Seed; Res.Samples = Samples;
    uint64 FirstHash = 0; bool bDet = true;
    for (int S = 0; S < Samples; ++S)
    {
        const uint64 A0 = Allocs().Calls, B0 = Allocs().Bytes;
        const double T0 = NowNs();
        Sample Sm = Run(S);
        Sm.TotalNs = NowNs() - T0;
        Sm.AllocCalls = static_cast<long long>(Allocs().Calls - A0);
        Sm.AllocBytes = static_cast<long long>(Allocs().Bytes - B0);
        Sm.Deterministic = Sm.NoNaN;
        if (S == 0) FirstHash = Sm.Hash; else if (Sm.Hash != FirstHash) bDet = false;
        Res.Runs.push_back(Sm);
    }
    Res.Runs.back().Deterministic = Res.Runs.back().Deterministic && bDet;
    Res.Runs.back().Parity = Res.Runs.back().Parity && Res.Runs.back().Deterministic;
    Res.Emit();
}
}
