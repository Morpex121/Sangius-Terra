// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: 1-D synchronous multirate conservative
// scheduler prototype on existing cell/face contracts. A cell has an integer
// step multiplier (1,2,4,8...; 0 = sleeping). Faces are processed at the faster
// endpoint cadence; the slower/sleeping endpoint accumulates the opposite
// conservative delta until its next due tick. Exact conservation per face,
// deterministic ascending face order, no wall-clock dependency.
#pragma once
#include "common.hpp"
#include <array>

namespace AdaptiveTimeRD
{
enum StepperMutation : uint32_t
{
    StMutNone = 0,
    StMutMissedFlux = 1u << 0,
    StMutDoubleFlux = 1u << 1,       // doubles right endpoint delta only
    StMutWrongDt = 1u << 2,          // uses dt*2 on both endpoints
    StMutDropPending = 1u << 3,      // discards slower endpoint pending delta
    StMutReverseInPlace = 1u << 4,   // reverse faces, in-place Gauss-Seidel update
    StMutWakeNever = 1u << 5,        // sleeping cells never wake on pending
    StMutWakeWrongCell = 1u << 6,    // wakes wrong index (mutation test)
    StMutOrderReverse = 1u << 7,     // deterministic but reversed face order (control/order check)
    StMutDropRemainder = 1u << 8     // TemporalClock drops fractional remainder
};

using FieldArray = std::array<std::vector<double>, 4>;

struct GridStats
{
    long long Ticks = 0, FaceEvals = 0, CellUpdates = 0, ActiveCellTicks = 0;
    long long CrossLevelFaces = 0, SyncTicks = 0, PendingApplies = 0;
    long long WakeEvents = 0, ExternalWakes = 0, LevelSwitches = 0;
    long long BytesCopied = 0, Allocations = 0, AllocBytes = 0;
    long long SleepCellTicks = 0, FacesSkippedSleep = 0;
    void Reset()
    {
        Ticks = FaceEvals = CellUpdates = ActiveCellTicks = CrossLevelFaces = SyncTicks = PendingApplies = 0;
        WakeEvents = ExternalWakes = LevelSwitches = BytesCopied = Allocations = AllocBytes = 0;
        SleepCellTicks = FacesSkippedSleep = 0;
    }
};

class GridStepper
{
public:
    int N = 0;
    int Fields = 1;
    double Dx = 1.0;
    double DtBase = 1.0;
    bool bPeriodic = false;
    uint32_t Mut = StMutNone;
    long long Tick = 0;
    FieldArray U;       // [field][cell]
    FieldArray Pending; // conservative delta held for slower/sleeping cells
    FieldArray DNow;    // scratch delta for cells due this tick
    std::vector<int> Level;
    std::vector<uint8_t> WakeRequested;
    GridStats Stats;
    std::vector<long long> WakeLatencies;
    std::array<long long, 4> SwitchCounts{0, 0, 0, 0};

    void Init(int InN, int InFields, double InDx, double InDtBase, bool bInPeriodic)
    {
        N = InN; Fields = InFields; Dx = InDx; DtBase = InDtBase; bPeriodic = bInPeriodic;
        Tick = 0;
        for (int F = 0; F < 4; ++F)
        {
            U[F].assign(N, 0.0);
            Pending[F].assign(N, 0.0);
            DNow[F].assign(N, 0.0);
        }
        Level.assign(N, 1);
        WakeRequested.assign(N, 0);
        Stats = GridStats();
        Stats.Allocations += 16; Stats.AllocBytes += (sizeof(double) * 3 * 4 + sizeof(int)) * N;
        WakeLatencies.clear();
        SwitchCounts = {0, 0, 0, 0};
    }

    bool Due(int C) const
    {
        const int L = Level[C];
        return L > 0 && (Tick % L) == 0;
    }

    void SetLevel(int C, int L, bool bCountSwitch = true)
    {
        if (C < 0 || C >= N) return;
        if (Level[C] != L)
        {
            const int Bucket = std::min(3, std::max(0, (L == 0 ? 3 : (L <= 1 ? 0 : (L == 2 ? 1 : 2)))));
            ++SwitchCounts[Bucket];
            if (bCountSwitch) ++Stats.LevelSwitches;
            Level[C] = L;
        }
    }
    void SetAllLevels(int L) { for (int C = 0; C < N; ++C) SetLevel(C, L, false); }
    void SetRegionLevel(int Begin, int End, int L) { for (int C = Begin; C < End; ++C) SetLevel(C, L, true); }

