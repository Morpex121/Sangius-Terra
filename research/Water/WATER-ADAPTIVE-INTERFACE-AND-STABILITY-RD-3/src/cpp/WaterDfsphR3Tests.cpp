// WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — research C++ fixtures and mutation controls.
// STATUS: NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN, TEST_EXECUTION_NOT_RUN.
// Not an UE automation test (no UE headers); mirrors frozen RD-3 CPU criteria.
#include "WaterDfsphR3.h"
#include "WaterTransferLedger.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using namespace WaterDfsphR3;
using namespace WaterAdaptive;

namespace
{
int gFailures = 0;
void Check(bool bCond, const char* Name)
{
    if (!bCond) { ++gFailures; std::printf("FAIL %s\n", Name); }
    else std::printf("PASS %s\n", Name);
}

FCoreDfsphR3 MakeColumn(int nx, int ny, int nz, double Dx)
{
    FCoreDfsphR3 C;
    C.Params.SmoothingH = Dx;
    C.Params.MaxSubstepDt = 1.0 / 240.0;
    C.Params.Variant.BoundaryPressureFactor = 1.0;
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            for (int k = 0; k < nz; ++k)
            {
                FParticle P;
                P.Pos = {(i + 1) * Dx, (j + 1) * Dx, (k + 1) * Dx};
                P.MassKg = 1000.0 * Dx * Dx * Dx;
                P.VolumeM3 = Dx * Dx * Dx;
                C.Particles.push_back(P);
            }
    // Two boundary layers on box walls (regular lattice specialization V_b = dx^3).
    const double XMax = (nx + 1) * Dx, YMax = (ny + 1) * Dx, ZMax = 1.0;
    for (int layer = 0; layer < 2; ++layer)
    {
        const double Off = layer * Dx;
        for (int iy = -1; iy <= ny + 1; ++iy)
            for (int iz = -1; iz <= nz + 1; ++iz)
            {
                FBoundaryParticle P; P.VolumeM3 = Dx * Dx * Dx;
                P.Pos = {-Off, iy * Dx, iz * Dx}; C.Boundary.push_back(P);
                P.Pos = {XMax + Off, iy * Dx, iz * Dx}; C.Boundary.push_back(P);
            }
        for (int ix = -1; ix <= nx + 1; ++ix)
            for (int iz = -1; iz <= nz + 1; ++iz)
            {
                FBoundaryParticle P; P.VolumeM3 = Dx * Dx * Dx;
                P.Pos = {ix * Dx, -Off, iz * Dx}; C.Boundary.push_back(P);
                P.Pos = {ix * Dx, YMax + Off, iz * Dx}; C.Boundary.push_back(P);
            }
        for (int ix = -1; ix <= nx + 1; ++ix)
            for (int iy = -1; iy <= ny + 1; ++iy)
            {
                FBoundaryParticle P; P.VolumeM3 = Dx * Dx * Dx;
                P.Pos = {ix * Dx, iy * Dx, -Off}; C.Boundary.push_back(P);
            }
    }
    return C;
}

void TestHydrostaticFixture()
{
    FCoreDfsphR3 C = MakeColumn(3, 3, 3, 0.02);
    FNeighborCSR Nb; std::vector<Vec3> Gf, Gb;
    EStatus St = C.BuildNeighbors(Nb, Gf, Gb);
    Check(St == EStatus::Ok, "neighbors_ok");
    FStepResult R;
    St = C.StepOuter(1.0 / 240.0, R, 0.0);
    Check(St == EStatus::Ok, "step_ok");
    Check(std::isfinite(C.Particles[0].Pos.x), "finite_after_step");
    // Mass/volume conservation under step (no transfer allowed inside solver).
    double M = 0.0; for (const auto& P : C.Particles) M += P.MassKg;
    Check(std::fabs(M - 27.0 * 1000.0 * 8e-6) < 1e-12, "mass_conserved");
}

void TestNegativeInputs()
{
    FCoreDfsphR3 C = MakeColumn(2, 2, 2, 0.02);
    FStepResult R;
    Check(C.StepOuter(-1.0, R, 0.0) == EStatus::InvalidInput, "negative_dt_rejected");
    C.Params.SmoothingH = 0.0;
    Check(C.StepOuter(1.0 / 60.0, R, 0.0) == EStatus::InvalidH, "zero_h_rejected");
    FCoreDfsphR3 C2 = MakeColumn(2, 2, 2, 0.02);
    C2.ExternalAccel.Fn = [](const std::vector<FParticle>& Parts, double, std::vector<Vec3>& Out) {
        Out.assign(Parts.size(), Vec3{0, 0, std::numeric_limits<double>::quiet_NaN()});
    };
    FStepResult R2;
    Check(C2.StepOuter(1.0 / 60.0, R2, 0.0) == EStatus::NonFiniteField, "nonfinite_field_rejected");
    Check(std::isfinite(C2.Particles[0].Pos.x) && C2.Particles[0].Vel.Len() == 0.0, "state_unchanged_on_field_reject");
    FCoreDfsphR3 C3 = MakeColumn(2, 2, 2, 0.02);
    C3.Particles[0].MassKg = 0.0;
    FStepResult R3;
    Check(C3.StepOuter(1.0 / 60.0, R3, 0.0) == EStatus::InvalidMass, "zero_mass_rejected");
}

void TestTransferLedger()
{
    FTransferLedger L;
    FRegion A; A.RegionId = 1; A.StableId = "rest"; A.MassKg = 2.0; A.EnthalpyJ = 2000.0;
    A.VolumeM3 = 2e-3; A.Species = {{"water", 2.0}};
    FRegion B; B.RegionId = 2; B.StableId = "patch"; B.Owner = ERepresentation::DfsphPatch;
    L.Regions[1] = A; L.Regions[2] = B;
    FTransferPlan In; In.EventId = "ev1"; In.Src = 1; In.Dst = 2; In.MassKg = 0.5;
    In.MomentumKgMS = {0.1, 0.0, 0.0}; In.EnthalpyJ = 500.0; In.VolumeM3 = 5e-4;
    In.Species = {{"water", 0.5}}; In.bCheckEpoch = true; In.ExpectedEpoch = 0;
    FTransferPlan P;
    auto PRes = L.Plan(In, P);
    Check(PRes.bOk, "plan_ok");
    auto CRes = L.Commit(P);
    Check(CRes.bOk, "commit_ok");
    Check(std::fabs(L.Regions[1].MassKg - 1.5) < 1e-15 && std::fabs(L.Regions[2].MassKg - 0.5) < 1e-15, "mass_conserved");
    auto CRes2 = L.Commit(P);
    Check(!CRes2.bOk && CRes2.Reason == "DUPLICATE_EVENT", "duplicate_rejected");
    FTransferPlan InStale = In; InStale.EventId = "ev2"; InStale.ExpectedEpoch = 0;
    FTransferPlan PStale;
    auto SRes = L.Plan(InStale, PStale);
    Check(!SRes.bOk && SRes.Reason == "STALE_EPOCH", "stale_epoch_rejected");
    FTransferPlan InBig = In; InBig.EventId = "ev3"; InBig.MassKg = 100.0; InBig.bCheckEpoch = false;
    FTransferPlan PBig;
    L.Plan(InBig, PBig);
    Check(!L.Commit(PBig).bOk, "overdraw_rejected");
    Check(ShallowApplicable(0.5, 50.0, {0, 0, -9.81}, {0, 0, 1}), "shallow_applicable");
    Check(!ShallowApplicable(0.5, 50.0, {0, 0, 9.81}, {0, 0, 1}), "inverted_gravity_rejected");
    Check(!ShallowApplicable(20.0, 50.0, {0, 0, -9.81}, {0, 0, 1}), "deep_basin_rejected");
}

void TestMutations()
{
    // Mutation controls (expected to be detected by independent oracles).
    FCoreDfsphR3 C = MakeColumn(3, 3, 3, 0.02);
    FNeighborCSR Nb; std::vector<Vec3> Gf, Gb;
    C.BuildNeighbors(Nb, Gf, Gb);
    std::vector<double> Rho, Factor;
    // baseline density near rho0 at center
    C.ComputeDensityAndFactor(Nb, Rho, Factor);
    Check(std::fabs(Rho[0] - 1000.0) < 1.0, "closed_box_density_rho0");
    // disable boundary: density must drop -> oracle catches
    FCoreDfsphR3 NoB = C; NoB.Boundary.clear();
    FNeighborCSR Nb2; std::vector<Vec3> Gf2, Gb2;
    NoB.BuildNeighbors(Nb2, Gf2, Gb2);
    std::vector<double> Rho2, Factor2;
    NoB.ComputeDensityAndFactor(Nb2, Rho2, Factor2);
    Check(std::fabs(Rho2[0] - 1000.0) > 100.0, "disable_boundary_caught");
    // pair symmetry: Accel constructed via PressureAccel with uniform p should sum m*a == 0
    // (boundary excluded for this oracle: use interior-only box without boundary)
    FCoreDfsphR3 Free;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k)
    {
        FParticle P; P.Pos = {(i + 1) * 0.02, (j + 1) * 0.02, (k + 1) * 0.02};
        P.MassKg = 8e-6; P.VolumeM3 = 8e-6; Free.Particles.push_back(P);
    }
    FNeighborCSR NbF; std::vector<Vec3> GfF, GbF;
    Free.BuildNeighbors(NbF, GfF, GbF);
    std::vector<double> Pvec(Free.Particles.size(), 1.0);
    std::vector<Vec3> A;
    Free.PressureAccel(NbF, GfF, GbF, Pvec, A);
    Vec3 SumP{};
    for (std::size_t i = 0; i < Free.Particles.size(); ++i) SumP += A[i] * Free.Particles[i].MassKg;
    Check(SumP.Len() < 1e-12, "pair_symmetry_momentum_zero");
}
} // namespace

int main()
{
    TestHydrostaticFixture();
    TestNegativeInputs();
    TestTransferLedger();
    TestMutations();
    std::printf("TOTAL_FAILURES=%d\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
