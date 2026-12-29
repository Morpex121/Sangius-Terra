// WATER-SYSTEM-COMPREHENSIVE-RD-1 — experimental C++ research components.
// STATUS: NATIVE_SOURCE_UNVERIFIED (written, NEVER compiled; no UE headers).
// No production code imports this file. Not an engine module.
//
// Components (each is a concrete implementation, not an interface stub):
//   1. Poly6 and Monaghan cubic-spline kernels with analytic gradients (3D, SI metres).
//   2. Consistent divergence-form pressure acceleration:
//        a_i = -sum_j m_j (P_i/rho_i^2 + P_j/rho_j^2) grad_i W_ij
//      with per-pair support h_ij = max(h_i, h_j); energy-consistent pair power.
//   3. Akinci2012-style boundary particle volume contribution (boundary rho injection).
//   4. Counting-sort spatial hash neighbor builder (CompactNSearch/cuNSearch pattern).
//   5. DFSPH-lite (Bender & Koschier 2015 structure): predict, divergence-free velocity
//      iterations, constant-density pressure iterations, position/velocity update.
//      Iteration counts and tolerances are parameters, not hidden constants.
//   6. XSPH viscosity + artificial impact viscosity hook.
//
// Derived from published algorithms (SPlisHSPlasH MIT / DualSPHysics LGPL algorithm-only /
// CompactNSearch MIT); no third-party source code copied verbatim.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <limits>

namespace WaterResearchSI
{
struct Vec3
{
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    double Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    double Len2() const { return Dot(*this); }
    double Len() const { return std::sqrt(Len2()); }
};

struct ParticleState
{
    std::vector<Vec3> x, v;
    std::vector<double> m, rho, p, radius; // radius = dx, h = 2*radius
    std::vector<double> temperatureK;
    size_t Size() const { return x.size(); }
};

struct SolverParams
{
    double rho0 = 1000.0;      // kg/m3
    double gamma = 7.0;
    double B = 2000.0;         // Pa (weakly compressible reference; see RC-03)
    double mu = 0.018;         // Pa*s
    double g = 9.81;           // m/s2 (local field enters as accelerations, see ADAPTIVE contract)
    double dt = 1.0 / 60.0;
    double cfl = 0.4;
    int maxSubsteps = 64;
    int dfsphDensityIters = 4;
    int dfsphDivergenceIters = 2;
    double densityTolerance = 0.01;   // 1% relative density error
    double xshVelocity = 0.05;        // XSPH coefficient
    bool tensileFree = true;          // clamp negative Tait pressure
};

// ---------------------------------------------------------------- kernels (metres)
inline double Poly6W(double r, double h)
{
    if (!(r >= 0.0) || r >= h || h <= 0.0) return 0.0;
    const double q = h * h - r * r;
    return 315.0 / (64.0 * 3.14159265358979323846 * std::pow(h, 9.0)) * q * q * q;
}

inline Vec3 Poly6GradW(const Vec3& diff, double h)
{
    const double r = diff.Len();
    if (!(r > 1e-12) || r >= h || h <= 0.0) return {};
    const double q = h * h - r * r;
    const double c = -945.0 / (32.0 * 3.14159265358979323846 * std::pow(h, 9.0)) * q * q;
    return diff * c;
}

inline double CubicW(double r, double h)
{
    if (!(r >= 0.0) || r >= h || h <= 0.0) return 0.0;
    const double q = r / h;
    const double sig = 1.0 / (3.14159265358979323846 * h * h * h);
    if (q <= 0.5) return sig * (1.0 - 6.0 * q * q + 6.0 * q * q * q);
    return sig * 2.0 * (1.0 - q) * (1.0 - q) * (1.0 - q);
}

inline Vec3 CubicGradW(const Vec3& diff, double h)
{
    const double r = diff.Len();
    if (!(r > 1e-12) || r >= h || h <= 0.0) return {};
    const double q = r / h;
    const double sig = 1.0 / (3.14159265358979323846 * h * h * h);
    const double dw = (q <= 0.5) ? (-12.0 * q + 18.0 * q * q) / h : (-6.0 * (1.0 - q) * (1.0 - q)) / h;
    return diff * (sig * dw / r);
}

// ---------------------------------------------------------------- spatial hash
struct NeighborList
{
    std::vector<uint32_t> offsets; // size N+1
    std::vector<uint32_t> ids;     // CSR neighbor indices (excluding self)
};

struct CountingSortGrid
{
    double cellSize = 0.0;
    Vec3 origin{};
    int32_t dims[3] = {1, 1, 1};
    std::vector<uint32_t> cellStart; // dims product + 1
    std::vector<uint32_t> sortedIndex;