    void RequestWake(int C)
    {
        if (C < 0 || C >= N) return;
        WakeRequested[C] = 1;
        if (Level[C] == 0) SetLevel(C, 1, true);
        ++Stats.ExternalWakes;
    }

    double TotalField(int F) const
    {
        double S = 0;
        for (int C = 0; C < N; ++C) S += U[F][C] + Pending[F][C];
        return S;
    }
    double TotalFieldActive(int F) const
    {
        double S = 0;
        for (int C = 0; C < N; ++C) S += U[F][C];
        return S;
    }
    StateHash HashState() const
    {
        StateHash H;
        H.MixInt(Tick);
        for (int F = 0; F < Fields; ++F)
        {
            H.MixVec(U[F]);
            H.MixVec(Pending[F]);
        }
        for (int C = 0; C < N; ++C) H.MixInt(Level[C]);
        return H;
    }

    // Flux(c, U, OutFlux): flux from cell c to right neighbor (per second).
    // Source(c, dtCell, U): cell-local source/reaction/phase update (due cells only).
    // Wake(c, Pending, U): physical wake condition for sleeping cells.
    template <class FluxFn, class SourceFn, class WakeFn>
    void AdvanceTick(FluxFn&& Flux, SourceFn&& Source, WakeFn&& Wake)
    {
        ++Tick; ++Stats.Ticks;
        ++Stats.Allocations; // per-tick scratch reuse assumed zero alloc; retained count only
        const int NumFaces = bPeriodic ? N : N - 1;
        for (int F = 0; F < Fields; ++F)
            std::fill(DNow[F].begin(), DNow[F].end(), 0.0);
        bool bHadSync = false;
        long long FaceCounter = 0;

        auto ProcessFace = [&](int C)
        {
            const int R = (C + 1 == N) ? 0 : C + 1;
            const int LA = Level[C], LB = Level[R];
            int Mult = 0;
            if (LA == 0 && LB == 0) { ++Stats.FacesSkippedSleep; return; }
            if (LA == 0) Mult = LB;
            else if (LB == 0) Mult = LA;
            else Mult = std::min(LA, LB);
            if (Mult <= 0 || (Tick % Mult) != 0) return;
            ++FaceCounter;
            if ((Mut & StMutMissedFlux) && (FaceCounter % 7) == 0) return;
            const bool bCross = (LA != LB);
            if (bCross)
            {
                ++Stats.CrossLevelFaces;
                Stats.BytesCopied += 2 * Fields * static_cast<long long>(sizeof(double));
                bHadSync = true;
            }
            double FluxOut[4] = {0, 0, 0, 0};
            Flux(C, U, FluxOut);
            double Dt = DtBase * static_cast<double>(Mult);
            if (Mut & StMutWrongDt) Dt *= 2.0;
            const bool DueA = Due(C), DueB = Due(R);
            for (int F = 0; F < Fields; ++F)
            {
                double D = FluxOut[F] * Dt;
                if (Mut & StMutDoubleFlux) D *= 2.0; // breaks opposite-flux balance on one side
                const double Left = -D, Right = +D;
                if (DueA) DNow[F][C] += Left; else Pending[F][C] += Left;
                if (DueB) DNow[F][R] += Right * ((Mut & StMutDoubleFlux) ? 0.5 : 1.0);
                else Pending[F][R] += Right * ((Mut & StMutDoubleFlux) ? 0.5 : 1.0);
            }
            ++Stats.FaceEvals;
        };

        if (Mut & StMutReverseInPlace)
        {
            // MUTATION: in-place reverse Gauss-Seidel-like sweep (not the baseline scheme).
            for (int C = NumFaces - 1; C >= 0; --C)
            {
                const int R = (C + 1 == N) ? 0 : C + 1;
                const int LA = Level[C], LB = Level[R];
                int Mult = (LA == 0 && LB == 0) ? 0 : (LA == 0 ? LB : (LB == 0 ? LA : std::min(LA, LB)));
                if (Mult <= 0 || (Tick % Mult) != 0) continue;
                double FluxOut[4] = {0, 0, 0, 0};
                Flux(C, U, FluxOut);
                const double Dt = DtBase * Mult;
                for (int F = 0; F < Fields; ++F)
                {
                    const double D = FluxOut[F] * Dt;
                    if (Due(C)) U[F][C] -= D; else Pending[F][C] -= D;
                    if (Due(R)) U[F][R] += D; else Pending[F][R] += D;
                }
                ++Stats.FaceEvals;
            }
        }
        else if (Mut & StMutOrderReverse)
        {
            for (int C = NumFaces - 1; C >= 0; --C) ProcessFace(C);
        }
        else
        {
            for (int C = 0; C < NumFaces; ++C) ProcessFace(C);
        }
        if (bHadSync) ++Stats.SyncTicks;

        // Apply conservative deltas and cell-local sources for due cells in index order.
        for (int C = 0; C < N; ++C)
        {
            if (Due(C))
            {
                const double DtCell = DtBase * static_cast<double>(Level[C]);
                for (int F = 0; F < Fields; ++F)
                {
                    U[F][C] += DNow[F][C];
                    if (!(Mut & StMutDropPending)) U[F][C] += Pending[F][C];
                    Pending[F][C] = 0.0;
                }
                Source(C, DtCell, U);
                ++Stats.CellUpdates; ++Stats.ActiveCellTicks;
            }
            else if (Level[C] == 0)
            {
                ++Stats.SleepCellTicks;
            }
        }
        // Wake sleeping cells by physical pending-flux predicate (checked at tick end,
        // effective on the next base tick; latency <= 1 base tick).
        for (int C = 0; C < N; ++C)
        {
            if (Level[C] != 0) { WakeRequested[C] = 0; continue; }
            bool bWake = WakeRequested[C] != 0;
            WakeRequested[C] = 0;
            if (!bWake && !(Mut & StMutWakeNever)) bWake = Wake(C, Pending, U);
            if (bWake && !(Mut & StMutWakeNever))
            {
                const int Target = (Mut & StMutWakeWrongCell) ? ((C + 1) % N) : C;
                Level[Target] = 1;
                ++Stats.WakeEvents;
                ++Stats.LevelSwitches;
                WakeLatencies.push_back(0); // pending wake latency measured by caller if needed
            }
        }
    }

