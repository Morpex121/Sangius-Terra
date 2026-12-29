#include "SMS/SmsFragments.h"
#include "SMS/SmsConnectivity.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace SmsNative
{
    void SmsAggregateFragments(const std::vector<FVec2>& X, const std::vector<FVec2>& V,
        const std::vector<double>& M, const std::vector<int>& Labels,
        std::vector<FSmsFragment>& OutFragments)
    {
        OutFragments.clear();
        std::map<int, std::vector<int>> Groups;
        for (int I = 0; I < static_cast<int>(Labels.size()); ++I)
        {
            if (Labels[static_cast<std::size_t>(I)] >= 0) Groups[Labels[static_cast<std::size_t>(I)]].push_back(I);
        }
        for (const auto& Pair : Groups)
        {
            FSmsFragment F;
            F.Label = Pair.first;
            F.ParticleIndices = Pair.second;
            F.NParticles = static_cast<int>(Pair.second.size());
            if (F.ParticleIndices.empty()) continue;
            F.RootParticleIndex = *std::min_element(F.ParticleIndices.begin(), F.ParticleIndices.end());
            F.StableId = "frag:" + std::to_string(F.Label);
            double Mass = 0.0, Px = 0.0, Py = 0.0, CX = 0.0, CY = 0.0;
            for (int I : F.ParticleIndices)
            {
                const double Mi = M[static_cast<std::size_t>(I)];
                Mass += Mi;
                Px += Mi * V[static_cast<std::size_t>(I)].X;
                Py += Mi * V[static_cast<std::size_t>(I)].Y;
                CX += Mi * X[static_cast<std::size_t>(I)].X;
                CY += Mi * X[static_cast<std::size_t>(I)].Y;
            }
            if (!(Mass > 0.0)) { F.MassKg = 0.0; OutFragments.push_back(F); continue; }
            F.MassKg = Mass;
            F.Com = FVec2(CX / Mass, CY / Mass);
            F.Momentum = FVec2(Px, Py);
            F.VCom = FVec2(Px / Mass, Py / Mass);
            double LOrigin = 0.0, LCom = 0.0, ICom = 0.0, KPart = 0.0;
            double MinX = X[static_cast<std::size_t>(F.ParticleIndices[0])].X, MaxX = MinX;
            double MinY = X[static_cast<std::size_t>(F.ParticleIndices[0])].Y, MaxY = MinY;
            double RMax = 0.0;
            for (int I : F.ParticleIndices)
            {
                const FVec2& Xi = X[static_cast<std::size_t>(I)];
                const FVec2& Vi = V[static_cast<std::size_t>(I)];
                const double Mi = M[static_cast<std::size_t>(I)];
                LOrigin += Mi * (Xi.X * Vi.Y - Xi.Y * Vi.X);
                const FVec2 R = Xi - F.Com;
                LCom += Mi * (R.X * Vi.Y - R.Y * Vi.X);
                ICom += Mi * (R.X * R.X + R.Y * R.Y);
                KPart += 0.5 * Mi * SmsDot(Vi, Vi);
                MinX = std::min(MinX, Xi.X); MaxX = std::max(MaxX, Xi.X);
                MinY = std::min(MinY, Xi.Y); MaxY = std::max(MaxY, Xi.Y);
                RMax = std::max(RMax, SmsNorm(R));
            }
            F.LOrigin = LOrigin; F.LCom = LCom; F.ICom = ICom;
            F.Omega = ICom > 0.0 ? LCom / ICom : 0.0;
            F.KParticles = KPart;
            F.KRigid = 0.5 * Mass * SmsDot(F.VCom, F.VCom) + 0.5 * ICom * F.Omega * F.Omega;
            F.KInternal = KPart - F.KRigid;
            F.Bounds.MinX = MinX; F.Bounds.MaxX = MaxX;
            F.Bounds.MinY = MinY; F.Bounds.MaxY = MaxY;
            F.Bounds.RadiusMax = RMax; F.Bounds.Count = F.NParticles;
            OutFragments.push_back(F);
        }
    }

    FSmsConservationResult SmsConservationFromEdges(const std::vector<FVec2>& X,
        const std::vector<FVec2>& V, const std::vector<double>& M,
        const std::vector<std::pair<int, int>>& Edges)
    {
        FSmsConservationResult Out;
        const int N = static_cast<int>(X.size());
        SmsComponentsFull(N, Edges, Out.Labels, Out.NFragments);
        SmsAggregateFragments(X, V, M, Out.Labels, Out.Fragments);
        double M0 = 0.0, M1 = 0.0;
        FVec2 P0(0.0, 0.0), P1(0.0, 0.0), Com0(0.0, 0.0), Com1(0.0, 0.0);
        double L0 = 0.0, L1 = 0.0;
        for (int I = 0; I < N; ++I)
        {
            const double Mi = M[static_cast<std::size_t>(I)];
            M0 += Mi;
            P0 += V[static_cast<std::size_t>(I)] * Mi;
            L0 += Mi * (X[static_cast<std::size_t>(I)].X * V[static_cast<std::size_t>(I)].Y -
                X[static_cast<std::size_t>(I)].Y * V[static_cast<std::size_t>(I)].X);
            Com0 += X[static_cast<std::size_t>(I)] * Mi;
        }
        if (M0 > 0.0) Com0 = Com0 * (1.0 / M0);
        for (const FSmsFragment& F : Out.Fragments)
        {
            M1 += F.MassKg;
            P1 += F.Momentum;
            L1 += F.LOrigin;
            Com1 += F.Com * F.MassKg;
        }
        if (M1 > 0.0) Com1 = Com1 * (1.0 / M1);
        Out.bOk = true;
        Out.MassBefore = M0; Out.MassAfter = M1;
        Out.MassRelError = std::fabs(M1 - M0) / std::max(M0, 1e-300);
        Out.PBefore = P0; Out.PAfter = P1;
        Out.PRelError = SmsNorm(P1 - P0) / std::max(std::max(SmsNorm(P0), M0), 1e-300);
        Out.LBefore = L0; Out.LAfter = L1;
        Out.LRelError = std::fabs(L1 - L0) / std::max(std::fabs(L0), 1e-12);
        Out.ComBefore = Com0; Out.ComAfter = Com1;
        Out.ComRelError = SmsNorm(Com1 - Com0) / std::max(SmsNorm(Com0), 1e-300);
        return Out;
    }

    FSmsFragmentBounds SmsCollisionProxyOracle(const std::vector<FVec2>& X,
        const std::vector<int>& Labels, int Lab)
    {
        FSmsFragmentBounds B;
        bool bAny = false;
        for (int I = 0; I < static_cast<int>(Labels.size()); ++I)
        {
            if (Labels[static_cast<std::size_t>(I)] != Lab) continue;
            const FVec2& P = X[static_cast<std::size_t>(I)];
            if (!bAny)
            {
                B.MinX = B.MaxX = P.X; B.MinY = B.MaxY = P.Y; bAny = true;
            }
            else
            {
                B.MinX = std::min(B.MinX, P.X); B.MaxX = std::max(B.MaxX, P.X);
                B.MinY = std::min(B.MinY, P.Y); B.MaxY = std::max(B.MaxY, P.Y);
            }
            ++B.Count;
        }
        return B;
    }

    FSmsDiskCollisionResult SmsDiskCollision(double M1, double M2, double R1, double R2,
        const FVec2& P1, const FVec2& V1, const FVec2& P2, const FVec2& V2, double E)
    {
        FSmsDiskCollisionResult Out;
        const FVec2 D = P2 - P1;
        const double Dist = SmsNorm(D);
        const FVec2 N = Dist > 0.0 ? D * (1.0 / Dist) : FVec2(1.0, 0.0);
        const FVec2 VRel = V2 - V1;
        const double Vn = SmsDot(VRel, N);
        const double Pen = (R1 + R2) - Dist;
        const FVec2 P0 = V1 * M1 + V2 * M2;
        const double K0 = 0.5 * M1 * SmsDot(V1, V1) + 0.5 * M2 * SmsDot(V2, V2);
        Out.Penetration_m = Pen;
        Out.Normal = N;
        Out.Vn = Vn;
        Out.PBefore = P0;
        Out.V1New = V1; Out.V2New = V2;
        if (Vn >= 0.0) return Out;
        Out.bCollided = true;
        const double J = -(1.0 + E) * Vn / (1.0 / M1 + 1.0 / M2);
        Out.V1New = V1 - N * (J / M1);
        Out.V2New = V2 + N * (J / M2);
        Out.PAfter = Out.V1New * M1 + Out.V2New * M2;
        const double K1 = 0.5 * M1 * SmsDot(Out.V1New, Out.V1New) + 0.5 * M2 * SmsDot(Out.V2New, Out.V2New);
        Out.KELossActual = K0 - K1;
        const double MEff = M1 * M2 / (M1 + M2);
        Out.KELossPred = 0.5 * (1.0 - E * E) * MEff * Vn * Vn;
        Out.PConservedRel = SmsNorm(Out.PAfter - P0) / std::max(SmsNorm(P0), 1e-300);
        Out.KELossRelError = std::fabs(Out.KELossActual - Out.KELossPred) /
            (std::fabs(Out.KELossPred) > 0.0 ? std::fabs(Out.KELossPred) : 1.0);
        const double VnAfter = SmsDot(Out.V2New - Out.V1New, N);
        Out.VnAfter = VnAfter;
        return Out;
    }

    bool FSmsFragmentRegistry::TryCommitSplit(std::uint64_t BaseRevision, const std::string& ParentId,
        const std::vector<FSmsFragment>& Children, FSmsSplitTransaction& OutTx,
        std::uint64_t& OutRevision)
    {
        OutTx = FSmsSplitTransaction();
        OutTx.BaseRevision = BaseRevision;
        OutRevision = Revision;
        if (BaseRevision != Revision) { OutTx.Code = "STALE_REVISION"; return false; }
        if (ParentId.empty()) { OutTx.Code = "EMPTY_PARENT"; return false; }
        const auto ParentIt = std::find(ActiveIds.begin(), ActiveIds.end(), ParentId);
        if (ParentIt == ActiveIds.end()) { OutTx.Code = "UNKNOWN_PARENT"; return false; }
        if (Children.empty()) { OutTx.Code = "EMPTY_CHILDREN"; return false; }
        double ChildMass = 0.0;
        std::vector<std::string> SeenIds;
        for (const FSmsFragment& C : Children)
        {
            if (C.StableId.empty() || C.StableId == ParentId || C.NParticles <= 0 ||
                !(C.MassKg > 0.0) || !SmsFinite(C.MassKg) || !SmsFinite(C.Com) ||
                !SmsFinite(C.Momentum) || !SmsFinite(C.VCom) || !SmsFinite(C.LOrigin))
            {
                OutTx.Code = "INVALID_CHILD"; return false;
            }
            if (std::find(SeenIds.begin(), SeenIds.end(), C.StableId) != SeenIds.end())
            {
                OutTx.Code = "DUPLICATE_CHILD"; return false;
            }
            if (std::find(ActiveIds.begin(), ActiveIds.end(), C.StableId) != ActiveIds.end())
            {
                OutTx.Code = "DUPLICATE_ACTIVE_ID"; return false;
            }
            SeenIds.push_back(C.StableId);
            ChildMass += C.MassKg;
        }
        FSmsFragment ParentCopy;
        bool bHasParent = false;
        for (std::size_t I = 0; I < ActiveFragments.size(); ++I)
        {
            if (ActiveFragments[I].StableId == ParentId)
            {
                ParentCopy = ActiveFragments[I]; bHasParent = true; break;
            }
        }
        if (bHasParent && ParentCopy.MassKg > 0.0)
        {
            if (std::fabs(ChildMass - ParentCopy.MassKg) > 1e-9 * std::max(1.0, ParentCopy.MassKg))
            {
                OutTx.Code = "MASS_MISMATCH"; return false;
            }
        }
        // Commit atomically: one revision, no partial mutation.
        OutTx.bCommitted = true;
        OutTx.NewRevision = Revision + 1;
        OutTx.Code = "COMMITTED";
        OutTx.Children = Children;
        OutTx.RetiredParents.push_back(ParentId);
        if (bHasParent) OutTx.RestoredParents.push_back(ParentCopy);
        ActiveIds.erase(ParentIt);
        for (std::size_t I = 0; I < ActiveFragments.size(); ++I)
        {
            if (ActiveFragments[I].StableId == ParentId)
            {
                ActiveFragments.erase(ActiveFragments.begin() + static_cast<std::ptrdiff_t>(I));
                break;
            }
        }
        for (const FSmsFragment& C : Children)
        {
            ActiveIds.push_back(C.StableId);
            ActiveFragments.push_back(C);
        }
        Revision = OutTx.NewRevision;
        OutRevision = Revision;
        return true;
    }

    bool FSmsFragmentRegistry::Rollback(const FSmsSplitTransaction& Tx)
    {
        if (!Tx.bCommitted || Revision != Tx.NewRevision) return false;
        for (const FSmsFragment& C : Tx.Children)
        {
            ActiveIds.erase(std::remove(ActiveIds.begin(), ActiveIds.end(), C.StableId), ActiveIds.end());
            for (std::size_t I = 0; I < ActiveFragments.size(); ++I)
            {
                if (ActiveFragments[I].StableId == C.StableId)
                {
                    ActiveFragments.erase(ActiveFragments.begin() + static_cast<std::ptrdiff_t>(I));
                    break;
                }
            }
        }
        for (const FSmsFragment& P : Tx.RestoredParents)
        {
            if (std::find(ActiveIds.begin(), ActiveIds.end(), P.StableId) == ActiveIds.end())
            {
                ActiveIds.push_back(P.StableId);
                ActiveFragments.push_back(P);
            }
        }
        Revision = Tx.BaseRevision;
        return true;
    }
}
