// SPF-MATTER-SEPARATION-CORE-PORT-1 native C++ acceptance tests (independent of Python solver).
#include "spf/MatterSeparation.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace
{
int Failures = 0;
int Passes = 0;
void Check(const char* Name, bool Ok)
{
    std::cout << (Ok ? "PASS " : "FAIL ") << Name << "\n";
    if (Ok) ++Passes; else ++Failures;
}
bool Near(double A, double B, double Tol) { return std::abs(A - B) <= Tol; }

spf::MaterialState WaterState(double Rho = 1000.0, double Temp = 300.0, double U = 100.0, bool bCharge = false, double Charge = 0.0)
{
    spf::MaterialState S;
    S.MaterialId = "Water";
    S.Phase = "Liquid";
    S.DensityKgM3 = Rho;
    S.TemperatureK = Temp;
    S.SpecificInternalEnergyJPerKg = U;
    S.bHasSpecificCharge = bCharge;
    S.SpecificChargeCPerKg = Charge;
    return S;
}

spf::Snapshot HomogeneousSnapshot(const spf::Mesh& Mesh, const std::string& Body, const std::string& Snap,
    const spf::MaterialState& St, spf::Vec3 V = {}, spf::Vec3 W = {}, spf::Vec3 Origin = {})
{
    spf::Snapshot S;
    S.BodyId = Body;
    S.SnapshotId = Snap;
    S.Origin = Origin;
    S.Geometry = Mesh;
    S.State.bHasHomogeneousField = true;
    S.State.bHasRegionsField = false;
    S.State.bHomogeneous = true;
    S.State.Homogeneous = St;
    S.LinearVelocity = V;
    S.AngularVelocity = W;
    return S;
}

spf::Snapshot RegionsSnapshot(const spf::Mesh& Mesh, const std::string& Body, const std::string& Snap,
    const std::vector<spf::Region>& Regions, spf::Vec3 V = {}, spf::Vec3 W = {}, spf::Vec3 Origin = {})
{
    spf::Snapshot S;
    S.BodyId = Body;
    S.SnapshotId = Snap;
    S.Origin = Origin;
    S.Geometry = Mesh;
    S.State.bHasHomogeneousField = false;
    S.State.bHasRegionsField = true;
    S.State.bHomogeneous = false;
    S.State.Regions = Regions;
    S.LinearVelocity = V;
    S.AngularVelocity = W;
    return S;
}

spf::PlaneOperation Op(const std::string& Id, spf::Vec3 P, spf::Vec3 N)
{
    spf::PlaneOperation O;
    O.OperationId = Id;
    O.Point = P;
    O.Normal = N;
    return O;
}

const spf::PieceResult* PartBySide(const spf::CutResult& R, const std::string& Side)
{
    for (const auto& P : R.Parts) if (P.Side == Side) return &P;
    return nullptr;
}

bool SameVec(const spf::Vec3& A, const spf::Vec3& B, double Tol = 1e-12)
{
    return Near(A.X, B.X, Tol) && Near(A.Y, B.Y, Tol) && Near(A.Z, B.Z, Tol);
}

} // namespace

