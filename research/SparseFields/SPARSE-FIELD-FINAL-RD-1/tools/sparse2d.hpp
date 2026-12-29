// SPARSE-FIELD-FINAL-RD-1: 2-D sparse tiled finite-volume field prototype
// (compact BxB blocks, occupancy, direct neighbor halo lookup, sleeping/coarse
// block levels with pending conservative deltas) and dense SoA reference.
// Offline SYNTHETIC_REFERENCE; not production code.
#pragma once
#include "common.hpp"
#include <array>
#include <cmath>
#include <vector>

namespace SparseRD
{
struct FieldParams
{
    int Nx = 64, Ny = 64, B = 8;
    double Dx = 0.01, Thickness = 1.0;
    double Rho = 1000.0, Cp = 1000.0, K = 100.0;
    bool bPhase = false;
    double Tm = 273.15, Latent = 350016.0, CpSolid = 2090.0, CpLiquid = 4217.0;
    bool bChem = false;
    double ChemDiffusion = 0.0, ChemRate = 0.0, ChemHeat = 0.0, ChemMinTempK = 0.0;
    double WakeEnergyJ = 1e-3;
    int MaxBlocks = 1 << 20; // memory cap in blocks
};

enum SparseMutation : uint32_t
{
    SpMutNone = 0,
    SpMutDropBoundaryFace = 1u << 0,
    SpMutWrongFluxSign = 1u << 1,
    SpMutSkipPending = 1u << 2,
    SpMutWrongCoeff = 1u << 3,
    SpMutNegativeSpecies = 1u << 4
};

class SparseField2D
{
public:
    uint32_t Mut = SpMutNone;
    struct Block
    {
        int Id = -1;
        bool Present = false;
        int Level = 1; // 0 sleep, 1/2/4/8 integer step multiplier
        int Generation = 1;
        std::vector<double> U0, U1, P0, P1, D0, D1;
        bool Empty() const { return U0.empty(); }
    };
    FieldParams P;
    int Nx = 0, Ny = 0, B = 8, Bx = 0, By = 0, Fields = 1;
    std::vector<Block> Blocks;
    std::vector<double> KField; // optional [y*Nx+x], empty -> P.K
    long long Tick = 0;
    double ExternalJ = 0.0, ChemHeatJ = 0.0, RemovedJ = 0.0;
    long long FaceFluxes = 0, CellUpdates = 0, CrossLevelFaces = 0, WakeEvents = 0;
    long long ExternalEvents = 0, HaloBytes = 0, Snapshots = 0, AllocCalls = 0, AllocBytes = 0;
    long long FallbackTransitions = 0, RefineEvents = 0, CoarsenEvents = 0, RejectedAllocs = 0;
    double PairResidualMax = 0.0;

    int BlockIndex(int Bxi, int Byi) const { return Byi * Bx + Bxi; }
    int CellBlock(int X, int Y) const { return BlockIndex(X / B, Y / B); }
    int LocalIndex(int X, int Y) const { return (Y % B) * B + (X % B); }
    double CellVolume() const { return P.Dx * P.Dx * P.Thickness; }
    double CellMass() const { return P.Rho * CellVolume(); }

    void Init(const FieldParams& InP)
    {
        P = InP; Nx = P.Nx; Ny = P.Ny; B = P.B; Bx = (Nx + B - 1) / B; By = (Ny + B - 1) / B;
        Fields = P.bChem ? 2 : 1;
        Blocks.assign(Bx * By, Block{});
        for (int I = 0; I < Bx * By; ++I)
        {
            Blocks[I].Id = I; Blocks[I].Present = false; Blocks[I].Level = 1; Blocks[I].Generation = 1;
        }
        KField.clear(); Tick = 0; ExternalJ = ChemHeatJ = RemovedJ = 0.0;
        FaceFluxes = CellUpdates = CrossLevelFaces = WakeEvents = ExternalEvents = HaloBytes = 0;
        Snapshots = AllocCalls = AllocBytes = FallbackTransitions = RefineEvents = CoarsenEvents = RejectedAllocs = 0;
        PairResidualMax = 0.0;
    }

