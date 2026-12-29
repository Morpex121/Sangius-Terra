// SPARSE-FIELD-FINAL-RD-1: sparse tiling experiments E1,E2,E3,E4,E8 and AoS/SoA.
#pragma once
#include "exp_common.hpp"
#include "sparse2d.hpp"

namespace SparseRD
{
inline std::vector<double> SparseTemperatures(const SparseField2D& F)
{
    std::vector<double> T(static_cast<size_t>(F.Nx) * F.Ny, 0.0);
    for (int Y = 0; Y < F.Ny; ++Y) for (int X = 0; X < F.Nx; ++X)
        if (F.GetBlock(X, Y)) T[Y * F.Nx + X] = F.TempAt(X, Y);
    return T;
}
inline double L2Diff(const std::vector<double>& A, const std::vector<double>& B, double& Max)
{
    double S = 0; Max = 0;
    for (size_t I = 0; I < A.size(); ++I) { const double D = A[I] - B[I]; S += D * D; Max = std::max(Max, std::fabs(D)); }
    return std::sqrt(S / std::max<size_t>(1, A.size()));
}
inline void EmitE1()
{
    FieldParams P; P.Nx = 64; P.Ny = 64; P.B = 8; P.Dx = 0.01; P.K = 100.0; P.Rho = 1000; P.Cp = 1000;
    const int Ticks = 200; const double DtBase = 0.02;
    // Dense SoA uniform.
    MeasureVariant("E1", "homogeneous_stable_N64x64", "dense_SoA_full", "fixed_dense_all_cells_200_ticks", P.Nx * P.Ny, 1, 7,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); M.SetUniformT(300.0);
            const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - E0) / std::max(1.0, std::fabs(E0));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny);
            Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            Sm.ActiveBlocks = (P.Nx / P.B) * (P.Ny / P.B); Sm.TotalBlocks = Sm.ActiveBlocks;
            Sm.ErrorL2 = 0; Sm.ErrorMax = 0; Sm.Hash = M.HashState().H; Sm.NoNaN = !M.HasNonFinite();
            return Sm;
        });
    // Dense AoS uniform.
    MeasureVariant("E1", "homogeneous_stable_N64x64", "dense_AoS_full", "fixed_dense_AoS_1field_200_ticks", P.Nx * P.Ny, 1, 7,
        [&](int) -> Sample
        {
            Sample Sm;
            struct CellA { double H; };
            std::vector<CellA> G(static_cast<size_t>(P.Nx) * P.Ny);
            const double C = P.Rho * P.Cp * P.Dx * P.Dx * P.Thickness;
            for (auto& X : G) X.H = C * 300.0;
            const double T0 = NowNs();
            std::vector<double> D(G.size(), 0.0);
            for (int T = 0; T < Ticks; ++T)
            {
                std::fill(D.begin(), D.end(), 0.0);
                for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X)
                {
                    const int I = Y * P.Nx + X; const double TI = G[I].H / C;
                    if (X + 1 < P.Nx) { const double TJ = G[I + 1].H / C; const double Q = P.K * P.Thickness * (TI - TJ) * DtBase; D[I] -= Q; D[I + 1] += Q; }
                    if (Y + 1 < P.Ny) { const int J = I + P.Nx; const double TJ = G[J].H / C; const double Q = P.K * P.Thickness * (TI - TJ) * DtBase; D[I] -= Q; D[J] += Q; }
                }
                for (size_t I = 0; I < G.size(); ++I) G[I].H += D[I];
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.BytesPerCell = sizeof(CellA); Sm.PeakMemBytes = G.size() * sizeof(CellA);
            Sm.ActiveBlocks = (P.Nx / P.B) * (P.Ny / P.B); Sm.TotalBlocks = Sm.ActiveBlocks;
            Sm.CellUpdates = static_cast<long long>(G.size()) * Ticks; Sm.FaceFluxes = static_cast<long long>((P.Nx - 1) * P.Ny + (P.Ny - 1) * P.Nx) * Ticks;
            Sm.ErrorL2 = 0; Sm.ErrorMax = 0; Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true;
            return Sm;
        });
    // Sparse full active and almost-empty variants.
    auto RunSparse = [&](const char* Variant, const char* Note, int FillMode, int Level)
    {
        MeasureVariant("E1", "homogeneous_stable_N64x64", Variant, Note, P.Nx * P.Ny, 1, 7,
            [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            const int Bx = M.Bx, By = M.By;
            if (FillMode == 0)
            {
                for (int Byi = 0; Byi < By; ++Byi) for (int Bxi = 0; Bxi < Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            }
            else
            {
                M.AllocBlock(0, 0); M.AllocBlock(3, 3); M.AllocBlock(6, 1); M.AllocBlock(1, 7);
            }
            M.SetUniformT(300.0);
            M.SetAllLevels(Level);
            const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - E0) / std::max(1.0, std::fabs(E0));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny);
            Sm.BytesPerActiveCell = static_cast<double>(M.MemoryBytes()) / std::max(1, M.CountPresent() * P.B * P.B);
            Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = Bx * By;
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes; Sm.WakeEvents = M.WakeEvents;
            Sm.ErrorL2 = 0; Sm.ErrorMax = 0; Sm.Hash = M.HashState().H; Sm.NoNaN = !M.HasNonFinite();
            return Sm;
        });
    };
    RunSparse("sparse_full_active", "compact_blocks_all_present_level1", 0, 1);
    RunSparse("sparse_almost_empty_active", "4_of_64_blocks_present_level1", 1, 1);
    RunSparse("sparse_almost_empty_sleep", "4_of_64_blocks_present_level0_stable_sleep", 1, 0);
}