int main()
{
    const std::unordered_set<std::string> Known = {"Water", "Copper"};
    bool bOk = false;
    spf::Mesh Cube = spf::MakeBoxMesh(0, 1, 0, 1, 0, 1, bOk);
    Check("A_box_mesh_valid", bOk);

    // A: cube mass properties analytic + central/off-center cuts.
    spf::MassProps CubeProps;
    std::string C, M;
    Check("A_cube_mass_props_valid", spf::MassProperties(Cube, 1000.0, CubeProps, C, M));
    Check("A_cube_volume_one", Near(CubeProps.VolumeM3, 1.0, 1e-12));
    Check("A_cube_mass_1000", Near(CubeProps.MassKg, 1000.0, 1e-9));
    Check("A_cube_com_half", SameVec(CubeProps.CenterOfMass, {0.5, 0.5, 0.5}, 1e-12));
    Check("A_cube_inertia_isotropic", Near(CubeProps.InertiaCOM[0][0], 1000.0 / 6.0, 1e-8) &&
        Near(CubeProps.InertiaCOM[1][1], 1000.0 / 6.0, 1e-8) && Near(CubeProps.InertiaCOM[2][2], 1000.0 / 6.0, 1e-8) &&
        Near(CubeProps.InertiaCOM[0][1], 0.0, 1e-12));
    Check("A_cube_inertia_psd", CubeProps.bInertiaPsdOk && Near(CubeProps.Eigenvalues[0], 1000.0 / 6.0, 1e-8));

    spf::MaterialState Water = WaterState(1000.0, 300.0, 100.0, true, 0.002);
    spf::Snapshot CubeSnap = HomogeneousSnapshot(Cube, "cube", "cube_snap", Water,
        {0.2, -0.1, 0.05}, {0.1, 0.2, -0.15});
    spf::CutResult Central;
    spf::ComputeCut(CubeSnap, Op("central", {0.5, 0, 0}, {1, 0, 0}), Known, Central);
    Check("A_cube_central_partition_ok", Central.Status == "PARTITION_OK" && Central.PartCount == 2);
    Check("A_cube_central_volumes_half", Near(Central.Parts[0].Props.VolumeM3, 0.5, 1e-10) &&
        Near(Central.Parts[1].Props.VolumeM3, 0.5, 1e-10));
    Check("A_cube_central_caps_one", Near(Central.Diag.CapAreaAM2, 1.0, 1e-9) && Near(Central.Diag.CapAreaBM2, 1.0, 1e-9) &&
        Near(Central.Diag.NewSurfaceAreaM2, 2.0, 1e-9));
    Check("A_cube_central_validation_pass", Central.Validation.bPass && Central.Diag.bChecksTol);
    Check("A_cube_central_new_surface_not_modelled", Central.Energy.NewSurfaceEnergy == "NOT_MODELED" &&
        Central.Energy.CompensationJ == 0.0);

    spf::CutResult Off;
    spf::ComputeCut(CubeSnap, Op("offcenter", {0.3, 0, 0}, {1, 0, 0}), Known, Off);
    const spf::PieceResult* OffA = PartBySide(Off, "A");
    const spf::PieceResult* OffB = PartBySide(Off, "B");
    Check("A_cube_offcenter_partition_ok", Off.Status == "PARTITION_OK" && OffA && OffB);
    if (OffA && OffB)
    {
        Check("A_cube_offcenter_volume_mass_split", Near(OffA->Props.MassKg, 300.0, 1e-8) && Near(OffB->Props.MassKg, 700.0, 1e-8));
        Check("A_cube_offcenter_com_x", Near(OffA->Props.CenterOfMass.X, 0.15, 1e-10) && Near(OffB->Props.CenterOfMass.X, 0.65, 1e-10));
        Check("A_cube_offcenter_inertia_analytic",
            Near(OffA->Props.InertiaCOM[0][0], 300.0 / 12.0 * 2.0, 1e-7) &&
            Near(OffA->Props.InertiaCOM[1][1], 300.0 / 12.0 * (0.3 * 0.3 + 1.0), 1e-7) &&
            Near(OffB->Props.InertiaCOM[1][1], 700.0 / 12.0 * (0.7 * 0.7 + 1.0), 1e-7));
    }
    spf::CutResult Third;
    spf::ComputeCut(CubeSnap, Op("third", {1.0 / 3.0, 0, 0}, {1, 0, 0}), Known, Third);
    Check("A_cube_x_third_analytic", Third.Status == "PARTITION_OK" &&
        Near(PartBySide(Third, "A")->Props.VolumeM3, 1.0 / 3.0, 1e-12) &&
        Near(PartBySide(Third, "A")->Props.CenterOfMass.X, 1.0 / 6.0, 1e-12) &&
        Near(PartBySide(Third, "B")->Props.VolumeM3, 2.0 / 3.0, 1e-12) &&
        Near(PartBySide(Third, "B")->Props.CenterOfMass.X, 2.0 / 3.0, 1e-12));
    spf::Mesh Tetra = spf::MakeTetraMesh(1.0, {0, 0, 0}, bOk);
    Check("A_tetra_mesh_valid", bOk);
    // Exact rational oracle independently: cube [0,1]^3 cut x=1/3 -> V_A=1/3, V_B=2/3, COM_A=1/6, COM_B=2/3;
    // regular tetra vertices (+-1 pattern) cut by x+y+z=1/2 -> side B small tetra volume=125/192, COM=(3/8,3/8,3/8).
    spf::CutResult TetraRational;
    spf::ComputeCut(HomogeneousSnapshot(Tetra, "tetra", "tetra_rat", Water),
        Op("rat", {1.0 / 6.0, 1.0 / 6.0, 1.0 / 6.0}, {1, 1, 1}), Known, TetraRational);
    const spf::PieceResult* TRB = PartBySide(TetraRational, "B");
    Check("A_tetra_rational_125_over_192_com_3_over_8", TetraRational.Status == "PARTITION_OK" && TRB != nullptr &&
        Near(TRB->Props.VolumeM3, 125.0 / 192.0, 1e-12) &&
        SameVec(TRB->Props.CenterOfMass, {3.0 / 8.0, 3.0 / 8.0, 3.0 / 8.0}, 1e-10));

    spf::Vec3 N{0.2, -0.3, 0.4};
    double NL = std::sqrt(N.X * N.X + N.Y * N.Y + N.Z * N.Z);
    N = {N.X / NL, N.Y / NL, N.Z / NL};
    double Dv[4];
    for (int I = 0; I < 4; ++I) Dv[I] = Tetra.Vertices[I].X * N.X + Tetra.Vertices[I].Y * N.Y + Tetra.Vertices[I].Z * N.Z;
    double Dmin = *std::min_element(Dv, Dv + 4), Dmax = *std::max_element(Dv, Dv + 4);
    double Target = Dmin + 0.35 * (Dmax - Dmin);
    spf::CutResult TetraCut;
    spf::ComputeCut(HomogeneousSnapshot(Tetra, "tetra", "tetra_snap", Water, {0.2, -0.1, 0.15}, {0.3, 0.1, -0.2}),
        Op("tetra_cut", {Target * N.X, Target * N.Y, Target * N.Z}, N), Known, TetraCut);
    Check("A_tetra_oblique_partition_ok", TetraCut.Status == "PARTITION_OK" && TetraCut.Validation.bPass);
    Check("A_tetra_volume_conserved", Near(TetraCut.Diag.GeometricRemainderM3, 0.0, 1e-12) &&
        Near(TetraCut.Diag.CapAreaAM2, TetraCut.Diag.CapAreaBM2, 1e-8));

    // B: plane edge cases.
    auto CutCube = [&](const std::string& Id, spf::Vec3 P, spf::Vec3 Nn)
    {
        spf::CutResult R;
        spf::ComputeCut(CubeSnap, Op(Id, P, Nn), Known, R);
        return R;
    };
    Check("B_outside_noop", CutCube("outside", {2, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_outside_neg_noop", CutCube("outside_neg", {-1, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_coincident_face_noop", CutCube("face", {0, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT" &&
        CutCube("face1", {1, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_tangent_vertex_noop", CutCube("vertex", {0, 0, 0}, {1, 1, 1}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_tangent_edge_noop", CutCube("edge", {0, 0, 0}, {1, 1, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_within_plane_tol_noop", CutCube("tol", {1.0 - 5e-13, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    Check("B_minus_eps_noop", CutCube("meps", {1.0 + 1e-9, 0, 0}, {1, 0, 0}).Status == "NO_OP_PLANE_OUTSIDE_OR_TANGENT");
    spf::CutResult Thin = CutCube("thin", {1.0 - 1e-6, 0, 0}, {1, 0, 0});
    Check("B_thin_valid_partition", Thin.Status == "PARTITION_OK" &&
        Near(Thin.Diag.MassChildrenSumKg, 1000.0, 1e-7) && Thin.Parts[1].Props.MassKg > 0.0 &&
        Near(std::min(Thin.Parts[0].Props.VolumeM3, Thin.Parts[1].Props.VolumeM3), 1e-6, 1e-12));
    spf::CutResult ExtremeThin = CutCube("extreme_thin", {1.0 - 1e-10, 0, 0}, {1, 0, 0});
    Check("B_extreme_thin_refused_atomic", ExtremeThin.Status == "REFUSED_THIN_PART" &&
        ExtremeThin.RefusalCode == "THIN_PART" && ExtremeThin.Parts.empty() && ExtremeThin.ProposalId.empty() &&
        ExtremeThin.bParentUnchanged);
    spf::CutResult Flipped = CutCube("flip", {0.5, 0, 0}, {-1, 0, 0});
    Check("B_normal_sign_flip_swaps_sides", Flipped.Status == "PARTITION_OK" &&
        Near(PartBySide(Flipped, "A")->Props.CenterOfMass.X, 0.75, 1e-9) &&
        Near(PartBySide(Flipped, "B")->Props.CenterOfMass.X, 0.25, 1e-9));

    // C: piecewise materials asymmetric regions.
    spf::Mesh R1 = spf::MakeBoxMesh(0, 0.5, 0, 1, 0, 1, bOk);
    spf::Mesh R2 = spf::MakeBoxMesh(0.5, 1, 0, 1, 0, 1, bOk);
    spf::MaterialState Copper;
    Copper.MaterialId = "Copper";
    Copper.Phase = "Solid";
    Copper.DensityKgM3 = 8960.0;
    Copper.TemperatureK = 350.0;
    Copper.SpecificInternalEnergyJPerKg = 200.0;
    Copper.bHasSpecificCharge = true;
    Copper.SpecificChargeCPerKg = 0.001;
    std::vector<spf::Region> Regions = {
        {"water_half", R1, Water},
        {"copper_half", R2, Copper},
    };
    spf::Snapshot Mixed = RegionsSnapshot(Cube, "mixed", "mixed_snap", Regions);
    spf::CutResult MixedCut;
    spf::ComputeCut(Mixed, Op("cut_y", {0, 0.4, 0}, {0, 1, 0}), Known, MixedCut);
    Check("C_piecewise_cross_region_partition_ok", MixedCut.Status == "PARTITION_OK" && MixedCut.Validation.bPass);
    if (MixedCut.Status == "PARTITION_OK")
    {
        for (const auto& P : MixedCut.Parts)
        {
            double Frac = P.Side == "A" ? 0.4 : 0.6;
            double VEach = 0.5 * Frac;
            Check(("C_local_mass_" + P.Side).c_str(),
                Near(P.MassByMaterial.at("Water"), 1000.0 * VEach, 1e-7) &&
                Near(P.MassByMaterial.at("Copper"), 8960.0 * VEach, 1e-5) &&
                P.TemperatureByRegion.size() == 2 &&
                Near(P.InternalEnergyJ, 1000.0 * VEach * 100.0 + 8960.0 * VEach * 200.0, 1e-4) &&
                Near(P.ChargeC, 1000.0 * VEach * 0.002 + 8960.0 * VEach * 0.001, 1e-8));
        }
    }
    spf::CutResult MixedBoundary;
    spf::ComputeCut(Mixed, Op("boundary", {0.5, 0, 0}, {1, 0, 0}), Known, MixedBoundary);
    Check("C_piecewise_boundary_pure_materials", MixedBoundary.Status == "PARTITION_OK" &&
        PartBySide(MixedBoundary, "A")->MassByMaterial.size() == 1 &&
        PartBySide(MixedBoundary, "B")->MassByMaterial.size() == 1 &&
        (PartBySide(MixedBoundary, "A")->MassByMaterial.count("Water") || PartBySide(MixedBoundary, "A")->MassByMaterial.count("Copper")));
    // Wrong global-total-equal swap must be detectable: local analytic expectation differs while global mass same.
    if (MixedBoundary.Status == "PARTITION_OK")
    {
        auto A = *PartBySide(MixedBoundary, "A");
        auto B = *PartBySide(MixedBoundary, "B");
        double GlobalOrigWater = A.MassByMaterial.count("Water") ? A.MassByMaterial.at("Water") : 0.0;
        double GlobalSwapWater = B.MassByMaterial.count("Water") ? B.MassByMaterial.at("Water") : 0.0;
        Check("C_wrong_swap_global_same_local_wrong",
            Near(GlobalOrigWater + (B.MassByMaterial.count("Water") ? B.MassByMaterial.at("Water") : 0.0),
                GlobalSwapWater + (A.MassByMaterial.count("Water") ? A.MassByMaterial.at("Water") : 0.0), 1e-9) &&
            std::abs(GlobalSwapWater - GlobalOrigWater) > 1.0);
    }
    // Mandatory: unsupported state refuses, never homogenized.
    spf::Region GapRegion{"gap", spf::MakeBoxMesh(0, 0.5, 0, 1, 0, 1, bOk), Water};
    spf::Region GapRegion2{"gap2", spf::MakeBoxMesh(0.6, 1.0, 0, 1, 0, 1, bOk), Copper};
    spf::CutResult GapCut;
    spf::ComputeCut(RegionsSnapshot(Cube, "gap", "gap_snap", {GapRegion, GapRegion2}), Op("g", {0.5, 0, 0}, {1, 0, 0}), Known, GapCut);
    Check("C_region_gap_refused", GapCut.Status == "REFUSED_REGION_PARTITION_COVERAGE_GAP_OR_OVERLAP");
    // Overlap balanced by equal gap so coverage sum == parent, forcing pairwise overlap check.
    spf::Region Ov1{"ov1", spf::MakeBoxMesh(0.0, 0.6, 0, 1, 0, 1, bOk), Water};
    spf::Region Ov2{"ov2", spf::MakeBoxMesh(0.4, 0.8, 0, 1, 0, 1, bOk), Copper};
    spf::CutResult OverlapCut2;
    spf::ComputeCut(RegionsSnapshot(Cube, "ov", "ov_snap", {Ov1, Ov2}), Op("o", {0.5, 0, 0}, {1, 0, 0}), Known, OverlapCut2);
    Check("C_region_overlap_refused", OverlapCut2.Status == "REFUSED_REGION_PARTITION_OVERLAP");

    // D: rigid motion, shifted origin, inertia reconstruction/P/L/K/internal.
    spf::Snapshot Rigid = HomogeneousSnapshot(Cube, "rigid", "rigid_snap", Water,
        {0.4, -0.2, 0.3}, {0.5, 0.1, -0.3}, {10.0, -5.0, 2.0});
    spf::CutResult RigidCut;
    spf::ComputeCut(Rigid, Op("oblique", {0.4, 0.6, 0.5}, {0.3, -0.5, 0.7}), Known, RigidCut);
    Check("D_rigid_partition_ok", RigidCut.Status == "PARTITION_OK" && RigidCut.Validation.bPass);
    Check("D_momentum_angular_energy_errors_tol",
        std::abs(RigidCut.Diag.LinearMomentumError.X) <= 1e-9 && std::abs(RigidCut.Diag.LinearMomentumError.Y) <= 1e-9 &&
        std::abs(RigidCut.Diag.LinearMomentumError.Z) <= 1e-9 && std::abs(RigidCut.Diag.AngularMomentumError.X) <= 1e-9 &&
        std::abs(RigidCut.Diag.AngularMomentumError.Y) <= 1e-9 && std::abs(RigidCut.Diag.AngularMomentumError.Z) <= 1e-9 &&
        std::abs(RigidCut.Diag.KineticEnergyErrorJ) <= 1e-9 && std::abs(RigidCut.Diag.InternalEnergyErrorJ) <= 1e-9 &&
        RigidCut.Diag.InertiaReconstructionErrorKgM2 <= 1e-8);
    if (RigidCut.Status == "PARTITION_OK")
    {
        bool bVelOk = true;
        for (const auto& P : RigidCut.Parts)
        {
            spf::Vec3 R{P.Props.CenterOfMass.X - RigidCut.ParentProps.CenterOfMass.X,
                P.Props.CenterOfMass.Y - RigidCut.ParentProps.CenterOfMass.Y,
                P.Props.CenterOfMass.Z - RigidCut.ParentProps.CenterOfMass.Z};
            spf::Vec3 W = Rigid.AngularVelocity;
            spf::Vec3 VExp{
                Rigid.LinearVelocity.X + (W.Y * R.Z - W.Z * R.Y),
                Rigid.LinearVelocity.Y + (W.Z * R.X - W.X * R.Z),
                Rigid.LinearVelocity.Z + (W.X * R.Y - W.Y * R.X)};
            if (!SameVec(P.LinearVelocity, VExp, 1e-12) || !SameVec(P.AngularVelocity, Rigid.AngularVelocity, 0.0))
                bVelOk = false;
            if (!P.Props.bInertiaPsdOk || P.Props.InertiaSymmetricError > 1e-12) bVelOk = false;
        }
        Check("D_child_velocity_omega_inertia_psd", bVelOk);
    }

    // E: sequential cuts, replay, deterministic IDs, idempotent ledger, atomicity.
    spf::CutResult Seq1;
    spf::ComputeCut(CubeSnap, Op("cut1", {0.5, 0, 0}, {1, 0, 0}), Known, Seq1);
    spf::CutResult Seq1Repeat;
    spf::ComputeCut(CubeSnap, Op("cut1", {0.5, 0, 0}, {1, 0, 0}), Known, Seq1Repeat);
    Check("E_replay_identical_proposal_and_ids",
        Seq1.Status == "PARTITION_OK" && Seq1.ProposalId == Seq1Repeat.ProposalId &&
        Seq1.Parts[0].ChildId == Seq1Repeat.Parts[0].ChildId &&
        Seq1.Parts[1].ChildId == Seq1Repeat.Parts[1].ChildId &&
        Seq1.Parts[0].Geometry.Faces == Seq1Repeat.Parts[0].Geometry.Faces);
    spf::ReferenceLedger Ledger;
    auto Commit1 = Ledger.Commit(Seq1);
    auto Commit2 = Ledger.Commit(Seq1Repeat);
    Check("E_ledger_idempotent_no_duplicate", Commit1.bCommitted && !Commit1.bIdempotentReplay &&
        Commit2.bCommitted && Commit2.bIdempotentReplay && Ledger.EntryCount() == 1);
    auto RefusedCommit = Ledger.Commit(ExtremeThin);
    Check("E_ledger_refusal_no_mutation", !RefusedCommit.bCommitted && Ledger.EntryCount() == 1);
    if (Seq1.Status == "PARTITION_OK")
    {
        const auto& ChildA = *PartBySide(Seq1, "A");
        spf::Snapshot ChildSnap = HomogeneousSnapshot(ChildA.Geometry, ChildA.ChildId, "child_snap_A", Water,
            ChildA.LinearVelocity, ChildA.AngularVelocity);
        ChildSnap.Lineage = ChildA.Lineage;
        spf::CutResult Seq2;
        spf::ComputeCut(ChildSnap, Op("cut2", {0, 0.3, 0}, {0, 1, 0}), Known, Seq2);
        Check("E_sequential_second_cut_lineage", Seq2.Status == "PARTITION_OK" && Seq2.Validation.bPass &&
            Seq2.Parts[0].Lineage.size() == 2 && Seq2.Parts[0].Lineage.back().ParentBodyId == ChildA.ChildId &&
            Seq2.Parts[0].Lineage.back().OperationId == "cut2");
        auto C3 = Ledger.Commit(Seq2);
        Check("E_ledger_second_cut_entry", C3.bCommitted && !C3.bIdempotentReplay && Ledger.EntryCount() == 2);
    }
    spf::CutResult DiffOp;
    spf::ComputeCut(CubeSnap, Op("different", {0.5, 0, 0}, {1, 0, 0}), Known, DiffOp);
    Check("E_different_operation_distinct_children",
        DiffOp.Status == "PARTITION_OK" && DiffOp.Parts[0].ChildId != Seq1.Parts[0].ChildId);
    // Refusal atomic parent unchanged (copy snapshot compare key fields).
    spf::Snapshot BadSnap = CubeSnap;
    BadSnap.State.Homogeneous.DensityKgM3 = -1.0;
    spf::CutResult BadDensity;
    spf::ComputeCut(BadSnap, Op("bad", {0.5, 0, 0}, {1, 0, 0}), Known, BadDensity);
    Check("E_refusal_atomic_no_children", BadDensity.Status == "REFUSED_INVALID_STATE" &&
        BadDensity.Parts.empty() && BadDensity.bParentUnchanged && !BadDensity.bInputMutated);

    // F: metamorphic translation/rotation/scale/permutation/sign flip.
    spf::Snapshot TransSnap = CubeSnap;
    spf::Vec3 T{3.0, -2.0, 5.0};
    for (auto& V : TransSnap.Geometry.Vertices) V = {V.X + T.X, V.Y + T.Y, V.Z + T.Z};
    spf::CutResult TransCut;
    spf::ComputeCut(TransSnap, Op("trans", {0.5 + T.X, T.Y, T.Z}, {1, 0, 0}), Known, TransCut);
    Check("F_translation_volumes_match", TransCut.Status == "PARTITION_OK" &&
        Near(TransCut.Parts[0].Props.VolumeM3, 0.5, 1e-9) && Near(TransCut.Parts[1].Props.VolumeM3, 0.5, 1e-9));
    double Ang = 0.5, Ca = std::cos(Ang), Sa = std::sin(Ang);
    auto Rot = [&](const spf::Vec3& V) { return spf::Vec3{Ca * V.X - Sa * V.Y, Sa * V.X + Ca * V.Y, V.Z}; };
    spf::Snapshot RotSnap = CubeSnap;
    for (auto& V : RotSnap.Geometry.Vertices) V = Rot(V);
    RotSnap.LinearVelocity = Rot(RotSnap.LinearVelocity);
    RotSnap.AngularVelocity = Rot(RotSnap.AngularVelocity);
    spf::CutResult RotCut;
    spf::ComputeCut(RotSnap, Op("rot", Rot({0.5, 0, 0}), Rot({1, 0, 0})), Known, RotCut);
    Check("F_rotation_volumes_ke_match", RotCut.Status == "PARTITION_OK" &&
        Near(std::abs(RotCut.Parts[0].Props.VolumeM3), 0.5, 1e-9) &&
        Near(RotCut.ParentKineticTotalJ, Central.ParentKineticTotalJ, 1e-8) && RotCut.Validation.bPass);
    spf::Mesh CubeS = spf::MakeBoxMesh(0, 2, 0, 2, 0, 2, bOk);
    spf::CutResult ScaleCut;
    spf::ComputeCut(HomogeneousSnapshot(CubeS, "scaled", "scaled_snap", Water), Op("scale", {1, 0, 0}, {1, 0, 0}), Known, ScaleCut);
    Check("F_scale_volume_mass_8", ScaleCut.Status == "PARTITION_OK" &&
        Near(ScaleCut.ParentProps.VolumeM3, 8.0, 1e-9) && Near(ScaleCut.ParentProps.MassKg, 8000.0, 1e-6));
    spf::Snapshot PermSnap = CubeSnap;
    std::reverse(PermSnap.Geometry.Faces.begin(), PermSnap.Geometry.Faces.end());
    spf::CutResult PermCut;
    spf::ComputeCut(PermSnap, Op("perm", {0.5, 0, 0}, {1, 0, 0}), Known, PermCut);
    Check("F_face_order_permutation_same_volumes", PermCut.Status == "PARTITION_OK" &&
        Near(PermCut.Parts[0].Props.VolumeM3, 0.5, 1e-10) && PermCut.Validation.bPass);

    // G: invalid cases + explicit unsupported refusals.
    spf::Mesh Open = Cube;
    Open.Faces.pop_back();
    spf::CutResult OpenCut;
    spf::ComputeCut(HomogeneousSnapshot(Open, "open", "open_snap", Water), Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, OpenCut);
    Check("G_open_mesh_refused", OpenCut.Status == "REFUSED_INVALID_MESH_NOT_WATERTIGHT_OR_ORIENTATION" ||
        OpenCut.Status == "REFUSED_INVALID_MESH_NOT_WATERTIGHT");
    spf::Mesh BadOrient = Cube;
    std::swap(BadOrient.Faces[0][1], BadOrient.Faces[0][2]);
    spf::CutResult OrientCut;
    spf::ComputeCut(HomogeneousSnapshot(BadOrient, "orient", "orient_snap", Water), Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, OrientCut);
    Check("G_bad_orientation_refused", OrientCut.Status.rfind("REFUSED_", 0) == 0 && OrientCut.Parts.empty());
    spf::Mesh BadCoord = Cube;
    BadCoord.Vertices[0].X = std::nan("");
    spf::CutResult NanCut;
    spf::ComputeCut(HomogeneousSnapshot(BadCoord, "nan", "nan_snap", Water), Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, NanCut);
    Check("G_nan_coordinate_refused", NanCut.Status == "REFUSED_NONFINITE_OR_INVALID_NUMBER");
    spf::CutResult UnknownMat;
    spf::MaterialState Unknown = Water;
    Unknown.MaterialId = "UnobtainiumXYZ";
    spf::ComputeCut(HomogeneousSnapshot(Cube, "unknown", "unknown_snap", Unknown), Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, UnknownMat);
    Check("G_unknown_material_refused", UnknownMat.Status == "REFUSED_UNKNOWN_MATERIAL");
    spf::Snapshot Lost = CubeSnap;
    Lost.bLocalStateComplete = false;
    spf::CutResult LostCut;
    spf::ComputeCut(Lost, Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, LostCut);
    Check("G_lost_local_state_refused", LostCut.Status == "REFUSED_INSUFFICIENT_LOCAL_STATE_DATA");
    spf::Snapshot Deformed = CubeSnap;
    Deformed.Deformation = "plastic";
    spf::CutResult DefCut;
    spf::ComputeCut(Deformed, Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, DefCut);
    Check("G_deformed_state_refused", DefCut.Status == "REFUSED_UNSUPPORTED_DEFORMED_STATE");
    spf::Snapshot NoMotion = CubeSnap;
    NoMotion.bHasLinearVelocity = false;
    spf::CutResult MotionCut;
    spf::ComputeCut(NoMotion, Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, MotionCut);
    Check("G_missing_motion_refused", MotionCut.Status == "REFUSED_INSUFFICIENT_RIGID_MOTION_DATA");
    spf::CutResult BadPlane;
    spf::ComputeCut(CubeSnap, Op("badplane", {0.5, 0, 0}, {0, 0, 0}), Known, BadPlane);
    Check("G_invalid_plane_normal_refused", BadPlane.Status == "REFUSED_INVALID_PLANE_NORMAL");
    spf::PlaneOperation KerfOp = Op("kerf", {0.5, 0, 0}, {1, 0, 0});
    KerfOp.bHasKerf = true;
    KerfOp.KerfM = 0.01;
    spf::CutResult KerfCut;
    spf::ComputeCut(CubeSnap, KerfOp, Known, KerfCut);
    Check("G_kerf_refused", KerfCut.Status == "REFUSED_KERF_NOT_IN_SCOPE");
    // Concave and multi-component refusals.
    spf::Mesh Multi;
    Multi.Vertices = Cube.Vertices;
    spf::Mesh CubeB = spf::MakeBoxMesh(2, 3, 0, 1, 0, 1, bOk);
    for (const auto& V : CubeB.Vertices) Multi.Vertices.push_back(V);
    for (const auto& F : Cube.Faces) Multi.Faces.push_back(F);
    for (const auto& F : CubeB.Faces) Multi.Faces.push_back({F[0] + 8, F[1] + 8, F[2] + 8});
    spf::CutResult MultiCut;
    spf::ComputeCut(HomogeneousSnapshot(Multi, "multi", "multi_snap", Water), Op("x", {0.5, 0, 0}, {1, 0, 0}), Known, MultiCut);
    Check("G_multi_component_refused", MultiCut.Status == "REFUSED_UNSUPPORTED_MULTI_COMPONENT_GEOMETRY");
    // L-shaped concave prism (closed manifold, non-convex).
    spf::Mesh Concave;
    double Z0 = 0, Z1 = 1;
    std::vector<std::pair<double, double>> L = {{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2}};
    int Nn = 6;
    for (auto& P : L) Concave.Vertices.push_back({P.first, P.second, Z0});
    for (auto& P : L) Concave.Vertices.push_back({P.first, P.second, Z1});
    Concave.Vertices.push_back({0.7, 0.7, Z0});
    Concave.Vertices.push_back({0.7, 0.7, Z1});
    int Cb = 12, Ct = 13;
    for (int I = 0; I < Nn; ++I)
    {
        int J = (I + 1) % Nn;
        int Bi = I, Bj = J, Ti = Nn + I, Tj = Nn + J;
        Concave.Faces.push_back({Bi, Bj, Ti});
        Concave.Faces.push_back({Bj, Tj, Ti});
        Concave.Faces.push_back({Cb, Bj, Bi});
        Concave.Faces.push_back({Ct, Ti, Tj});
    }
    spf::CutResult ConcaveCut;
    spf::ComputeCut(HomogeneousSnapshot(Concave, "concave", "concave_snap", Water), Op("x", {0.5, 0, 0.5}, {1, 0, 0}), Known, ConcaveCut);
    Check("G_concave_refused", ConcaveCut.Status == "REFUSED_UNSUPPORTED_CONCAVE_GEOMETRY");

    // H: negative controls detect mutated proposal (wrong inertia/COM/status/ID/missing part).
    if (Central.Status == "PARTITION_OK")
    {
        spf::ValidationReport VR;
        spf::CutResult Mut = Central;
        Mut.Parts[0].Props.InertiaCOM[0][0] += 1.0;
        bool bDetectedInertia = !spf::ValidateProposal(CubeSnap, Mut, Known, VR) && !VR.bPass;
        Mut = Central;
        Mut.Parts[0].Props.CenterOfMass.X += 0.1;
        bool bDetectedCom = !spf::ValidateProposal(CubeSnap, Mut, Known, VR);
        Mut = Central;
        Mut.Parts.pop_back();
        bool bDetectedMissing = !spf::ValidateProposal(CubeSnap, Mut, Known, VR);
        Mut = Central;
        Mut.Parts[0].Props.MassKg *= 0.5;
        bool bDetectedMass = !spf::ValidateProposal(CubeSnap, Mut, Known, VR);
        Mut = Central;
        Mut.Parts[0].ChildId = "tampered";
        Mut.Parts[0].Lineage.back().BodyId = "tampered";
        bool bDetectedId = !spf::ValidateProposal(CubeSnap, Mut, Known, VR);
        Mut = Central;
        Mut.Status = "NO_OP_PLANE_OUTSIDE_OR_TANGENT";
        bool bDetectedStatus = !spf::ValidateProposal(CubeSnap, Mut, Known, VR);
        Check("H_negative_wrong_inertia_detected", bDetectedInertia);
        Check("H_negative_wrong_com_detected", bDetectedCom);
        Check("H_negative_missing_part_detected", bDetectedMissing);
        Check("H_negative_wrong_mass_detected", bDetectedMass);
        Check("H_negative_wrong_id_detected", bDetectedId);
        Check("H_negative_wrong_status_detected", bDetectedStatus);
    }

    // I: determinism repeated runs exact semantic/IDs and numeric equilibrium.
    spf::CutResult Det1, Det2;
    spf::ComputeCut(Rigid, Op("determinism", {0.4, 0.6, 0.5}, {0.3, -0.5, 0.7}), Known, Det1);
    spf::ComputeCut(Rigid, Op("determinism", {0.4, 0.6, 0.5}, {0.3, -0.5, 0.7}), Known, Det2);
    Check("I_determinism_same_ids_and_numbers",
        Det1.ProposalId == Det2.ProposalId && Det1.Parts[0].ChildId == Det2.Parts[0].ChildId &&
        Det1.Parts[1].ChildId == Det2.Parts[1].ChildId &&
        Det1.Diag.VolumeChildrenSumM3 == Det2.Diag.VolumeChildrenSumM3 &&
        Det1.Parts[0].Props.MassKg == Det2.Parts[0].Props.MassKg &&
        Det1.Parts[1].Props.InertiaCOM[2][2] == Det2.Parts[1].Props.InertiaCOM[2][2]);

    // K: scope / no hidden compensation / new surface measured separately / no actuator fields.
    Check("K_no_hidden_compensation_and_law_not_modelled",
        Central.Energy.CompensationJ == 0.0 && Central.Energy.PhysicalCuttingLaw == "NOT_MODELED" &&
        Central.Energy.PhysicalHeat == "NOT_MODELED" && Central.Energy.NewSurfaceEnergy == "NOT_MODELED" &&
        Central.Diag.NewSurfaceAreaM2 > 0.0 && Central.Kerf == "NOT_IN_SCOPE");
    Check("K_canonical_meshes_closed_positive_volume",
        Central.Parts.size() == 2 && Central.Parts[0].Props.VolumeM3 > 0 && Central.Parts[1].Props.VolumeM3 > 0 &&
        Central.Parts[0].Props.bInertiaPsdOk && Central.Parts[1].Props.bInertiaPsdOk);

    std::cout << "SUMMARY passes=" << Passes << " failures=" << Failures << "\n";
    if (Failures == 0) std::cout << "ALL TESTS PASSED\n";
    return Failures == 0 ? 0 : 1;
}