    bool AllocBlock(int Bxi, int Byi)
    {
        const int Id = BlockIndex(Bxi, Byi);
        if (Id < 0 || Id >= static_cast<int>(Blocks.size())) return false;
        Block& Bl = Blocks[Id];
        if (Bl.Present) return true;
        if (CountPresent() >= P.MaxBlocks) { ++RejectedAllocs; return false; }
        Bl.Present = true; Bl.Level = 1; Bl.Generation++;
        Bl.U0.assign(B * B, 0.0); Bl.D0.assign(B * B, 0.0); Bl.P0.assign(B * B, 0.0);
        if (Fields > 1) { Bl.U1.assign(B * B, 0.0); Bl.D1.assign(B * B, 0.0); Bl.P1.assign(B * B, 0.0); }
        ++AllocCalls; AllocBytes += sizeof(double) * (Fields * 4 + 1) * B * B + sizeof(Block);
        return true;
    }
    int CountPresent() const
    {
        int C = 0; for (const Block& Bl : Blocks) if (Bl.Present) ++C; return C;
    }
    int CountActiveBlocks() const
    {
        int C = 0; for (const Block& Bl : Blocks) if (Bl.Present && Bl.Level > 0) ++C; return C;
    }
    Block* GetBlock(int X, int Y)
    {
        if (X < 0 || Y < 0 || X >= Nx || Y >= Ny) return nullptr;
        Block& Bl = Blocks[CellBlock(X, Y)];
        return Bl.Present ? &Bl : nullptr;
    }
    const Block* GetBlock(int X, int Y) const
    {
        if (X < 0 || Y < 0 || X >= Nx || Y >= Ny) return nullptr;
        const Block& Bl = Blocks[CellBlock(X, Y)];
        return Bl.Present ? &Bl : nullptr;
    }
    double GetU0(int X, int Y) const
    {
        const Block* Bl = GetBlock(X, Y); return Bl ? Bl->U0[LocalIndex(X, Y)] : 0.0;
    }
    double GetU1(int X, int Y) const
    {
        const Block* Bl = GetBlock(X, Y); return (Bl && Fields > 1) ? Bl->U1[LocalIndex(X, Y)] : 0.0;
    }
    double GetK(int X, int Y) const
    {
        if (!KField.empty()) return KField[static_cast<size_t>(Y) * Nx + X];
        return P.K;
    }
    double OptCp(double T) const
    {
        if (!P.bPhase) return P.Cp;
        return T <= P.Tm ? P.CpSolid : P.CpLiquid;
    }
    double SpecificEnthalpy(double T) const
    {
        if (!P.bPhase) return P.Cp * T;
        const double Hm = P.CpSolid * P.Tm;
        if (T <= P.Tm) return P.CpSolid * T;
        return Hm + P.Latent + P.CpLiquid * (T - P.Tm);
    }
    double HFromT(double T) const { return CellMass() * SpecificEnthalpy(T); }
    double TempFromH(double H) const
    {
        const double Mass = CellMass();
        if (!P.bPhase) return H / (Mass * P.Cp);
        const double h = H / Mass, Hm = P.CpSolid * P.Tm;
        if (h <= Hm) return h / P.CpSolid;
        if (h < Hm + P.Latent) return P.Tm;
        return P.Tm + (h - Hm - P.Latent) / P.CpLiquid;
    }
    double LiquidFraction(double H) const
    {
        if (!P.bPhase) return 0.0;
        const double h = H / CellMass(), Hm = P.CpSolid * P.Tm;
        if (h <= Hm) return 0.0;
        if (h >= Hm + P.Latent) return 1.0;
        return (h - Hm) / P.Latent;
    }
    double TempAt(int X, int Y) const { return TempFromH(GetU0(X, Y)); }
    void SetUniformT(double T)
    {
        for (Block& Bl : Blocks) if (Bl.Present)
            for (int I = 0; I < B * B; ++I) Bl.U0[I] = HFromT(T);
    }
    void SetCellT(int X, int Y, double T)
    {
        Block* Bl = GetBlock(X, Y); if (!Bl) return;
        Bl->U0[LocalIndex(X, Y)] = HFromT(T);
    }
    void SetCellLevel(int X, int Y, int L)
    {
        Block* Bl = GetBlock(X, Y); if (Bl) Bl->Level = L;
    }
    void SetAllLevels(int L) { for (Block& Bl : Blocks) if (Bl.Present) Bl.Level = L; }
    void InjectEnergy(int X, int Y, double J)
    {
        if (X < 0) X = 0; if (X >= Nx) X = Nx - 1; if (Y < 0) Y = 0; if (Y >= Ny) Y = Ny - 1;
        if (!GetBlock(X, Y) && !AllocBlock(X / B, Y / B)) return;
        Block* Bl = GetBlock(X, Y); if (!Bl) return;
        if (Bl->Level == 0) { Bl->Level = 1; ++WakeEvents; }
        Bl->U0[LocalIndex(X, Y)] += J; ExternalJ += J; ++ExternalEvents;
    }
    void InjectSpecies(int X, int Y, double Amount)
    {
        if (Fields < 2) return;
        Block* Bl = GetBlock(X, Y); if (!Bl) return;
        if (Bl->Level == 0) { Bl->Level = 1; ++WakeEvents; }
        Bl->U1[LocalIndex(X, Y)] += Amount;
    }
    void SetCellSpecies(int X, int Y, double Amount)
    {
        if (Fields < 2) return;
        Block* Bl = GetBlock(X, Y); if (Bl) Bl->U1[LocalIndex(X, Y)] = Amount;
    }