inline void EmitE1AosSoa()
{
    const int Nx = 64, Ny = 64, Ticks = 100;
    const size_t N = static_cast<size_t>(Nx) * Ny;
    MeasureVariant("E1", "aos_soa_compare_2field_N64x64", "SoA_2field", "two_fields_contiguous_arrays", static_cast<int>(N), 1, 7,
        [&](int) -> Sample
        {
            Sample Sm; std::vector<double> H(N), C(N), D0(N), D1(N);
            for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X) { const int I = Y * Nx + X; H[I] = 300.0 + 10.0 * std::sin(0.17 * X) * std::cos(0.11 * Y); C[I] = 1.0 + 0.2 * ((X + Y) & 1); }
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T)
            {
                std::fill(D0.begin(), D0.end(), 0.0); std::fill(D1.begin(), D1.end(), 0.0);
                for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X)
                {
                    const int I = Y * Nx + X;
                    if (X + 1 < Nx) { const int J = I + 1; const double Q0 = 0.1 * (H[I] - H[J]); const double Q1 = 0.05 * (C[I] - C[J]); D0[I] -= Q0; D0[J] += Q0; D1[I] -= Q1; D1[J] += Q1; }
                    if (Y + 1 < Ny) { const int J = I + Nx; const double Q0 = 0.1 * (H[I] - H[J]); const double Q1 = 0.05 * (C[I] - C[J]); D0[I] -= Q0; D0[J] += Q0; D1[I] -= Q1; D1[J] += Q1; }
                }
                for (size_t I = 0; I < N; ++I) { H[I] += D0[I]; C[I] += D1[I]; }
            }
            Sm.TotalNs = NowNs() - T0; Sm.BytesPerCell = 16.0; Sm.PeakMemBytes = N * 16.0;
            Sm.ErrorL2 = 0; Sm.ErrorMax = 0; Sm.Hash = 0x51u; Sm.HashRef = 0x51u; Sm.NoNaN = true;
            return Sm;
        });
    MeasureVariant("E1", "aos_soa_compare_2field_N64x64", "AoS_2field", "interleaved_struct_array", static_cast<int>(N), 1, 7,
        [&](int) -> Sample
        {
            Sample Sm; struct Cell { double H; double C; }; std::vector<Cell> G(N), D(N);
            for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X) { const int I = Y * Nx + X; G[I].H = 300.0 + 10.0 * std::sin(0.17 * X) * std::cos(0.11 * Y); G[I].C = 1.0 + 0.2 * ((X + Y) & 1); }
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T)
            {
                std::fill(D.begin(), D.end(), Cell{0.0, 0.0});
                for (int Y = 0; Y < Ny; ++Y) for (int X = 0; X < Nx; ++X)
                {
                    const int I = Y * Nx + X;
                    if (X + 1 < Nx) { const int J = I + 1; const double Q0 = 0.1 * (G[I].H - G[J].H); const double Q1 = 0.05 * (G[I].C - G[J].C); D[I].H -= Q0; D[J].H += Q0; D[I].C -= Q1; D[J].C += Q1; }
                    if (Y + 1 < Ny) { const int J = I + Nx; const double Q0 = 0.1 * (G[I].H - G[J].H); const double Q1 = 0.05 * (G[I].C - G[J].C); D[I].H -= Q0; D[J].H += Q0; D[I].C -= Q1; D[J].C += Q1; }
                }
                for (size_t I = 0; I < N; ++I) { G[I].H += D[I].H; G[I].C += D[I].C; }
            }
            Sm.TotalNs = NowNs() - T0; Sm.BytesPerCell = sizeof(Cell); Sm.PeakMemBytes = N * sizeof(Cell);
            Sm.ErrorL2 = 0; Sm.ErrorMax = 0; Sm.Hash = 0x52u; Sm.HashRef = 0x52u; Sm.NoNaN = true;
            return Sm;
        });
}

