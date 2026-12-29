#include "SMS/SmsOracles.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SmsNative
{
    FSmsMat3 SmsPlaneStressC(double E, double Nu)
    {
        FSmsMat3 C;
        const double F = E / (1.0 - Nu * Nu);
        C.M[0][0] = F; C.M[0][1] = F * Nu; C.M[0][2] = 0.0;
        C.M[1][0] = F * Nu; C.M[1][1] = F; C.M[1][2] = 0.0;
        C.M[2][0] = 0.0; C.M[2][1] = 0.0; C.M[2][2] = F * (1.0 - Nu) / 2.0;
        return C;
    }

    FSmsTimoshenkoResult SmsTimoshenkoCantilever(double P, double L, double H, double T,
        double E, double Nu, double Kappa)
    {
        FSmsTimoshenkoResult R;
        const double G = E / (2.0 * (1.0 + Nu));
        const double I = T * H * H * H / 12.0;
        const double A = H * T;
        R.G_Pa = G; R.I_m4 = I; R.A_m2 = A;
        R.EulerBernoulli_m = P * L * L * L / (3.0 * E * I);
        R.Shear_m = P * L / (Kappa * G * A);
        R.Timoshenko_m = R.EulerBernoulli_m + R.Shear_m;
        return R;
    }

    double SmsTriangularCellArea(double A)
    {
        return SmsSqrt3 * A * A / 2.0;
    }

    std::vector<FVec2> SmsTriangularCellBondVectors(double A)
    {
        std::vector<FVec2> V;
        const double Angles[3] = {0.0, SmsPi / 3.0, 2.0 * SmsPi / 3.0};
        for (double Th : Angles)
        {
            V.push_back(FVec2(A * std::cos(Th), A * std::sin(Th)));
        }
        return V;
    }

    std::vector<FVec2> SmsPdCellBonds(double A, double Horizon)
    {
        std::vector<FVec2> V;
        const double A1X = A, A1Y = 0.0;
        const double A2X = 0.5 * A, A2Y = A * SmsSqrt3 / 2.0;
        for (int M = -6; M <= 6; ++M)
        {
            for (int N = -6; N <= 6; ++N)
            {
                if (M == 0 && N == 0) continue;
                const double X = M * A1X + N * A2X;
                const double Y = M * A1Y + N * A2Y;
                const double Len = std::sqrt(X * X + Y * Y);
                if (Len <= Horizon + 1e-12)
                {
                    if (X > 1e-12 || (std::fabs(X) <= 1e-12 && Y > 0.0))
                    {
                        V.push_back(FVec2(X, Y));
                    }
                }
            }
        }
        return V;
    }

    FSmsLatticeConstants SmsLatticeElasticConstants(const std::vector<FVec2>& BondVectors,
        double CellArea, double K)
    {
        FSmsLatticeConstants Out;
        auto Energy = [&BondVectors, CellArea, K](double Exx, double Eyy, double Exy)
        {
            double Sum = 0.0;
            for (std::size_t I = 0; I < BondVectors.size(); ++I)
            {
                const FVec2& R = BondVectors[I];
                const double L = SmsNorm(R);
                if (L <= 0.0) continue;
                const double Nx = R.X / L, Ny = R.Y / L;
                const double Val = Nx * Nx * Exx + Ny * Ny * Eyy + 2.0 * Nx * Ny * Exy;
                Sum += 0.5 * K * L * L * Val * Val;
            }
            return Sum / CellArea;
        };
        Out.C11 = 2.0 * Energy(1.0, 0.0, 0.0);
        Out.C22 = 2.0 * Energy(0.0, 1.0, 0.0);
        const double W11 = Energy(1.0, 1.0, 0.0);
        Out.C12 = W11 - 0.5 * Out.C11 - 0.5 * Out.C22;
        Out.C66 = 2.0 * Energy(0.0, 0.0, 0.5);
        Out.Nu = Out.C11 != 0.0 ? Out.C12 / Out.C11 : std::numeric_limits<double>::quiet_NaN();
        Out.E = Out.C11 * (1.0 - Out.Nu * Out.Nu);
        const double Denom = std::max(std::fabs(Out.C11), 1e-300);
        Out.IsotropyResidual = std::fabs(Out.C66 - (Out.C11 - Out.C12) / 2.0) / Denom;
        return Out;
    }

    double SmsBondStiffnessFromE(double E, double Thickness, FSmsLatticeConstants& OutConstants)
    {
        const std::vector<FVec2> V = SmsTriangularCellBondVectors(1.0);
        const double Area = SmsTriangularCellArea(1.0);
        const FSmsLatticeConstants C1 = SmsLatticeElasticConstants(V, Area, 1.0);
        const double K = E * Thickness / C1.E;
        OutConstants = SmsLatticeElasticConstants(V, Area, K);
        return K;
    }

    double SmsPdStiffnessFromE(double E, double A, double HorizonFactor, double Thickness,
        FSmsLatticeConstants& OutConstants, int& OutBondsPerCell)
    {
        const double Horizon = HorizonFactor * A * (1.0 + 1e-9);
        const std::vector<FVec2> V = SmsPdCellBonds(A, Horizon);
        const double Area = SmsTriangularCellArea(A);
        const FSmsLatticeConstants C1 = SmsLatticeElasticConstants(V, Area, 1.0);
        const double K = E * Thickness / C1.E;
        OutConstants = SmsLatticeElasticConstants(V, Area, K);
        OutBondsPerCell = static_cast<int>(V.size());
        return K;
    }

    int SmsSegmentCrossings(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, const FVec2& P0, const FVec2& P1)
    {
        auto Orient = [](double Ax, double Ay, double Bx, double By, double Cx, double Cy)
        {
            return (Bx - Ax) * (Cy - Ay) - (By - Ay) * (Cx - Ax);
        };
        int Count = 0;
        const double X3 = P0.X, Y3 = P0.Y, X4 = P1.X, Y4 = P1.Y;
        for (const std::pair<int, int>& B : Bonds)
        {
            const FVec2& A = Nodes[static_cast<std::size_t>(B.first)];
            const FVec2& C = Nodes[static_cast<std::size_t>(B.second)];
            const double O1 = Orient(A.X, A.Y, C.X, C.Y, X3, Y3);
            const double O2 = Orient(A.X, A.Y, C.X, C.Y, X4, Y4);
            const double O3 = Orient(X3, Y3, X4, Y4, A.X, A.Y);
            const double O4 = Orient(X3, Y3, X4, Y4, C.X, C.Y);
            if (O1 * O2 < -1e-18 && O3 * O4 < -1e-18) ++Count;
        }
        return Count;
    }

    void SmsOracleBuildLatticePatch(double A, int Nx, int Ny,
        std::vector<FVec2>& OutNodes, std::vector<std::pair<int, int>>& OutBonds)
    {
        OutNodes.clear(); OutBonds.clear();
        auto IndexOf = [Nx](int I, int J) { return J * Nx + I; };
        const double Dy = SmsSqrt3 * A / 2.0;
        for (int J = 0; J < Ny; ++J)
        {
            const double Y = J * Dy;
            const double Off = (J % 2) ? 0.5 * A : 0.0;
            for (int I = 0; I < Nx; ++I)
            {
                OutNodes.push_back(FVec2(I * A + Off, Y));
            }
        }
        for (int J = 0; J < Ny; ++J)
        {
            for (int I = 0; I < Nx; ++I)
            {
                const int P = IndexOf(I, J);
                if (I + 1 < Nx) OutBonds.push_back(std::make_pair(P, IndexOf(I + 1, J)));
                if (J + 1 < Ny)
                {
                    if ((J % 2) == 0)
                    {
                        OutBonds.push_back(std::make_pair(P, IndexOf(I, J + 1)));
                        if (I - 1 >= 0) OutBonds.push_back(std::make_pair(P, IndexOf(I - 1, J + 1)));
                    }
                    else
                    {
                        OutBonds.push_back(std::make_pair(P, IndexOf(I, J + 1)));
                        if (I + 1 < Nx) OutBonds.push_back(std::make_pair(P, IndexOf(I + 1, J + 1)));
                    }
                }
            }
        }
    }

    double SmsAnalyticCrossingNc(double A, double AngleDeg)
    {
        const double Th = AngleDeg * SmsPi / 180.0;
        const double Nx = -std::sin(Th), Ny = std::cos(Th);
        const std::vector<FVec2> BondVecs = SmsTriangularCellBondVectors(A);
        double Sum = 0.0;
        for (const FVec2& R : BondVecs) Sum += std::fabs(Nx * R.X + Ny * R.Y);
        return Sum / SmsTriangularCellArea(A);
    }

    FSmsCrossingDensityResult SmsCrossingDensityOracle(double A,
        const std::vector<double>& OrientationsDeg, int Shifts, int LengthCells)
    {
        FSmsCrossingDensityResult Out;
        Out.Spacing_m = A;
        const int Nx = 2 * LengthCells + 12;
        const int Ny = 2 * LengthCells + 12;
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Bonds;
        SmsOracleBuildLatticePatch(A, Nx, Ny, Nodes, Bonds);
        double MinX = Nodes[0].X, MaxX = Nodes[0].X, MinY = Nodes[0].Y, MaxY = Nodes[0].Y;
        for (const FVec2& P : Nodes)
        {
            MinX = std::min(MinX, P.X); MaxX = std::max(MaxX, P.X);
            MinY = std::min(MinY, P.Y); MaxY = std::max(MaxY, P.Y);
        }
        const double Cx = 0.5 * (MinX + MaxX), Cy = 0.5 * (MinY + MaxY);
        const double SegL = static_cast<double>(LengthCells) * A;
        const int SafeShifts = std::max(Shifts, 2);
        double SumNc = 0.0;
        double MinNcAll = 0.0, MaxNcAll = 0.0;
        bool bAny = false;
        for (double Angle : OrientationsDeg)
        {
            const double Th = Angle * SmsPi / 180.0;
            const FVec2 D(std::cos(Th), std::sin(Th));
            const FVec2 N(-D.Y, D.X);
            double Sum = 0.0, MinC = 1e300, MaxC = 0.0;
            for (int S = 0; S < SafeShifts; ++S)
            {
                const double Alpha = (SafeShifts == 1) ? 0.0 : (2.0 * S / static_cast<double>(SafeShifts - 1) - 1.0);
                const double Shift = Alpha * 3.0 * A;
                const FVec2 C = FVec2(Cx, Cy) + N * Shift;
                const FVec2 P0 = C - D * (0.5 * SegL);
                const FVec2 P1 = C + D * (0.5 * SegL);
                const int Count = SmsSegmentCrossings(Nodes, Bonds, P0, P1);
                Sum += static_cast<double>(Count);
                MinC = std::min(MinC, static_cast<double>(Count));
                MaxC = std::max(MaxC, static_cast<double>(Count));
            }
            FSmsCrossingDir Dir;
            Dir.AngleDeg = Angle;
            Dir.MeanCount = Sum / SafeShifts;
            Dir.MeanNcPerM = Dir.MeanCount / SegL;
            Dir.MinNcPerM = MinC / SegL;
            Dir.MaxNcPerM = MaxC / SegL;
            Dir.AnalyticNcPerM = SmsAnalyticCrossingNc(A, Angle);
            Dir.RelDiffAnalytic = Dir.AnalyticNcPerM > 0.0 ?
                std::fabs(Dir.MeanNcPerM - Dir.AnalyticNcPerM) / Dir.AnalyticNcPerM : 0.0;
            Dir.Shifts = SafeShifts;
            Dir.BondsInPatch = static_cast<int>(Bonds.size());
            Dir.SegmentLength_m = SegL;
            Out.Dirs.push_back(Dir);
            SumNc += Dir.MeanNcPerM;
            if (!bAny) { MinNcAll = Dir.MeanNcPerM; MaxNcAll = Dir.MeanNcPerM; bAny = true; }
            MinNcAll = std::min(MinNcAll, Dir.MeanNcPerM);
            MaxNcAll = std::max(MaxNcAll, Dir.MeanNcPerM);
            if (std::fabs(Angle - 90.0) < 1e-9) Out.Vertical90NcPerM = Dir.MeanNcPerM;
            Out.MaxRelDiffAnalytic = std::max(Out.MaxRelDiffAnalytic, Dir.RelDiffAnalytic);
        }
        Out.OrientationAverageNcPerM = Out.Dirs.empty() ? 0.0 : SumNc / static_cast<double>(Out.Dirs.size());
        Out.AnisotropyRatio = MinNcAll > 0.0 ? MaxNcAll / MinNcAll : 0.0;
        if (Out.Dirs.size() > 0 && Out.Vertical90NcPerM == 0.0) Out.Vertical90NcPerM = Out.Dirs[0].MeanNcPerM;
        return Out;
    }

    FSmsExactDissipation SmsExactOneElementDissipation(double E, double Eps0, double EpsC)
    {
        FSmsExactDissipation R;
        R.ClosedForm = E / 6.0 * (EpsC - Eps0) * (EpsC + 2.0 * Eps0);
        const int N = 4000;
        const double H = (EpsC - Eps0) / static_cast<double>(N);
        double Sum = 0.0;
        for (int I = 0; I <= N; ++I)
        {
            const double X = Eps0 + H * I;
            const double Y = E * X * (1.0 - (X - Eps0) / (EpsC - Eps0));
            const double W = (I == 0 || I == N) ? 1.0 : ((I % 2) ? 4.0 : 2.0);
            Sum += W * Y;
        }
        R.Simpson = Sum * H / 3.0;
        R.RelDiff = R.ClosedForm != 0.0 ? std::fabs(R.ClosedForm - R.Simpson) / std::fabs(R.ClosedForm) : 0.0;
        return R;
    }

    FSmsExactEpscResult SmsExactEpscCrackBand(double E, double Sigma0, double Gc, double H)
    {
        FSmsExactEpscResult R;
        if (!(E > 0.0) || !(Sigma0 > 0.0) || !(Gc > 0.0) || !(H > 0.0)) return R;
        R.Eps0 = Sigma0 / E;
        const double Lch = E * Gc / (Sigma0 * Sigma0);
        R.R = 2.0 * Lch / H;
        if (R.R < 1.0) return R;
        const double Rad = std::sqrt(12.0 * R.R - 3.0);
        const double Rr = (-1.0 + Rad) / 2.0;
        R.EpsC = R.Eps0 * Rr;
        R.LegacyEpsC = 2.0 * Gc / (Sigma0 * H);
        R.LegacyFactor = (R.R * R.R + R.R + 1.0) / (3.0 * R.R);
        const double RSource = Lch / H;
        const double RrSource = (-1.0 + std::sqrt(9.0 + 24.0 * RSource)) / 2.0;
        R.SourceRefEpsC = R.Eps0 * RrSource;
        R.bOk = true;
        return R;
    }
}