    // Conservative face processing for one face; ownership caller ensures once.
    void ProcessFace(int Xa, int Ya, int Xb, int Yb, double dtBase)
    {
        Block* BA = GetBlock(Xa, Ya); Block* BB = GetBlock(Xb, Yb);
        if (!BA && !BB) return;
        if (!BA || !BB) return; // absent block = insulated/no material (no flux)
        if ((Mut & SpMutDropBoundaryFace) && CellBlock(Xa, Ya) != CellBlock(Xb, Yb)) return;
        const int La = BA->Level, Lb = BB->Level;
        if (La == 0 && Lb == 0) return;
        const int Mult = (La == 0) ? Lb : (Lb == 0 ? La : std::min(La, Lb));
        if (Mult <= 0 || (Tick % Mult) != 0) return;
        const int Ia = LocalIndex(Xa, Ya), Ib = LocalIndex(Xb, Yb);
        const double Ta = TempFromH(BA->U0[Ia]), Tb = TempFromH(BB->U0[Ib]);
        const double Ka = GetK(Xa, Ya), Kb = GetK(Xb, Yb);
        const double Kf = (Mut & SpMutWrongCoeff) ? P.K : ((Ka + Kb > 0.0) ? 2.0 * Ka * Kb / (Ka + Kb) : 0.0);
        const double Dt = dtBase * static_cast<double>(Mult);
        const bool DueA = La > 0 && (Tick % La) == 0, DueB = Lb > 0 && (Tick % Lb) == 0;
        const bool Cross = La != Lb;
        if (Cross) { ++CrossLevelFaces; HaloBytes += 2 * Fields * 8; }
        ++FaceFluxes;
        // Field 0: thermal energy (H loses when hotter than neighbor).
        const double FluxH = Kf * P.Thickness * (Ta - Tb);
        double DH = FluxH * Dt;
        if (Mut & SpMutWrongFluxSign) DH = -DH;
        if (DueA) BA->D0[Ia] -= DH; else if (!(Mut & SpMutSkipPending)) BA->P0[Ia] -= DH;
        if (DueB) BB->D0[Ib] += DH; else if (!(Mut & SpMutSkipPending)) BB->P0[Ib] += DH;
        if (!(Mut & SpMutSkipPending))
            PairResidualMax = std::max(PairResidualMax, std::fabs(((DueA ? -DH : 0.0)) + ((DueB ? DH : 0.0)) +
                ((!DueA ? -DH : 0.0)) + ((!DueB ? DH : 0.0))));
        if (Fields > 1 && P.ChemDiffusion > 0.0)
        {
            const double Ca = BA->U1[Ia], Cb = BB->U1[Ib];
            const double Vol = CellVolume();
            const double FluxC = P.ChemDiffusion * P.Thickness * (Ca - Cb) / Vol;
            const double DC = FluxC * Dt;
            if (DueA) BA->D1[Ia] -= DC; else BA->P1[Ia] -= DC;
            if (DueB) BB->D1[Ib] += DC; else BB->P1[Ib] += DC;
        }
    }