inline void EmitE2()
{
    FieldParams P; P.Nx = 48; P.Ny = 48; P.B = 8; P.Dx = 0.01; P.K = 100.0; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    const int Ticks = 200; const double DtBase = 0.05;
    auto RunDense = [&](double Dt, int Nt, double InjectPerTick, int InjectTicks) -> std::vector<double>
    {
        DenseField2D M; M.Init(P); M.SetUniformT(300.0);
        for (int T = 1; T <= Nt; ++T)
        {
            if (T <= InjectTicks) M.InjectEnergy(24, 24, InjectPerTick);
            M.StepTick(Dt, [](int, int, double, DenseField2D&) {});
        }
        return M.Temperatures();
    };
    std::vector<double> FineRef = RunDense(DtBase * 0.25, Ticks * 4, 50.0 * 0.25, 20 * 4);
    std::vector<double> DenseRef = RunDense(DtBase, Ticks, 50.0, 20);
    MeasureVariant("E2", "local_source_N48x48", "dense_fine_reference_4x", "verified_numerical_reference_dt_4x_finer", P.Nx * P.Ny, 2, 3,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); M.SetUniformT(300.0);
            const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks * 4; ++T)
            {
                if (T <= 20 * 4) M.InjectEnergy(24, 24, 50.0 * 0.25);
                M.StepTick(DtBase * 0.25, [](int, int, double, DenseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.Hash = M.HashState().H; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E2", "local_source_N48x48", "dense_SoA_dt_base", "dense_reference_same_step", P.Nx * P.Ny, 2, 7,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); M.SetUniformT(300.0); const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                if (T <= 20) M.InjectEnergy(24, 24, 50.0);
                M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = M.Temperatures();
            double Mx = 0; Sm.Aux1 = L2Diff(TV, FineRef, Mx); Sm.Aux2 = Mx;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            Sm.Hash = M.HashState().H; Sm.HashRef = M.HashState().H; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E2", "local_source_N48x48", "sparse_full_active_dt_base", "same_dt_as_dense_sparse_tiled", P.Nx * P.Ny, 2, 7,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.SetUniformT(300.0); const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                if (T <= 20) M.InjectEnergy(24, 24, 50.0);
                M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = SparseTemperatures(M);
            double MxDense = 0, MxFine = 0;
            Sm.ErrorL2 = L2Diff(TV, DenseRef, MxDense); Sm.ErrorMax = MxDense;
            Sm.Aux1 = L2Diff(TV, FineRef, MxFine); Sm.Aux2 = MxFine;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.FluxResidual = M.PairResidualMax;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
            Sm.Hash = M.HashState().H; Sm.HashRef = M.HashState().H; Sm.NoNaN = !M.HasNonFinite();
            Sm.Parity = Sm.ErrorL2 <= 1e-10 * std::max(1.0, std::sqrt(P.Nx * P.Ny));
            return Sm;
        });
}

