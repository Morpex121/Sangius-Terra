#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace SmsNative
{
    void SmsComponentsFull(int N, const std::vector<std::pair<int, int>>& Edges,
        std::vector<int>& OutLabels, int& OutCount);
    std::vector<int> SmsCanonicalPartition(const std::vector<int>& Labels);

    class FSmsLocalGraphConnectivity
    {
    public:
        int N = 0;
        std::vector<std::vector<int>> Adj;
        std::vector<int> Comp;
        int NComp = 0;
        int NextLabel = 0;
        long long LocalWorkNodes = 0;
        long long RemoveCalls = 0;

        FSmsLocalGraphConnectivity() = default;
        FSmsLocalGraphConnectivity(int InN, const std::vector<std::pair<int, int>>& Edges);
        bool RemoveEdge(int U, int V);
        std::vector<int> Canonical() const { return SmsCanonicalPartition(Comp); }
    private:
        std::vector<int> MarkU, MarkV;
        int Stamp = 0;
        bool HasEdge(int U, int V) const;
    };

    void SmsVoxelFullComponents(int Nx, int Ny, int Nz, const std::vector<std::uint8_t>& Active,
        std::vector<int>& OutLabels, int& OutCount);

    class FSmsLocalVoxelConnectivity
    {
    public:
        int Nx = 0, Ny = 0, Nz = 0;
        std::vector<std::uint8_t> Active;
        std::vector<int> Comp;
        int NComp = 0;
        int NextLabel = 0;
        long long LocalWorkNodes = 0;
        int RemoveEvents = 0;

        FSmsLocalVoxelConnectivity() = default;
        FSmsLocalVoxelConnectivity(int InNx, int InNy, int InNz, const std::vector<std::uint8_t>& Mask);
        int Idx(int X, int Y, int Z) const { return (X * Ny + Y) * Nz + Z; }
        bool IsActive(int X, int Y, int Z) const { return Active[static_cast<std::size_t>(Idx(X, Y, Z))] != 0; }
        bool Remove(int X, int Y, int Z);
        std::vector<int> Canonical() const;
    private:
        std::vector<int> Nbrs(int X, int Y, int Z) const;
    };
}