    template <class SourceFn>
    void StepTick(double DtBase, SourceFn&& Source)
    {
        ++Tick;
        if (CountActiveBlocks() == 0) return;
        // Zero DNow only for present due blocks.
        for (Block& Bl : Blocks)
        {
            if (!Bl.Present || Bl.Level == 0 || (Tick % Bl.Level) != 0) continue;
            std::fill(Bl.D0.begin(), Bl.D0.end(), 0.0);
            if (Fields > 1) std::fill(Bl.D1.begin(), Bl.D1.end(), 0.0);
        }
        // Face loops owned by present blocks: right/up faces from each present cell.
        for (Block& Bl : Blocks)
        {
            if (!Bl.Present) continue;
            const int Bxi = Bl.Id % Bx, Byi = Bl.Id / Bx;
            for (int Ly = 0; Ly < B; ++Ly) for (int Lx = 0; Lx < B; ++Lx)
            {
                const int X = Bxi * B + Lx, Y = Byi * B + Ly;
                if (X >= Nx || Y >= Ny) continue;
                if (X + 1 < Nx && Blocks[CellBlock(X + 1, Y)].Present) ProcessFace(X, Y, X + 1, Y, DtBase);
                if (Y + 1 < Ny && Blocks[CellBlock(X, Y + 1)].Present) ProcessFace(X, Y, X, Y + 1, DtBase);
            }
        }
        // Apply to due cells, then local chemical source.
        for (Block& Bl : Blocks)
        {
            if (!Bl.Present || Bl.Level == 0 || (Tick % Bl.Level) != 0) continue;
            const double DtCell = DtBase * static_cast<double>(Bl.Level);
            const int Bxi = Bl.Id % Bx, Byi = Bl.Id / Bx;
            for (int Ly = 0; Ly < B; ++Ly) for (int Lx = 0; Lx < B; ++Lx)
            {
                const int X = Bxi * B + Lx, Y = Byi * B + Ly;
                if (X >= Nx || Y >= Ny) continue;
                const int I = LocalIndex(X, Y);
                Bl.U0[I] += Bl.D0[I] + Bl.P0[I]; Bl.P0[I] = 0.0;
                if (Fields > 1)
                {
                    Bl.U1[I] += Bl.D1[I] + Bl.P1[I]; Bl.P1[I] = 0.0;
                }
                Source(X, Y, DtCell, *this);
                if (Fields > 1 && P.ChemRate > 0.0 && P.ChemHeat != 0.0)
                {
                    const double TC = TempFromH(Bl.U0[I]);
                    if (TC >= P.ChemMinTempK && Bl.U1[I] > 0.0)
                    {
                        const double Decay = Bl.U1[I] * (1.0 - std::exp(-P.ChemRate * DtCell));
                        const double Clamped = std::max(0.0, std::min(Bl.U1[I], Decay));
                        Bl.U1[I] -= (Mut & SpMutNegativeSpecies) ? (2.0 * Clamped) : Clamped;
                        const double Heat = Clamped * P.ChemHeat;
                        Bl.U0[I] += Heat; ChemHeatJ += Heat;
                    }
                }
                ++CellUpdates;
            }
        }
        // Physical wake for sleeping blocks with pending flux above threshold.
        for (Block& Bl : Blocks)
        {
            if (!Bl.Present || Bl.Level != 0) continue;
            double MaxP = 0.0;
            for (double V : Bl.P0) MaxP = std::max(MaxP, std::fabs(V));
            for (double V : Bl.P1) MaxP = std::max(MaxP, std::fabs(V));
            if (MaxP > P.WakeEnergyJ)
            {
                Bl.Level = 1; ++WakeEvents;
            }
        }
    }