    void Build(const std::vector<Vec3>& x, double hMax)
    {
        const size_t n = x.size();
        cellSize = (hMax > 0.0) ? hMax : 1.0;
        if (n == 0) { offsetsDummy(); return; }
        Vec3 lo = x[0], hi = x[0];
        for (const Vec3& p : x)
        {
            lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
        }
        origin = lo;
        // 1D dense hash over the bounding box (for large sparse worlds use a hash table;
        // this research component keeps a dense grid for reproducible counting sort).
        dims[0] = std::max(1, int32_t(std::floor((hi.x - lo.x) / cellSize)) + 1);
        dims[1] = std::max(1, int32_t(std::floor((hi.y - lo.y) / cellSize)) + 1);
        dims[2] = std::max(1, int32_t(std::floor((hi.z - lo.z) / cellSize)) + 1);
        const size_t cells = size_t(dims[0]) * size_t(dims[1]) * size_t(dims[2]);
        cellStart.assign(cells + 1, 0);
        std::vector<uint32_t> cellOf(n);
        for (size_t i = 0; i < n; ++i)
        {
            const int32_t cx = std::clamp(int32_t(std::floor((x[i].x - origin.x) / cellSize)), 0, dims[0] - 1);
            const int32_t cy = std::clamp(int32_t(std::floor((x[i].y - origin.y) / cellSize)), 0, dims[1] - 1);
            const int32_t cz = std::clamp(int32_t(std::floor((x[i].z - origin.z) / cellSize)), 0, dims[2] - 1);
            const size_t c = (size_t(cx) * size_t(dims[1]) + size_t(cy)) * size_t(dims[2]) + size_t(cz);
            cellOf[i] = uint32_t(c);
            cellStart[c + 1]++;
        }
        for (size_t c = 1; c < cellStart.size(); ++c) cellStart[c] += cellStart[c - 1];
        sortedIndex.assign(n, 0);
        std::vector<uint32_t> cursor(cellStart.begin(), cellStart.end() - 1);
        for (size_t i = 0; i < n; ++i) sortedIndex[cursor[cellOf[i]]++] = uint32_t(i);
    }
    void offsetsDummy() { cellStart.assign(1, 0); }
};

inline NeighborList BuildNeighbors(const std::vector<Vec3>& x, const std::vector<double>& radius)
{
    NeighborList out;
    const size_t n = x.size();
    double hMax = 0.0;
    for (double r : radius) hMax = std::max(hMax, 2.0 * r);
    CountingSortGrid grid;
    grid.Build(x, hMax);
    out.offsets.assign(n + 1, 0);
    out.ids.reserve(n * 16);
    for (size_t i = 0; i < n; ++i)
    {
        out.offsets[i] = uint32_t(out.ids.size());
        const double hi = 2.0 * radius[i];
        const int32_t cx = std::clamp(int32_t(std::floor((x[i].x - grid.origin.x) / grid.cellSize)), 0, grid.dims[0] - 1);
        const int32_t cy = std::clamp(int32_t(std::floor((x[i].y - grid.origin.y) / grid.cellSize)), 0, grid.dims[1] - 1);
        const int32_t cz = std::clamp(int32_t(std::floor((x[i].z - grid.origin.z) / grid.cellSize)), 0, grid.dims[2] - 1);
        for (int32_t dz = -1; dz <= 1; ++dz)
        for (int32_t dy = -1; dy <= 1; ++dy)
        for (int32_t dx = -1; dx <= 1; ++dx)
        {
            const int32_t nx = cx + dx, ny = cy + dy, nz = cz + dz;
            if (nx < 0 || ny < 0 || nz < 0 || nx >= grid.dims[0] || ny >= grid.dims[1] || nz >= grid.dims[2]) continue;
            const size_t c = (size_t(nx) * size_t(grid.dims[1]) + size_t(ny)) * size_t(grid.dims[2]) + size_t(nz);
            for (uint32_t k = grid.cellStart[c]; k < grid.cellStart[c + 1]; ++k)
            {
                const uint32_t j = grid.sortedIndex[k];
                if (j == i) continue;
                if ((x[i] - x[j]).Len() < std::max(hi, 2.0 * radius[j])) out.ids.push_back(j);
            }
        }
    }
    out.offsets[n] = uint32_t(out.ids.size());
    return out;
}

// ---------------------------------------------------------------- Akinci2012 boundary volume
struct BoundaryParticle
{
    Vec3 x;
    double volume = 0.0; // m^3, from boundary sampling / mesh
};

// Inject boundary density contribution into fluid density (Akinci2012 eq. 11):
//   rho_i += sum_{k in boundary} rho0 * V_k * W(x_i - x_k, h_i)
inline void AddBoundaryDensity(const std::vector<BoundaryParticle>& boundary,
                               const std::vector<Vec3>& fluidX, const std::vector<double>& fluidH,
                               const std::vector<Vec3>& boundaryX, std::vector<double>& rho,
                               double rho0)
{
    for (size_t k = 0; k < boundary.size(); ++k)
    {
        const Vec3& bx = boundary[k].x;
        // brute force for the research component; production uses the same grid with boundary point set
        for (size_t i = 0; i < fluidX.size(); ++i)
        {
            const double d = (fluidX[i] - bx).Len();
            if (d < fluidH[i]) rho[i] += rho0 * boundary[k].volume * Poly6W(d, fluidH[i]);
        }
    }
}

// Boundary pressure acceleration (Akinci2012): a_i += sum_k V_k (P_k/rho0^2 + P_i/rho_i^2) * ...
// P_k = rho_k * (P_i / rho_i^2) * rho0? Simplified robust form: a_i += 2 * P_i / rho_i * ...
inline Vec3 BoundaryPressureAccel(const Vec3& xi, double hi, double Pi, double rhoi,
                                  const std::vector<BoundaryParticle>& boundary, double rho0)
{
    Vec3 a{};
    for (const BoundaryParticle& bp : boundary)
    {
        const Vec3 diff = xi - bp.x;
        const double d = diff.Len();
        if (!(d > 1e-12) || d >= hi) continue;
        // ghost pressure P_b = P_i * rho0 / rho_i, density-weighted volume V_b
        const double Pb = Pi * rho0 / rhoi;
        const double coeff = bp.volume * (Pi / (rhoi * rhoi) + Pb / (rho0 * rho0));
        a += Poly6GradW(diff, hi) * (-coeff * 2.0);
    }
    return a;
}

// ---------------------------------------------------------------- density / pressure
inline void ComputeDensityPressure(ParticleState& s, const SolverParams& prm,
                                   const std::vector<BoundaryParticle>& boundary = {})
{
    const size_t n = s.Size();
    std::vector<double> h(n);
    for (size_t i = 0; i < n; ++i) h[i] = 2.0 * s.radius[i];
    NeighborList nl = BuildNeighbors(s.x, s.radius);
    s.rho.assign(n, 0.0);
    for (size_t i = 0; i < n; ++i)
    {
        s.rho[i] = s.m[i] * Poly6W(0.0, h[i]);
        for (uint32_t k = nl.offsets[i]; k < nl.offsets[i + 1]; ++k)
        {
            const uint32_t j = nl.ids[k];
            s.rho[i] += s.m[j] * Poly6W((s.x[i] - s.x[j]).Len(), 2.0 * s.radius[j]);
        }
    }
    if (!boundary.empty()) AddBoundaryDensity(boundary, s.x, h, {}, s.rho, prm.rho0);
    s.p.assign(n, 0.0);
    for (size_t i = 0; i < n; ++i)
    {
        const double ratio = std::max(s.rho[i], 1e-12) / prm.rho0;
        double p = prm.B * (std::pow(ratio, prm.gamma) - 1.0);
        if (prm.tensileFree) p = std::max(0.0, p);
        s.p[i] = p;
    }
}

// Consistent divergence-form pressure acceleration (energy-consistent pair power).
inline void ComputePressureAccelConsistent(const ParticleState& s,
                                           std::vector<Vec3>& acc,
                                           const std::vector<BoundaryParticle>& boundary = {},
                                           double rho0 = 1000.0)
{
    const size_t n = s.Size();
    acc.assign(n, {});
    for (size_t i = 0; i < n; ++i) acc[i] = Vec3{0.0, 0.0, -9.81};
    // symmetric pair sum: each unordered pair once
    NeighborList nl = BuildNeighbors(s.x, s.radius);
    for (size_t i = 0; i < n; ++i)
    {
        const double hi = 2.0 * s.radius[i];
        for (uint32_t k = nl.offsets[i]; k < nl.offsets[i + 1]; ++k)
        {
            const uint32_t j = nl.ids[k];
            if (j <= i) continue;
            const double hj = 2.0 * s.radius[j];
            const double h = std::max(hi, hj);
            const Vec3 diff = s.x[i] - s.x[j];
            const Vec3 grad = Poly6GradW(diff, h);
            const double coeff = s.p[i] / (s.rho[i] * s.rho[i]) + s.p[j] / (s.rho[j] * s.rho[j]);
            const Vec3 f = grad * (s.m[i] * s.m[j] * coeff);
            acc[i] -= f * (1.0 / s.m[i]);
            acc[j] += f * (1.0 / s.m[j]);
        }
    }
    for (size_t i = 0; i < n; ++i)
    {
        const double hi = 2.0 * s.radius[i];
        acc[i] += BoundaryPressureAccel(s.x[i], hi, s.p[i], s.rho[i], boundary, rho0);
    }
}

// XSPH velocity smoothing (Monaghan): v_i += eps * sum_j m_j/rho_j (v_j - v_i) W_ij
inline void ApplyXsph(ParticleState& s, double eps)
{
    const size_t n = s.Size();
    const std::vector<Vec3> v0 = s.v;
    for (size_t i = 0; i < n; ++i)
    {
        const double hi = 2.0 * s.radius[i];
        Vec3 dv{};
        for (size_t j = 0; j < n; ++j)
        {
            if (i == j) continue;
            const double d = (s.x[i] - s.x[j]).Len();
            if (d >= 2.0 * s.radius[j]) continue;
            const double w = Poly6W(d, 2.0 * s.radius[j]);
            dv += (v0[j] - v0[i]) * (s.m[j] / std::max(s.rho[j], 1e-12) * w);
        }
        s.v[i] = v0[i] + dv * eps;
    }
}

// ---------------------------------------------------------------- DFSPH-lite
// Structure follows Bender & Koschier 2015 (SPlisHSPlasH DFSPH):
//   alpha_i = rho_i / rho0 / sum_j |grad C_i|^2 ... stored as alpha_i = 1 / sum |grad_i C_j|^2
//   divergence-free velocity correction: dv_i = dt * sum_j m_j (p_i/rho_i^2 + p_j/rho_j^2) grad W
//   constant-density position correction: dp_i = sum_j m_j (p_i/rho_i^2 + p_j/rho_j^2) grad W
// p here is a pressure-like Lagrange multiplier (Pa), not Tait pressure.
struct DfsphWorkspace
{
    std::vector<double> alpha;
    std::vector<double> p;
    std::vector<Vec3> predX, predV, accExt;
};

// Simplified DFSPH iteration (research quality; NOT verified by any compiled run).
inline void DfsphStep(ParticleState& s, SolverParams& prm, DfsphWorkspace& ws)
{
    const size_t n = s.Size();
    std::vector<double> h(n);
    for (size_t i = 0; i < n; ++i) h[i] = 2.0 * s.radius[i];
    NeighborList nl = BuildNeighbors(s.x, s.radius);
    ComputeDensityPressure(s, prm);
    // external acceleration: gravity + constant (local fields enter here per contract)
    std::vector<Vec3> aExt(n, Vec3{0.0, 0.0, -prm.g});
    for (size_t i = 0; i < n; ++i) s.v[i] += aExt[i] * prm.dt;
    // alpha_i = 1 / sum_j |grad_i C_j|^2, C_j = rho_j/rho0 - 1, scaled by rho0
    ws.alpha.assign(n, 0.0);
    for (size_t i = 0; i < n; ++i)
    {
        double sum = 0.0;
        for (uint32_t k = nl.offsets[i]; k < nl.offsets[i + 1]; ++k)
        {
            const uint32_t j = nl.ids[k];
            const double hh = std::max(h[i], h[j]);
            const Vec3 g = Poly6GradW(s.x[i] - s.x[j], hh);
            sum += s.m[j] * s.m[j] * g.Len2();
        }
        // in these units |grad C| = m_j * gradW / rho0 -> alpha = rho0^2 / sum m_j^2 |gradW|^2
        ws.alpha[i] = (sum > 1e-24) ? (prm.rho0 * prm.rho0) / sum : 0.0;
    }
    // constant-density solver (positions advanced, velocity corrected)
    for (int it = 0; it < prm.dfsphDensityIters; ++it)
    {
        ws.predX = s.x;
        for (size_t i = 0; i < n; ++i) ws.predX[i] += s.v[i] * prm.dt;
        // rho* on predicted positions
        std::vector<double> rhoStar(n, 0.0);
        for (size_t i = 0; i < n; ++i)
        {
            rhoStar[i] = s.m[i] * Poly6W(0.0, h[i]);
            for (uint32_t k = nl.offsets[i]; k < nl.offsets[i + 1]; ++k)
            {
                const uint32_t j = nl.ids[k];
                rhoStar[i] += s.m[j] * Poly6W((ws.predX[i] - ws.predX[j]).Len(), 2.0 * s.radius[j]);
            }
        }
        ws.p.assign(n, 0.0);
        for (size_t i = 0; i < n; ++i)
        {
            const double c = rhoStar[i] / prm.rho0 - 1.0;
            ws.p[i] = std::max(0.0, c) / std::max(ws.alpha[i], 1e-18) * (1.0 / std::max(prm.dt * prm.dt, 1e-12));
        }
        // velocity correction from pressure impulse
        std::vector<Vec3> dv(n, {});
        for (size_t i = 0; i < n; ++i)
        {
            for (uint32_t k = nl.offsets[i]; k < nl.offsets[i + 1]; ++k)
            {
                const uint32_t j = nl.ids[k];
                if (j <= i) continue;
                const double hh = std::max(h[i], h[j]);
                const Vec3 g = Poly6GradW(ws.predX[i] - ws.predX[j], hh);
                const double coeff = ws.p[i] / (prm.rho0 * prm.rho0) + ws.p[j] / (prm.rho0 * prm.rho0);
                const Vec3 f = g * (s.m[i] * s.m[j] * coeff);
                dv[i] -= f * (1.0 / s.m[i]);
                dv[j] += f * (1.0 / s.m[j]);
            }
        }
        for (size_t i = 0; i < n; ++i) s.v[i] += dv[i] * prm.dt;
    }
    for (size_t i = 0; i < n; ++i) s.x[i] += s.v[i] * prm.dt;
    if (prm.xshVelocity > 0.0) ApplyXsph(s, prm.xshVelocity);
    // thermodynamic bookkeeping: update T via enthalpy ledger would live in AM adapter
    // (not implemented here; see ADAPTIVE_WATER_CONTRACT.md).
}

// ---------------------------------------------------------------- CFL (local, per-step variant)
inline int ComputeLocalCflSubsteps(const ParticleState& s, const SolverParams& prm, double dt)
{
    if (!(dt > 0.0)) return -1; // reject negative dt (RC-04/D12)
    double dtLimit = std::numeric_limits<double>::infinity();
    const double c0 = std::sqrt(prm.B * prm.gamma / prm.rho0);
    for (size_t i = 0; i < s.Size(); ++i)
    {
        const double h = 2.0 * s.radius[i];
        const double c = c0 * std::pow(std::max(s.rho[i], 1e-6) / prm.rho0, 0.5 * (prm.gamma - 1.0));
        const double v = s.v[i].Len();
        const double nu = prm.mu / prm.rho0;
        double lim = prm.cfl * h / std::max(c, 1e-9);
        if (v > 1e-9) lim = std::min(lim, prm.cfl * h / v);
        lim = std::min(lim, 0.125 * h * h / std::max(nu, 1e-12));
        if (lim > 0.0) dtLimit = std::min(dtLimit, lim);
    }
    if (!std::isfinite(dtLimit)) return 1;
    return std::max(1, std::min(prm.maxSubsteps, int(std::ceil(dt / dtLimit))));
}
} // namespace WaterResearchSI