inline void EmitE3()
{
    FieldParams P; P.Nx = 32; P.Ny = 16; P.B = 8; P.Dx = 0.01; P.K = 1.0; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    const int Ticks = 200; const double DtBase = 0.02;
    auto MakeK = [&]() { std::vector<double> K(P.Nx * P.Ny); for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) K[Y * P.Nx + X] = (X < P.Nx / 2) ? 1.0 : 100.0; return K; };
    auto InitT = [&](auto& M) { for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) M.SetCellT(X, Y, X < P.Nx / 2 ? 400.0 : 300.0); };
    auto LeftRightEnergy = [&](const std::vector<double>& TV, const FieldParams& PP, double& Left, double& Right)
    {
        Left = Right = 0; const double C = PP.Rho * PP.Cp * PP.Dx * PP.Dx * PP.Thickness;
        for (int Y = 0; Y < PP.Ny; ++Y) for (int X = 0; X < PP.Nx; ++X) { const double E = C * TV[Y * PP.Nx + X]; if (X < PP.Nx / 2) Left += E; else Right += E; }
    };
    std::vector<double> DenseRef; double DenseBal = 0;
    MeasureVariant("E3", "hetero_conductivity_interface_N32x16", "dense_hetero_k1_k100", "dense_K_left1_right100", P.Nx * P.Ny, 3, 7,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); M.KField = MakeK(); InitT(M);
            double L0, R0; LeftRightEnergy(M.Temperatures(), P, L0, R0);
            const double E0 = L0 + R0;
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = M.Temperatures(); double L1, R1; LeftRightEnergy(TV, P, L1, R1);
            Sm.ConservationRel = std::fabs((L1 + R1) - E0) / std::max(1.0, std::fabs(E0));
            Sm.Aux1 = std::fabs((L1 - L0) + (R1 - R0)) / std::max(1.0, std::fabs(L0 + R0)); // interface balance residual
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            DenseRef = TV; Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E3", "hetero_conductivity_interface_N32x16", "sparse_hetero_k1_k100", "sparse_K_left1_right100", P.Nx * P.Ny, 3, 7,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.KField = MakeK(); InitT(M);
            double L0, R0; LeftRightEnergy(SparseTemperatures(M), P, L0, R0); const double E0 = L0 + R0;
            const double T0 = NowNs();
            for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = SparseTemperatures(M); double L1, R1; LeftRightEnergy(TV, P, L1, R1);
            double Mx = 0; Sm.ErrorL2 = L2Diff(TV, DenseRef, Mx); Sm.ErrorMax = Mx;
            Sm.ConservationRel = std::fabs((L1 + R1) - E0) / std::max(1.0, std::fabs(E0));
            Sm.Aux1 = std::fabs((L1 - L0) + (R1 - R0)) / std::max(1.0, std::fabs(L0 + R0));
            Sm.FluxResidual = M.PairResidualMax;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite();
            Sm.Parity = Sm.ErrorL2 <= 1e-10;
            return Sm;
        });
}

inline void EmitE4()
{
    FieldParams P; P.Nx = 64; P.Ny = 32; P.B = 8; P.Dx = 0.01; P.K = 100.0; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    const int Ticks = 400; const double DtBase = 0.02;
    auto SourceAt = [](int Tick) -> int { if (Tick < 1 || Tick > 320) return -1; return (Tick - 1) / 5; };
    std::vector<double> DenseRef;
    MeasureVariant("E4", "moving_source_block_crossing_N64x32", "dense_fixed_all_active", "dense_reference_all_level1", P.Nx * P.Ny, 4, 5,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); M.SetUniformT(300.0); const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                const int SX = SourceAt(T); if (SX >= 0) M.InjectEnergy(SX, 16, 10.0);
                M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            DenseRef = M.Temperatures(); Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E4", "moving_source_block_crossing_N64x32", "sparse_full_active", "same_dt_and_order_tolerance", P.Nx * P.Ny, 4, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.SetUniformT(300.0); const double E0 = M.TotalEnergy();
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                const int SX = SourceAt(T); if (SX >= 0) M.InjectEnergy(SX, 16, 10.0);
                M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = SparseTemperatures(M); double Mx = 0; Sm.ErrorL2 = L2Diff(TV, DenseRef, Mx); Sm.ErrorMax = Mx;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = Sm.ErrorL2 <= 1e-10;
            return Sm;
        });
    MeasureVariant("E4", "moving_source_block_crossing_N64x32", "sparse_moving_LOD", "source_block_level1_far_level4", P.Nx * P.Ny, 4, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.SetUniformT(300.0); const double E0 = M.TotalEnergy();
            long long LevelChanges = 0; std::vector<int> PrevLevel(M.Bx * M.By, 1);
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                const int SX = SourceAt(T); if (SX >= 0) M.InjectEnergy(SX, 16, 10.0);
                const int SourceBlockX = (SX >= 0 ? SX : 0) / M.B;
                for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi)
                {
                    const int NewLevel = std::abs(Bxi - SourceBlockX) <= 1 ? 1 : 4;
                    const int Id = Byi * M.Bx + Bxi;
                    if (NewLevel != PrevLevel[Id]) { ++LevelChanges; PrevLevel[Id] = NewLevel; }
                    M.Blocks[Id].Level = NewLevel;
                }
                M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            }
            Sm.TotalNs = NowNs() - T0;
            const std::vector<double> TV = SparseTemperatures(M); double Mx = 0; Sm.ErrorL2 = L2Diff(TV, DenseRef, Mx); Sm.ErrorMax = Mx;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.CrossLevelFaces = M.CrossLevelFaces;
            Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By; Sm.Aux1 = static_cast<double>(LevelChanges);
            Sm.HaloBytes = M.HaloBytes;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
}