    // Data/RAM accounting helper for reports.
    uint64_t MemoryBytes() const
    {
        return (U[0].capacity() + Pending[0].capacity() + DNow[0].capacity()) * Fields * sizeof(double)
            + Level.capacity() * sizeof(int) + WakeRequested.capacity();
    }
};

struct TemporalClock
{
    double Remainder = 0.0;
    double DtBase = 0.0;
    long long Ticks = 0;
    long long LostTicks = 0;
    long long ClampEvents = 0;
    int MaxCatchupTicks = 1 << 30;
    uint32_t Mut = StMutNone;

    void Init(double InDtBase) { DtBase = InDtBase; Remainder = 0.0; Ticks = 0; LostTicks = 0; ClampEvents = 0; }
    // Converts a frame/wall interval into base ticks with bounded catch-up.
    int ConsumeFrame(double FrameSeconds)
    {
        if (FrameSeconds <= 0.0) return 0;
        const double Total = Remainder + FrameSeconds;
        long long Need = static_cast<long long>(std::floor(Total / DtBase + 1e-12));
        if (Need > MaxCatchupTicks)
        {
            LostTicks += Need - MaxCatchupTicks;
            ++ClampEvents;
            Need = MaxCatchupTicks;
        }
        Remainder = Total - static_cast<double>(Need) * DtBase;
        if (Mut & StMutDropRemainder) Remainder = 0.0;
        Ticks += Need;
        return static_cast<int>(Need);
    }
    double SimulatedSeconds() const { return static_cast<double>(Ticks) * DtBase + Remainder; }
    double ConsumedRemainder() const { return Remainder; }
};
}