    double SumFieldWithPending(int F) const
    {
        double S = 0.0;
        for (const Block& Bl : Blocks) if (Bl.Present)
        {
            if (F == 0) { for (double V : Bl.U0) S += V; for (double V : Bl.P0) S += V; }
            else { for (double V : Bl.U1) S += V; for (double V : Bl.P1) S += V; }
        }
        return S;
    }
    double TotalEnergy() const
    {
        double S = SumFieldWithPending(0);
        if (Fields > 1) S += SumFieldWithPending(1) * P.ChemHeat;
        return S + RemovedJ;
    }
    double MaxTemp() const
    {
        double M = -1e300;
        for (const Block& Bl : Blocks) if (Bl.Present) for (int I = 0; I < B * B; ++I) M = std::max(M, TempFromH(Bl.U0[I]));
        return M;
    }
    double MinSpecies() const
    {
        if (Fields < 2) return 1e9;
        double M = 1e300;
        for (const Block& Bl : Blocks) if (Bl.Present) for (double V : Bl.U1) M = std::min(M, V);
        return M;
    }
    double LiquidMass() const
    {
        if (!P.bPhase) return 0.0;
        double S = 0.0;
        for (const Block& Bl : Blocks) if (Bl.Present) for (double V : Bl.U0) S += LiquidFraction(V) * CellMass();
        return S;
    }
    uint64_t MemoryBytes() const
    {
        uint64_t Bs = 0;
        for (const Block& Bl : Blocks)
        {
            Bs += sizeof(Bl);
            Bs += (Bl.U0.capacity() + Bl.U1.capacity() + Bl.P0.capacity() + Bl.P1.capacity()) * sizeof(double);
        }
        Bs += KField.capacity() * sizeof(double);
        return Bs;
    }
    uint64_t DenseEquivalentBytes() const
    {
        return static_cast<uint64_t>(Nx) * Ny * Fields * 4 * sizeof(double);
    }
    StateHash HashState() const
    {
        StateHash H; H.MixInt(Tick);
        H.MixDouble(ExternalJ); H.MixDouble(ChemHeatJ); H.MixDouble(RemovedJ);
        for (const Block& Bl : Blocks)
        {
            H.MixInt(Bl.Present ? 1 : 0); H.MixInt(Bl.Level); H.MixInt(Bl.Generation);
            if (!Bl.Present) continue;
            H.MixVec(Bl.U0); H.MixVec(Bl.P0);
            if (Fields > 1) { H.MixVec(Bl.U1); H.MixVec(Bl.P1); }
        }
        return H;
    }
    bool HasNonFinite() const
    {
        for (const Block& Bl : Blocks) if (Bl.Present)
        {
            for (double V : Bl.U0) if (!IsFinite(V)) return true;
            for (double V : Bl.P0) if (!IsFinite(V)) return true;
            if (Fields > 1) { for (double V : Bl.U1) if (!IsFinite(V)) return true; for (double V : Bl.P1) if (!IsFinite(V)) return true; }
        }
        return false;
    }
};

// Dense SoA baseline over the full Nx*Ny domain (same flux/source operators).
class DenseField2D
{
public:
    FieldParams P;
    int Nx = 0, Ny = 0, Fields = 1;
    std::vector<double> U0, U1, KField;
    long long Tick = 0, FaceFluxes = 0, CellUpdates = 0;
    double ExternalJ = 0.0, ChemHeatJ = 0.0, RemovedJ = 0.0;
    double CellVolume() const { return P.Dx * P.Dx * P.Thickness; }
    double CellMass() const { return P.Rho * CellVolume(); }
    void Init(const FieldParams& InP)
    {
        P = InP; Nx = P.Nx; Ny = P.Ny; Fields = P.bChem ? 2 : 1;
        U0.assign(static_cast<size_t>(Nx) * Ny, 0.0); U1.assign(U0.size(), 0.0);
        KField.clear(); Tick = 0; FaceFluxes = CellUpdates = 0;
        ExternalJ = ChemHeatJ = RemovedJ = 0.0;
    }
    int Idx(int X, int Y) const { return Y * Nx + X; }
    double GetK(int X, int Y) const { return KField.empty() ? P.K : KField[Idx(X, Y)]; }
    double SpecificEnthalpy(double T) const
    {
        if (!P.bPhase) return P.Cp * T;
        const double Hm = P.CpSolid * P.Tm;
        if (T <= P.Tm) return P.CpSolid * T;
        return Hm + P.Latent + P.CpLiquid * (T - P.Tm);
    }
    double HFromT(double T) const { return CellMass() * SpecificEnthalpy(T); }
    double TempFromH(double H) const
    {
        if (!P.bPhase) return H / (CellMass() * P.Cp);
        const double h = H / CellMass(), Hm = P.CpSolid * P.Tm;
        if (h <= Hm) return h / P.CpSolid;
        if (h < Hm + P.Latent) return P.Tm;
        return P.Tm + (h - Hm - P.Latent) / P.CpLiquid;
    }
    double TempAt(int X, int Y) const { return TempFromH(U0[Idx(X, Y)]); }
    void SetUniformT(double T) { for (double& V : U0) V = HFromT(T); }
    void SetCellT(int X, int Y, double T) { U0[Idx(X, Y)] = HFromT(T); }
    void InjectEnergy(int X, int Y, double J) { U0[Idx(X, Y)] += J; ExternalJ += J; }
    void InjectSpecies(int X, int Y, double A) { U1[Idx(X, Y)] += A; }
    template <class SourceFn>
    void StepTick(double DtBase, SourceFn&& Source)
    {
        ++Tick;
        const size_t N = U0.size();
        std::vector<double> D0(N, 0.0), D1(N, 0.0);
        auto Face = [&](int Xa, int Ya, int Xb, int Yb)
        {
            const int A = Idx(Xa, Ya), B = Idx(Xb, Yb);
            const double Ta = TempFromH(U0[A]), Tb = TempFromH(U0[B]);
            const double Ka = GetK(Xa, Ya), Kb = GetK(Xb, Yb);
            const double Kf = (Ka + Kb > 0.0) ? 2.0 * Ka * Kb / (Ka + Kb) : 0.0;
            const double DH = Kf * P.Thickness * (Ta - Tb) * DtBase;
            D0[A] -= DH; D0[B] += DH; ++FaceFluxes;
            if (Fields > 1 && P.ChemDiffusion > 0.0)
            {
                const double DC = P.ChemDiffusion * P.Thickness * (U1[A] - U1[B]) / CellVolume() * DtBase;
                D1[A] -= DC; D1[B] += DC;
            }
        };
        for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X)
        {
            if (X + 1 < Nx) Face(X, Y, X + 1, Y);
            if (Y + 1 < Ny) Face(X, Y, X, Y + 1);
        }
        for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X)
        {
            const int I = Idx(X, Y);
            U0[I] += D0[I];
            if (Fields > 1) U1[I] += D1[I];
            Source(X, Y, DtBase, *this);
            if (Fields > 1 && P.ChemRate > 0.0 && P.ChemHeat != 0.0)
            {
                const double TC = TempFromH(U0[I]);
                if (TC >= P.ChemMinTempK && U1[I] > 0.0)
                {
                    const double Decay = U1[I] * (1.0 - std::exp(-P.ChemRate * DtBase));
                    const double Clamped = std::max(0.0, std::min(U1[I], Decay));
                    U1[I] -= Clamped;
                    const double Heat = Clamped * P.ChemHeat;
                    U0[I] += Heat; ChemHeatJ += Heat;
                }
            }
            ++CellUpdates;
        }
    }
    double SumField(int F) const { double S = 0; if (F == 0) { for (double V : U0) S += V; } else { for (double V : U1) S += V; } return S; }
    double TotalEnergy() const { double S = SumField(0); if (Fields > 1) S += SumField(1) * P.ChemHeat; return S + RemovedJ; }
    double MaxTemp() const { double M = -1e300; for (double V : U0) M = std::max(M, TempFromH(V)); return M; }
    double MinSpecies() const { double M = 1e300; if (Fields > 1) for (double V : U1) M = std::min(M, V); return M; }
    double LiquidMass() const
    {
        if (!P.bPhase) return 0.0;
        double S = 0; const double Hm = P.CpSolid * P.Tm, Mass = CellMass();
        for (double H : U0) { const double h = H / Mass; double lf = h <= Hm ? 0 : (h >= Hm + P.Latent ? 1 : (h - Hm) / P.Latent); S += lf * Mass; }
        return S;
    }
    uint64_t MemoryBytes() const { return (U0.capacity() + U1.capacity() + KField.capacity()) * sizeof(double) + sizeof(*this); }
    uint64_t DenseEquivalentBytes() const { return static_cast<uint64_t>(Nx) * Ny * Fields * sizeof(double); }
    double L2ErrorVs(const std::vector<double>& RefT) const
    {
        double S = 0; for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X) { double D = TempAt(X, Y) - RefT[Idx(X, Y)]; S += D * D; }
        return std::sqrt(S / std::max(1, Nx * Ny));
    }
    double MaxErrorVs(const std::vector<double>& RefT) const
    {
        double M = 0; for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X) M = std::max(M, std::fabs(TempAt(X, Y) - RefT[Idx(X, Y)]));
        return M;
    }
    std::vector<double> Temperatures() const
    {
        std::vector<double> R(U0.size()); for (size_t I = 0; I < U0.size(); ++I) R[I] = TempFromH(U0[I]); return R;
    }
    StateHash HashState() const { StateHash H; H.MixInt(Tick); H.MixVec(U0); H.MixVec(U1); H.MixDouble(ExternalJ); H.MixDouble(ChemHeatJ); return H; }
    bool HasNonFinite() const { for (double V : U0) if (!IsFinite(V)) return true; for (double V : U1) if (!IsFinite(V)) return true; return false; }
};
}
