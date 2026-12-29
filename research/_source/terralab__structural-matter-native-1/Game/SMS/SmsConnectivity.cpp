#include "SMS/SmsConnectivity.h"

#include <algorithm>
#include <deque>
#include <map>

namespace SmsNative
{
    namespace
    {
        int SmsFind(std::vector<int>& Parent, int A)
        {
            while (Parent[static_cast<std::size_t>(A)] != A)
            {
                Parent[static_cast<std::size_t>(A)] = Parent[static_cast<std::size_t>(Parent[static_cast<std::size_t>(A)])];
                A = Parent[static_cast<std::size_t>(A)];
            }
            return A;
        }
    }

    void SmsComponentsFull(int N, const std::vector<std::pair<int, int>>& Edges,
        std::vector<int>& OutLabels, int& OutCount)
    {
        OutLabels.assign(static_cast<std::size_t>(N), -1);
        OutCount = 0;
        std::vector<int> Parent(static_cast<std::size_t>(N));
        for (int I = 0; I < N; ++I) Parent[static_cast<std::size_t>(I)] = I;
        for (const std::pair<int, int>& E : Edges)
        {
            if (E.first < 0 || E.second < 0 || E.first >= N || E.second >= N) continue;
            const int A = SmsFind(Parent, E.first), B = SmsFind(Parent, E.second);
            if (A != B)
            {
                if (A < B) Parent[static_cast<std::size_t>(B)] = A;
                else Parent[static_cast<std::size_t>(A)] = B;
            }
        }
        std::map<int, int> Mapping;
        for (int I = 0; I < N; ++I)
        {
            const int R = SmsFind(Parent, I);
            auto It = Mapping.find(R);
            if (It == Mapping.end())
            {
                Mapping[R] = OutCount;
                OutLabels[static_cast<std::size_t>(I)] = OutCount;
                ++OutCount;
            }
            else
            {
                OutLabels[static_cast<std::size_t>(I)] = It->second;
            }
        }
    }

    std::vector<int> SmsCanonicalPartition(const std::vector<int>& Labels)
    {
        std::vector<int> Out = Labels;
        std::map<int, int> MinIndex;
        for (int I = 0; I < static_cast<int>(Labels.size()); ++I)
        {
            const int L = Labels[static_cast<std::size_t>(I)];
            if (L < 0) continue;
            auto It = MinIndex.find(L);
            if (It == MinIndex.end()) MinIndex[L] = I;
            else It->second = std::min(It->second, I);
        }
        for (int I = 0; I < static_cast<int>(Labels.size()); ++I)
        {
            const int L = Labels[static_cast<std::size_t>(I)];
            if (L >= 0) Out[static_cast<std::size_t>(I)] = MinIndex[L];
        }
        return Out;
    }

    FSmsLocalGraphConnectivity::FSmsLocalGraphConnectivity(int InN,
        const std::vector<std::pair<int, int>>& Edges)
        : N(InN), Adj(static_cast<std::size_t>(InN)), Comp(static_cast<std::size_t>(InN), -1),
        MarkU(static_cast<std::size_t>(InN), 0), MarkV(static_cast<std::size_t>(InN), 0)
    {
        for (const std::pair<int, int>& E : Edges)
        {
            if (E.first == E.second) continue;
            Adj[static_cast<std::size_t>(E.first)].push_back(E.second);
            Adj[static_cast<std::size_t>(E.second)].push_back(E.first);
        }
        for (int I = 0; I < N; ++I)
        {
            std::sort(Adj[static_cast<std::size_t>(I)].begin(), Adj[static_cast<std::size_t>(I)].end());
            Adj[static_cast<std::size_t>(I)].erase(
                std::unique(Adj[static_cast<std::size_t>(I)].begin(), Adj[static_cast<std::size_t>(I)].end()),
                Adj[static_cast<std::size_t>(I)].end());
        }
        SmsComponentsFull(N, Edges, Comp, NComp);
        int MaxLabel = -1;
        for (int C : Comp) MaxLabel = std::max(MaxLabel, C);
        NextLabel = MaxLabel + 1;
    }

    bool FSmsLocalGraphConnectivity::HasEdge(int U, int V) const
    {
        const std::vector<int>& A = Adj[static_cast<std::size_t>(U)];
        return std::binary_search(A.begin(), A.end(), V);
    }