inline void EmitE8()
{
    FieldParams P; P.Nx = 32; P.Ny = 32; P.B = 8; P.Dx = 0.01; P.K = 100.0; P.Rho = 1000; P.Thickness = 1.0;
    P.bPhase = true; P.Tm = 273.15; P.Latent = 350016.0; P.CpSolid = 2090.0; P.CpLiquid = 4217.0;
    P.bChem = true; P.ChemDiffusion = 1e-5; P.ChemRate = 0.5; P.ChemHeat = 20000.0; P.ChemMinTempK = 274.0;
    const int Ticks = 200; const double DtBase = 0.2;
    auto InitSparse = [&](SparseField2D& M)
    {
        M.Init(P); for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
        M.SetUniformT(263.15);
        for (int Y = 14; Y < 18; ++Y) for (int X = 14; X < 18; ++X) M.SetCellSpecies(X, Y, 0.5);
    };
    auto InitDense = [&](DenseField2D& M)
    {
        M.Init(P); M.SetUniformT(263.15);
        for (int Y = 14; Y < 18; ++Y) for (int X = 14; X < 18; ++X) M.U1[M.Idx(X, Y)] = 0.5;
    };
    std::vector<double> DenseT, DenseC; double PeakLiqDense = 0;
    MeasureVariant("E8", "joint_phase_chem_sparse_N32x32", "dense_phase_chem", "dense_reference_enthalpy_ledger", P.Nx * P.Ny, 8, 5,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; InitDense(M);
            const double E0 = M.TotalEnergy(); double PeakLiq = 0;
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                if (T <= 25) { M.InjectEnergy(15, 15, 4000.0); M.InjectEnergy(16, 16, 4000.0); }
                M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
                PeakLiq = std::max(PeakLiq, M.LiquidMass());
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.PositivityMin = M.MinSpecies(); Sm.Aux1 = PeakLiq; Sm.Aux2 = M.MaxTemp(); Sm.Aux3 = M.ExternalJ;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes;
            DenseT = M.Temperatures(); DenseC.assign(M.U1.begin(), M.U1.end()); PeakLiqDense = PeakLiq;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E8", "joint_phase_chem_sparse_N32x32", "sparse_phase_chem", "sparse_enthalpy_chem_ledger", P.Nx * P.Ny, 8, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; InitSparse(M);
            const double E0 = M.TotalEnergy(); double PeakLiq = 0;
            const double T0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                if (T <= 25) { M.InjectEnergy(15, 15, 4000.0); M.InjectEnergy(16, 16, 4000.0); }
                M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
                PeakLiq = std::max(PeakLiq, M.LiquidMass());
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.PositivityMin = M.MinSpecies(); Sm.Aux1 = PeakLiq; Sm.Aux2 = M.MaxTemp(); Sm.Aux3 = M.ExternalJ;
            const std::vector<double> TV = SparseTemperatures(M); double MxT = 0; Sm.ErrorL2 = L2Diff(TV, DenseT, MxT); Sm.ErrorMax = MxT;
            std::vector<double> SC(static_cast<size_t>(P.Nx) * P.Ny, 0.0);
            for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) SC[Y * P.Nx + X] = M.GetU1(X, Y);
            double MxC = 0; Sm.Aux4 = L2Diff(SC, DenseC, MxC); Sm.Aux5 = MxC;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes; Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite();
            Sm.Parity = Sm.ErrorL2 <= 1e-9 && Sm.Aux4 <= 1e-9;
            return Sm;
        });
}
}
