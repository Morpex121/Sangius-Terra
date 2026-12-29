#include "SMS/SmsFEM.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    namespace
    {
        const double SmsGpCoord = 0.57735026918962576451; // 1/sqrt(3)

        void SmsQ4Shape(double Xi, double Eta, double N[4], double DNdXi[4], double DNdEta[4])
        {
            N[0] = 0.25 * (1.0 - Xi) * (1.0 - Eta);
            N[1] = 0.25 * (1.0 + Xi) * (1.0 - Eta);
            N[2] = 0.25 * (1.0 + Xi) * (1.0 + Eta);
            N[3] = 0.25 * (1.0 - Xi) * (1.0 + Eta);
            DNdXi[0] = -0.25 * (1.0 - Eta); DNdXi[1] = 0.25 * (1.0 - Eta);
            DNdXi[2] = 0.25 * (1.0 + Eta); DNdXi[3] = -0.25 * (1.0 + Eta);
            DNdEta[0] = -0.25 * (1.0 - Xi); DNdEta[1] = -0.25 * (1.0 + Xi);
            DNdEta[2] = 0.25 * (1.0 + Xi); DNdEta[3] = 0.25 * (1.0 - Xi);
        }
    }

    bool FSmsQ4Mesh::Build(const std::vector<FVec2>& InNodes,
        const std::vector<std::array<int, 4>>& ElemNodes,
        double InE, double InNu, double InT)
    {
        Nodes = InNodes; Elems.clear(); E_Pa = InE; Nu = InNu; Thickness = InT;
        D0 = SmsPlaneStressC(InE, InNu);
        const int NN = static_cast<int>(Nodes.size());
        if (NN == 0 || ElemNodes.empty()) return false;
        Elems.resize(ElemNodes.size());
        const double GpXi[4] = {-SmsGpCoord, SmsGpCoord, SmsGpCoord, -SmsGpCoord};
        const double GpEta[4] = {-SmsGpCoord, -SmsGpCoord, SmsGpCoord, SmsGpCoord};
        for (std::size_t Ei = 0; Ei < ElemNodes.size(); ++Ei)
        {
            FSmsQ4Element& El = Elems[Ei];
            El.Nodes = ElemNodes[Ei];
            for (int K = 0; K < 4; ++K)
            {
                if (El.Nodes[K] < 0 || El.Nodes[K] >= NN) return false;
                El.Dofs[2 * K] = 2 * El.Nodes[K];
                El.Dofs[2 * K + 1] = 2 * El.Nodes[K] + 1;
            }
            El.Area = 0.0;
            for (int G = 0; G < 4; ++G)
            {
                double N[4], DNdXi[4], DNdEta[4];
                SmsQ4Shape(GpXi[G], GpEta[G], N, DNdXi, DNdEta);
                (void)N;
                double J00 = 0.0, J01 = 0.0, J10 = 0.0, J11 = 0.0;
                for (int K = 0; K < 4; ++K)
                {
                    const FVec2& Xe = Nodes[static_cast<std::size_t>(El.Nodes[K])];
                    J00 += DNdXi[K] * Xe.X; J01 += DNdXi[K] * Xe.Y;
                    J10 += DNdEta[K] * Xe.X; J11 += DNdEta[K] * Xe.Y;
                }
                const double Det = J00 * J11 - J01 * J10;
                if (!(Det > 0.0)) return false;
                const double Inv00 = J11 / Det, Inv01 = -J01 / Det;
                const double Inv10 = -J10 / Det, Inv11 = J00 / Det;
                double DNdX[4], DNdY[4];
                for (int K = 0; K < 4; ++K)
                {
                    DNdX[K] = Inv00 * DNdXi[K] + Inv01 * DNdEta[K];
                    DNdY[K] = Inv10 * DNdXi[K] + Inv11 * DNdEta[K];
                }
                FSmsQ4Gauss& Gp = El.Gps[G];
                for (int A = 0; A < 4; ++A)
                {
                    Gp.B[0][2 * A] = DNdX[A];
                    Gp.B[1][2 * A + 1] = DNdY[A];
                    Gp.B[2][2 * A] = DNdY[A];
                    Gp.B[2][2 * A + 1] = DNdX[A];
                }
                Gp.DetJ = Det;
                Gp.Volume = Det * Thickness;
                for (int A = 0; A < 8; ++A)
                {
                    for (int B = 0; B < 8; ++B)
                    {
                        double Sum = 0.0;
                        for (int R = 0; R < 3; ++R)
                        {
                            for (int C = 0; C < 3; ++C)
                            {
                                Sum += Gp.B[R][A] * D0.M[R][C] * Gp.B[C][B];
                            }
                        }
                        Gp.K0[A][B] = Sum * Gp.Volume;
                    }
                }
                El.Area += Gp.Volume;
            }
            El.H = std::sqrt(El.Area);
        }
        return true;
    }

    void FSmsQ4Mesh::AssembleStiffness(const std::vector<std::array<double, 4>>& D, FSmsSymMatrix& OutK) const
    {
        const int NDof = 2 * static_cast<int>(Nodes.size());
        OutK.Reset(NDof);
        for (std::size_t Ei = 0; Ei < Elems.size(); ++Ei)
        {
            const FSmsQ4Element& El = Elems[Ei];
            double Ke[8][8];
            for (int A = 0; A < 8; ++A) for (int B = 0; B < 8; ++B) Ke[A][B] = 0.0;
            for (int G = 0; G < 4; ++G)
            {
                const double F = 1.0 - D[Ei][static_cast<std::size_t>(G)];
                for (int A = 0; A < 8; ++A)
                {
                    for (int B = 0; B < 8; ++B) Ke[A][B] += F * El.Gps[static_cast<std::size_t>(G)].K0[A][B];
                }
            }
            for (int A = 0; A < 8; ++A)
            {
                for (int B = 0; B < 8; ++B)
                {
                    if (El.Dofs[A] <= El.Dofs[B]) OutK.Add(El.Dofs[A], El.Dofs[B], Ke[A][B]);
                }
            }
        }
    }

    void FSmsQ4Mesh::AssembleConsistentTangent(const std::vector<std::array<double, 4>>& D,
        const std::vector<std::array<double, 3>>& Eps,
        const std::vector<std::array<double, 4>>& KappaHist,
        double Eps0, const std::vector<double>& EpscElem, FSmsSymMatrix& OutK) const
    {
        const int NDof = 2 * static_cast<int>(Nodes.size());
        OutK.Reset(NDof);
        for (std::size_t Ei = 0; Ei < Elems.size(); ++Ei)
        {
            const FSmsQ4Element& El = Elems[Ei];
            double Ke[8][8];
            for (int A = 0; A < 8; ++A) for (int B = 0; B < 8; ++B) Ke[A][B] = 0.0;
            const double Epsc = EpscElem[Ei];
            for (int G = 0; G < 4; ++G)
            {
                const std::array<double, 3>& Ep = Eps[Ei * 4 + static_cast<std::size_t>(G)];
                const double Dv = D[Ei][static_cast<std::size_t>(G)];
                const double Kappa = KappaHist[Ei][static_cast<std::size_t>(G)];
                const double Exx = Ep[0], Eyy = Ep[1], Exy = 0.5 * Ep[2];
                const double Aamp = 0.5 * (Exx - Eyy), Bamp = Exy;
                const double Rad = std::sqrt(Aamp * Aamp + Bamp * Bamp);
                const double RadSafe = Rad > 1e-30 ? Rad : 1.0;
                const double Pr = 0.5 * (Exx + Eyy) + Rad;
                const bool bDamaging = (Pr > Kappa) && (Pr > Eps0) && (Pr < Epsc) && (Rad > 1e-30);
                const double DDdk = bDamaging ? 1.0 / std::max(Epsc - Eps0, 1e-30) : 0.0;
                double Mvec[3] = {0.0, 0.0, 0.0};
                if (bDamaging)
                {
                    Mvec[0] = 0.5 + 0.5 * Aamp / RadSafe;
                    Mvec[1] = 0.5 - 0.5 * Aamp / RadSafe;
                    Mvec[2] = 0.5 * Bamp / RadSafe;
                }
                double C0Eps[3] = {0.0, 0.0, 0.0};
                for (int R = 0; R < 3; ++R)
                {
                    for (int C = 0; C < 3; ++C) C0Eps[R] += D0.M[R][C] * Ep[static_cast<std::size_t>(C)];
                }
                double Ctan[3][3];
                for (int R = 0; R < 3; ++R)
                {
                    for (int C = 0; C < 3; ++C)
                    {
                        Ctan[R][C] = (1.0 - Dv) * D0.M[R][C] - DDdk * C0Eps[R] * Mvec[C];
                    }
                }
                double Csym[3][3];
                for (int R = 0; R < 3; ++R)
                {
                    for (int C = 0; C < 3; ++C) Csym[R][C] = 0.5 * (Ctan[R][C] + Ctan[C][R]);
                }
                const FSmsQ4Gauss& Gp = El.Gps[static_cast<std::size_t>(G)];
                for (int A = 0; A < 8; ++A)
                {
                    for (int B = 0; B < 8; ++B)
                    {
                        double Sum = 0.0;
                        for (int R = 0; R < 3; ++R)
                        {
                            for (int C = 0; C < 3; ++C)
                            {
                                Sum += Gp.B[R][A] * Csym[R][C] * Gp.B[C][B];
                            }
                        }
                        Ke[A][B] += Sum * Gp.Volume;
                    }
                }
            }
            for (int A = 0; A < 8; ++A)
            {
                for (int B = 0; B < 8; ++B)
                {
                    if (El.Dofs[A] <= El.Dofs[B]) OutK.Add(El.Dofs[A], El.Dofs[B], Ke[A][B]);
                }
            }
        }
    }

    void FSmsQ4Mesh::GpStrain(const std::vector<double>& U,
        std::vector<std::array<double, 3>>& OutEps) const
    {
        OutEps.assign(Elems.size() * 4, std::array<double, 3>{{0.0, 0.0, 0.0}});
        for (std::size_t Ei = 0; Ei < Elems.size(); ++Ei)
        {
            const FSmsQ4Element& El = Elems[Ei];
            double Ue[8];
            for (int A = 0; A < 8; ++A) Ue[A] = U[static_cast<std::size_t>(El.Dofs[A])];
            for (int G = 0; G < 4; ++G)
            {
                const FSmsQ4Gauss& Gp = El.Gps[static_cast<std::size_t>(G)];
                std::array<double, 3> Ep = {{0.0, 0.0, 0.0}};
                for (int R = 0; R < 3; ++R)
                {
                    for (int A = 0; A < 8; ++A) Ep[static_cast<std::size_t>(R)] += Gp.B[R][A] * Ue[A];
                }
                OutEps[Ei * 4 + static_cast<std::size_t>(G)] = Ep;
            }
        }
    }

    double FSmsQ4Mesh::GpPrincipalMax(const std::array<double, 3>& Eps) const
    {
        const double Avg = 0.5 * (Eps[0] + Eps[1]);
        const double Exy = 0.5 * Eps[2];
        const double Rad = std::sqrt(0.25 * (Eps[0] - Eps[1]) * (Eps[0] - Eps[1]) + Exy * Exy);
        return Avg + Rad;
    }

    void FSmsQ4Mesh::InternalForce(const std::vector<double>& U,
        const std::vector<std::array<double, 4>>& D, std::vector<double>& OutF) const
    {
        OutF.assign(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        for (std::size_t Ei = 0; Ei < Elems.size(); ++Ei)
        {
            const FSmsQ4Element& El = Elems[Ei];
            double Ue[8];
            for (int A = 0; A < 8; ++A) Ue[A] = U[static_cast<std::size_t>(El.Dofs[A])];
            double Fe[8] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
            for (int G = 0; G < 4; ++G)
            {
                const FSmsQ4Gauss& Gp = El.Gps[static_cast<std::size_t>(G)];
                double Ep[3] = {0.0, 0.0, 0.0};
                for (int R = 0; R < 3; ++R)
                {
                    for (int A = 0; A < 8; ++A) Ep[R] += Gp.B[R][A] * Ue[A];
                }
                double Sig0[3] = {0.0, 0.0, 0.0};
                for (int R = 0; R < 3; ++R)
                {
                    for (int C = 0; C < 3; ++C) Sig0[R] += D0.M[R][C] * Ep[C];
                }
                const double F = 1.0 - D[Ei][static_cast<std::size_t>(G)];
                for (int A = 0; A < 8; ++A)
                {
                    for (int R = 0; R < 3; ++R) Fe[A] += Gp.B[R][A] * F * Sig0[R] * Gp.Volume;
                }
            }
            for (int A = 0; A < 8; ++A) OutF[static_cast<std::size_t>(El.Dofs[A])] += Fe[A];
        }
    }

    double FSmsQ4Mesh::StrainEnergy(const std::vector<std::array<double, 3>>& Eps,
        const std::vector<std::array<double, 4>>& D) const
    {
        double Sum = 0.0;
        for (std::size_t Ei = 0; Ei < Elems.size(); ++Ei)
        {
            const FSmsQ4Element& El = Elems[Ei];
            for (int G = 0; G < 4; ++G)
            {
                const auto& Ep = Eps[Ei * 4 + static_cast<std::size_t>(G)];
                double DEps[3] = {0.0, 0.0, 0.0};
                for (int R = 0; R < 3; ++R)
                {
                    for (int C = 0; C < 3; ++C) DEps[R] += D0.M[R][C] * Ep[static_cast<std::size_t>(C)];
                }
                double Dens = 0.0;
                for (int R = 0; R < 3; ++R) Dens += Ep[static_cast<std::size_t>(R)] * DEps[R];
                Sum += 0.5 * Dens * (1.0 - D[Ei][static_cast<std::size_t>(G)]) *
                    El.Gps[static_cast<std::size_t>(G)].Volume;
            }
        }
        return Sum;
    }

    bool FSmsQ4Mesh::SolveDirichlet(const std::vector<std::array<double, 4>>& D,
        const std::vector<char>& Fixed, const std::vector<double>& FixedVals,
        const std::vector<double>& F, std::vector<double>& OutU,
        FSmsSolveOutcome& OutOutcome) const
    {
        FSmsSymMatrix K;
        AssembleStiffness(D, K);
        return SmsSolveDirichlet(K, F, Fixed, FixedVals, 0.0, 1e-14, OutU, OutOutcome);
    }

    bool SmsBuildQ4RectMesh(double W, double H, int Nx, int Ny, double E, double Nu,
        double Thickness, std::vector<FVec2>& OutNodes,
        std::vector<std::array<int, 4>>& OutElems)
    {
        OutNodes.clear(); OutElems.clear();
        if (Nx <= 0 || Ny <= 0) return false;
        for (int Jy = 0; Jy <= Ny; ++Jy)
        {
            const double Y = H * Jy / static_cast<double>(Ny);
            for (int Ix = 0; Ix <= Nx; ++Ix)
            {
                const double X = W * Ix / static_cast<double>(Nx);
                OutNodes.push_back(FVec2(X, Y));
            }
        }
        auto Nid = [Nx](int Ix, int Iy) { return Iy * (Nx + 1) + Ix; };
        for (int Jy = 0; Jy < Ny; ++Jy)
        {
            for (int Ix = 0; Ix < Nx; ++Ix)
            {
                std::array<int, 4> Elem = {{Nid(Ix, Jy), Nid(Ix + 1, Jy), Nid(Ix + 1, Jy + 1), Nid(Ix, Jy + 1)}};
                OutElems.push_back(Elem);
            }
        }
        (void)E; (void)Nu; (void)Thickness;
        return !OutNodes.empty();
    }

    FSmsFemAffineResult SmsFemAffinePatch(double E, double Nu)
    {
        FSmsFemAffineResult R;
        std::vector<FVec2> Nodes;
        std::vector<std::array<int, 4>> ElemNodes;
        if (!SmsBuildQ4RectMesh(1.0, 0.6, 4, 3, E, Nu, 1.0, Nodes, ElemNodes)) return R;
        FSmsQ4Mesh Mesh;
        if (!Mesh.Build(Nodes, ElemNodes, E, Nu, 1.0)) return R;
        R.NNodes = static_cast<int>(Nodes.size());
        R.NElems = static_cast<int>(Mesh.Elems.size());
        const double Eps[2][2] = {{1.0e-3, 0.4e-3}, {0.4e-3, 0.5e-3}};
        const int NDof = 2 * static_cast<int>(Nodes.size());
        std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
        std::vector<double> FixedVals(static_cast<std::size_t>(NDof), 0.0);
        std::vector<double> UAff(static_cast<std::size_t>(NDof), 0.0);
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            const FVec2& P = Nodes[static_cast<std::size_t>(I)];
            UAff[static_cast<std::size_t>(2 * I)] = Eps[0][0] * P.X + Eps[0][1] * P.Y;
            UAff[static_cast<std::size_t>(2 * I + 1)] = Eps[1][0] * P.X + Eps[1][1] * P.Y;
            const bool bBnd = (P.X <= 1e-12) || (P.X >= 1.0 - 1e-12) ||
                (P.Y <= 1e-12) || (P.Y >= 0.6 - 1e-12);
            if (bBnd)
            {
                Fixed[static_cast<std::size_t>(2 * I)] = 1;
                Fixed[static_cast<std::size_t>(2 * I + 1)] = 1;
                FixedVals[static_cast<std::size_t>(2 * I)] = UAff[static_cast<std::size_t>(2 * I)];
                FixedVals[static_cast<std::size_t>(2 * I + 1)] = UAff[static_cast<std::size_t>(2 * I + 1)];
            }
        }
        std::vector<std::array<double, 4>> D(Mesh.Elems.size(), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
        std::vector<double> F(static_cast<std::size_t>(NDof), 0.0);
        std::vector<double> U;
        FSmsSolveOutcome Outcome;
        if (!Mesh.SolveDirichlet(D, Fixed, FixedVals, F, U, Outcome)) return R;
        auto NormVec = [](const std::vector<double>& V)
        {
            double S = 0.0;
            for (double X : V) S += X * X;
            return std::sqrt(S);
        };
        double DiffSq = 0.0;
        for (int I = 0; I < NDof; ++I)
        {
            const double Dv = U[static_cast<std::size_t>(I)] - UAff[static_cast<std::size_t>(I)];
            DiffSq += Dv * Dv;
        }
        R.DispRelError = std::sqrt(DiffSq) / std::max(NormVec(UAff), 1e-300);
        std::vector<std::array<double, 3>> EpsGp;
        Mesh.GpStrain(U, EpsGp);
        std::array<double, 3> SigAvg = {{0.0, 0.0, 0.0}};
        for (const auto& Ep : EpsGp)
        {
            std::array<double, 3> Sig0 = {{0.0, 0.0, 0.0}};
            SmsMat3Vec(Mesh.D0, Ep, Sig0);
            for (int C = 0; C < 3; ++C) SigAvg[static_cast<std::size_t>(C)] += Sig0[static_cast<std::size_t>(C)];
        }
        for (int C = 0; C < 3; ++C) SigAvg[static_cast<std::size_t>(C)] /= static_cast<double>(EpsGp.size());
        R.StressGpAvg = SigAvg;
        const std::array<double, 3> Voigt = {{Eps[0][0], Eps[1][1], 2.0 * Eps[0][1]}};
        SmsMat3Vec(Mesh.D0, Voigt, R.StressAnalytic);
        double SA = 0.0, SD = 0.0;
        for (int C = 0; C < 3; ++C)
        {
            SA += R.StressAnalytic[static_cast<std::size_t>(C)] * R.StressAnalytic[static_cast<std::size_t>(C)];
            const double Dv = SigAvg[static_cast<std::size_t>(C)] - R.StressAnalytic[static_cast<std::size_t>(C)];
            SD += Dv * Dv;
        }
        R.StressRelError = std::sqrt(SD) / std::max(std::sqrt(SA), 1e-300);
        const double Theta = 0.1;
        std::vector<double> URigid(static_cast<std::size_t>(NDof), 0.0);
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            const FVec2& P = Nodes[static_cast<std::size_t>(I)];
            URigid[static_cast<std::size_t>(2 * I)] = 3.0 - Theta * P.Y;
            URigid[static_cast<std::size_t>(2 * I + 1)] = -2.0 + Theta * P.X;
        }
        std::vector<std::array<double, 3>> EpsRigid;
        Mesh.GpStrain(URigid, EpsRigid);
        std::array<double, 3> SigRigid = {{0.0, 0.0, 0.0}};
        for (const auto& Ep : EpsRigid)
        {
            std::array<double, 3> Sig0 = {{0.0, 0.0, 0.0}};
            SmsMat3Vec(Mesh.D0, Ep, Sig0);
            for (int C = 0; C < 3; ++C) SigRigid[static_cast<std::size_t>(C)] += Sig0[static_cast<std::size_t>(C)];
        }
        for (int C = 0; C < 3; ++C) SigRigid[static_cast<std::size_t>(C)] /= static_cast<double>(EpsRigid.size());
        R.RigidMotionStressRel = std::sqrt(SigRigid[0] * SigRigid[0] + SigRigid[1] * SigRigid[1] +
            SigRigid[2] * SigRigid[2]) / std::max(std::sqrt(SA), 1e-300);
        R.bOk = true;
        return R;
    }

    std::vector<FSmsFemBeamRow> SmsFemCantilever(const std::vector<double>& Spacings,
        double L, double H, double P, double E, double Nu, double Thickness)
    {
        std::vector<FSmsFemBeamRow> Rows;
        for (double HStep : Spacings)
        {
            FSmsFemBeamRow Row;
            Row.Spacing_m = HStep;
            const int Nx = static_cast<int>(std::llround(L / HStep));
            const int Ny = static_cast<int>(std::llround(H / HStep));
            Row.Nx = Nx; Row.Ny = Ny;
            std::vector<FVec2> Nodes;
            std::vector<std::array<int, 4>> ElemNodes;
            if (!SmsBuildQ4RectMesh(L, H, Nx, Ny, E, Nu, Thickness, Nodes, ElemNodes))
            {
                Rows.push_back(Row); continue;
            }
            FSmsQ4Mesh Mesh;
            if (!Mesh.Build(Nodes, ElemNodes, E, Nu, Thickness))
            {
                Rows.push_back(Row); continue;
            }
            const int NDof = 2 * static_cast<int>(Nodes.size());
            std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
            std::vector<double> FixedVals(static_cast<std::size_t>(NDof), 0.0);
            std::vector<int> LoadNodes;
            for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
            {
                if (Nodes[static_cast<std::size_t>(I)].X <= 1e-12)
                {
                    Fixed[static_cast<std::size_t>(2 * I)] = 1;
                    Fixed[static_cast<std::size_t>(2 * I + 1)] = 1;
                }
                if (Nodes[static_cast<std::size_t>(I)].X >= L - 1e-12) LoadNodes.push_back(I);
            }
            if (LoadNodes.empty()) { Rows.push_back(Row); continue; }
            std::vector<double> F(static_cast<std::size_t>(NDof), 0.0);
            const double Fy = -P / static_cast<double>(LoadNodes.size());
            for (int N : LoadNodes) F[static_cast<std::size_t>(2 * N + 1)] = Fy;
            std::vector<std::array<double, 4>> D(Mesh.Elems.size(), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
            std::vector<double> U;
            FSmsSolveOutcome Outcome;
            if (Mesh.SolveDirichlet(D, Fixed, FixedVals, F, U, Outcome))
            {
                double SumUy = 0.0;
                for (int N : LoadNodes) SumUy += U[static_cast<std::size_t>(2 * N + 1)];
                Row.TipDeflection_m = SumUy / static_cast<double>(LoadNodes.size());
                Row.NNodes = static_cast<int>(Nodes.size());
                Row.NElems = static_cast<int>(Mesh.Elems.size());
                Row.bOk = true;
            }
            Rows.push_back(Row);
        }
        return Rows;
    }
}