    bool FSmsLocalGraphConnectivity::RemoveEdge(int U, int V)
    {
        ++RemoveCalls;
        if (U < 0 || V < 0 || U >= N || V >= N) return false;
        if (!HasEdge(U, V)) return false;
        auto EraseOne = [this](int A, int B)
        {
            std::vector<int>& Vec = Adj[static_cast<std::size_t>(A)];
            auto It = std::lower_bound(Vec.begin(), Vec.end(), B);
            if (It != Vec.end() && *It == B) Vec.erase(It);
        };
        EraseOne(U, V); EraseOne(V, U);
        const int CU = Comp[static_cast<std::size_t>(U)];
        if (CU != Comp[static_cast<std::size_t>(V)]) return false;
        ++Stamp;
        if (Stamp <= 0)
        {
            std::fill(MarkU.begin(), MarkU.end(), 0);
            std::fill(MarkV.begin(), MarkV.end(), 0);
            Stamp = 1;
        }
        std::vector<int> QU, QV;
        QU.push_back(U); QV.push_back(V);
        MarkU[static_cast<std::size_t>(U)] = Stamp;
        MarkV[static_cast<std::size_t>(V)] = Stamp;
        std::size_t IU = 0, IV = 0;
        bool bSplit = false;
        std::vector<int>* Exhausted = nullptr;
        while (true)
        {
            bool bProgressed = false;
            while (IU < QU.size())
            {
                const int X = QU[IU++];
                bProgressed = true;
                ++LocalWorkNodes;
                for (int Y : Adj[static_cast<std::size_t>(X)])
                {
                    if (Comp[static_cast<std::size_t>(Y)] != CU) continue;
                    if (MarkV[static_cast<std::size_t>(Y)] == Stamp) return false;
                    if (MarkU[static_cast<std::size_t>(Y)] != Stamp)
                    {
                        MarkU[static_cast<std::size_t>(Y)] = Stamp;
                        QU.push_back(Y);
                    }
                }
                if (IU >= QU.size()) { Exhausted = &QU; bSplit = true; break; }
                break;
            }
            if (bSplit) break;
            while (IV < QV.size())
            {
                const int X = QV[IV++];
                bProgressed = true;
                ++LocalWorkNodes;
                for (int Y : Adj[static_cast<std::size_t>(X)])
                {
                    if (Comp[static_cast<std::size_t>(Y)] != CU) continue;
                    if (MarkU[static_cast<std::size_t>(Y)] == Stamp) return false;
                    if (MarkV[static_cast<std::size_t>(Y)] != Stamp)
                    {
                        MarkV[static_cast<std::size_t>(Y)] = Stamp;
                        QV.push_back(Y);
                    }
                }
                if (IV >= QV.size()) { Exhausted = &QV; bSplit = true; break; }
                break;
            }
            if (bSplit) break;
            if (!bProgressed) break;
        }
        if (!bSplit || Exhausted == nullptr) return false;
        const int NewLabel = NextLabel++;
        for (int X : *Exhausted) Comp[static_cast<std::size_t>(X)] = NewLabel;
        ++NComp;
        return true;
    }

    void SmsVoxelFullComponents(int Nx, int Ny, int Nz, const std::vector<std::uint8_t>& Active,
        std::vector<int>& OutLabels, int& OutCount)
    {
        const int Total = Nx * Ny * Nz;
        OutLabels.assign(static_cast<std::size_t>(Total), -1);
        OutCount = 0;
        auto Idx = [Ny, Nz](int X, int Y, int Z) { return (X * Ny + Y) * Nz + Z; };
        const int DX[6] = {1, -1, 0, 0, 0, 0};
        const int DY[6] = {0, 0, 1, -1, 0, 0};
        const int DZ[6] = {0, 0, 0, 0, 1, -1};
        for (int X = 0; X < Nx; ++X)
        {
            for (int Y = 0; Y < Ny; ++Y)
            {
                for (int Z = 0; Z < Nz; ++Z)
                {
                    const int I0 = Idx(X, Y, Z);
                    if (Active[static_cast<std::size_t>(I0)] == 0 || OutLabels[static_cast<std::size_t>(I0)] >= 0) continue;
                    OutLabels[static_cast<std::size_t>(I0)] = OutCount;
                    std::deque<int> Q;
                    Q.push_back(I0);
                    while (!Q.empty())
                    {
                        const int C = Q.front(); Q.pop_front();
                        const int Cx = (C / (Ny * Nz));
                        const int Rem = C % (Ny * Nz);
                        const int Cy = Rem / Nz;
                        const int Cz = Rem % Nz;
                        for (int D = 0; D < 6; ++D)
                        {
                            const int XX = Cx + DX[D], YY = Cy + DY[D], ZZ = Cz + DZ[D];
                            if (XX < 0 || XX >= Nx || YY < 0 || YY >= Ny || ZZ < 0 || ZZ >= Nz) continue;
                            const int J = Idx(XX, YY, ZZ);
                            if (Active[static_cast<std::size_t>(J)] != 0 && OutLabels[static_cast<std::size_t>(J)] < 0)
                            {
                                OutLabels[static_cast<std::size_t>(J)] = OutCount;
                                Q.push_back(J);
                            }
                        }
                    }
                    ++OutCount;
                }
            }
        }
    }

    FSmsLocalVoxelConnectivity::FSmsLocalVoxelConnectivity(int InNx, int InNy, int InNz,
        const std::vector<std::uint8_t>& Mask)
        : Nx(InNx), Ny(InNy), Nz(InNz), Active(Mask)
    {
        const int Total = Nx * Ny * Nz;
        Comp.assign(static_cast<std::size_t>(Total), -1);
        if (static_cast<int>(Active.size()) != Total) Active.assign(static_cast<std::size_t>(Total), 0);
        SmsVoxelFullComponents(Nx, Ny, Nz, Active, Comp, NComp);
        int MaxLabel = -1;
        for (int C : Comp) MaxLabel = std::max(MaxLabel, C);
        NextLabel = MaxLabel + 1;
    }

    std::vector<int> FSmsLocalVoxelConnectivity::Nbrs(int X, int Y, int Z) const
    {
        std::vector<int> Out;
        const int DX[6] = {1, -1, 0, 0, 0, 0};
        const int DY[6] = {0, 0, 1, -1, 0, 0};
        const int DZ[6] = {0, 0, 0, 0, 1, -1};
        for (int D = 0; D < 6; ++D)
        {
            const int XX = X + DX[D], YY = Y + DY[D], ZZ = Z + DZ[D];
            if (XX < 0 || XX >= Nx || YY < 0 || YY >= Ny || ZZ < 0 || ZZ >= Nz) continue;
            const int I = Idx(XX, YY, ZZ);
            if (Active[static_cast<std::size_t>(I)] != 0) Out.push_back(I);
        }
        return Out;
    }

    bool FSmsLocalVoxelConnectivity::Remove(int X, int Y, int Z)
    {
        if (X < 0 || X >= Nx || Y < 0 || Y >= Ny || Z < 0 || Z >= Nz) return false;
        const int Id0 = Idx(X, Y, Z);
        if (Active[static_cast<std::size_t>(Id0)] == 0) return false;
        ++RemoveEvents;
        const int OldLabel = Comp[static_cast<std::size_t>(Id0)];
        const std::vector<int> NbrList = Nbrs(X, Y, Z);
        Active[static_cast<std::size_t>(Id0)] = 0;
        Comp[static_cast<std::size_t>(Id0)] = -1;
        if (NbrList.size() <= 1)
        {
            if (NbrList.empty()) --NComp;
            return false;
        }
        auto NbrsOf = [this](int Flat)
        {
            const int Xx = Flat / (Ny * Nz);
            const int Rem = Flat % (Ny * Nz);
            const int Yy = Rem / Nz;
            const int Zz = Rem % Nz;
            return Nbrs(Xx, Yy, Zz);
        };
        std::vector<std::uint8_t> Seen(Active.size(), 0);
        const int Start = NbrList[0];
        Seen[static_cast<std::size_t>(Start)] = 1;
        std::vector<int> Q;
        Q.push_back(Start);
        std::size_t Head = 0;
        int Reached = 1;
        while (Head < Q.size())
        {
            const int C = Q[Head++];
            ++LocalWorkNodes;
            for (int Nb : NbrsOf(C))
            {
                if (Comp[static_cast<std::size_t>(Nb)] != OldLabel) continue;
                if (!Seen[static_cast<std::size_t>(Nb)])
                {
                    Seen[static_cast<std::size_t>(Nb)] = 1;
                    Q.push_back(Nb);
                    for (int N0 : NbrList) if (Nb == N0) ++Reached;
                }
            }
            if (Reached == static_cast<int>(NbrList.size())) return false;
        }
        std::vector<std::vector<int>> Components;
        Components.push_back(Q);
        std::vector<std::uint8_t> Assigned(Active.size(), 0);
        for (int N0 : Q) Assigned[static_cast<std::size_t>(N0)] = 1;
        for (int Nb : NbrList)
        {
            if (Assigned[static_cast<std::size_t>(Nb)]) continue;
            std::vector<int> CompSet;
            CompSet.push_back(Nb);
            Assigned[static_cast<std::size_t>(Nb)] = 1;
            std::size_t J = 0;
            while (J < CompSet.size())
            {
                const int C = CompSet[J++];
                ++LocalWorkNodes;
                for (int N2 : NbrsOf(C))
                {
                    if (Comp[static_cast<std::size_t>(N2)] != OldLabel ||
                        Assigned[static_cast<std::size_t>(N2)]) continue;
                    Assigned[static_cast<std::size_t>(N2)] = 1;
                    CompSet.push_back(N2);
                }
            }
            Components.push_back(CompSet);
        }
        std::stable_sort(Components.begin(), Components.end(),
            [](const std::vector<int>& A, const std::vector<int>& B) { return A.size() > B.size(); });
        for (std::size_t C = 1; C < Components.size(); ++C)
        {
            const int NewLabel = NextLabel++;
            for (int Node : Components[C]) Comp[static_cast<std::size_t>(Node)] = NewLabel;
            ++NComp;
        }
        return true;
    }

    std::vector<int> FSmsLocalVoxelConnectivity::Canonical() const
    {
        const int Total = Nx * Ny * Nz;
        std::vector<int> Out(static_cast<std::size_t>(Total), -1);
        std::map<int, int> MinFlat;
        for (int I = 0; I < Total; ++I)
        {
            const int L = Comp[static_cast<std::size_t>(I)];
            if (L < 0) continue;
            auto It = MinFlat.find(L);
            if (It == MinFlat.end()) MinFlat[L] = I;
            else It->second = std::min(It->second, I);
        }
        for (int I = 0; I < Total; ++I)
        {
            const int L = Comp[static_cast<std::size_t>(I)];
            if (L >= 0) Out[static_cast<std::size_t>(I)] = MinFlat[L];
        }
        return Out;
    }
}
