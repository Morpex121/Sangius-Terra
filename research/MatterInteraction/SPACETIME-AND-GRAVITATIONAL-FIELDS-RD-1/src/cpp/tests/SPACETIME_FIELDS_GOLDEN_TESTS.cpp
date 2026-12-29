// SPACETIME_FIELDS_GOLDEN_TESTS.cpp — source-only golden tests (GATE G).
// NOT compiled: BUILD=NOT_RUN, TEST_EXECUTION_CPP=NOT_RUN.
// Golden values are independent analytic references matching raw/S04.json,
// raw/S07.json, raw/S10.json, raw/S11.json, raw/S13.json from the Python CPU suite.
//
// Future compile command (NOT RUN in this session; no UE dependency):
//   cl /std:c++17 /EHsc /I.. SPACETIME_FIELDS_CORE.cpp tests\SPACETIME_FIELDS_GOLDEN_TESTS.cpp
// Future run command:
//   .\SPACETIME_FIELDS_GOLDEN_TESTS.exe   (exit code 0 = all pass)
// CI integration is a Codex handoff item; it MUST NOT be wired into production.

#include "../SPACETIME_FIELDS_CORE.h"

#include <cmath>
#include <cstdio>

using namespace StSpacetimeFields;

static int GFailures = 0;
static void Check(bool bCond, const char* Name)
{
    if (!bCond) { ++GFailures; std::printf("FAIL %s\n", Name); }
    else { std::printf("pass %s\n", Name); }
}

static bool Near(double A, double B, double RelTol, double AbsTol = 0.0)
{
    return std::fabs(A - B) <= std::max(AbsTol, RelTol * std::max(std::fabs(A), std::fabs(B)));
}

int main()
{
    // 1. Softened point: potential and tidal tensor at r=1, mu=1, eps=0.05 (S04/S13)
    {
        std::vector<FFieldPrimitive> Prims;
        FFieldPrimitive P;
        P.Kind = FFieldPrimitive::EKind::SoftenedPoint;
        P.MuM3PerS2 = 1.0;
        P.SofteningM = 0.05;
        Prims.push_back(P);
        const FVec3 X(0.6, 0.8, 0.0);
        const FFieldSample S = EvaluateField(Prims, X);
        Check(S.bValid && S.Status == EStatus::Ok, "field valid");
        Check(Near(S.PotentialJPerKg, -1.0 / std::sqrt(1.0 + 0.05 * 0.05), 1e-12), "softened potential");
        const FVec3 AExpected = X * (-1.0 / std::pow(1.0 + 0.0025, 1.5));
        Check(Near(S.AccelerationMPerS2.X, AExpected.X, 1e-12) &&
              Near(S.AccelerationMPerS2.Y, AExpected.Y, 1e-12), "softened acceleration");
        // T_xx = -mu [ s^-3/2 - 3 x^2 s^-5/2 ]
        const double S2 = 1.0 + 0.0025;
        const double Txx = -(std::pow(S2, -1.5) - 3.0 * 0.36 * std::pow(S2, -2.5));
        Check(Near(S.TidalTensorPerS2.M[0][0], Txx, 1e-12), "tidal tensor Txx");
        // trace = -3 mu eps^2 / s^(5/2)
        const double Tr = S.TidalTensorPerS2.M[0][0] + S.TidalTensorPerS2.M[1][1] + S.TidalTensorPerS2.M[2][2];
        Check(Near(Tr, -3.0 * 0.0025 / std::pow(S2, 2.5), 1e-12), "softened trace");
    }
    // 2. Invalid primitive refused atomically (S15)
    {
        std::vector<FFieldPrimitive> Prims;
        FFieldPrimitive P;
        P.Kind = FFieldPrimitive::EKind::SoftenedPoint;
        P.MuM3PerS2 = 1.0;
        P.SofteningM = 0.0; // invalid: singularity in core forbidden
        Prims.push_back(P);
        const FFieldSample S = EvaluateField(Prims, FVec3(0, 0, 0));
        Check(!S.bValid && S.Status == EStatus::InvalidInput, "zero softening rejected");
    }
    // 3. Velocity Verlet ballistic exactness on constant uniform field (S01)
    {
        const FVec3 A(2.4, -3.1, 1.7);
        FVec3 X(1.0, -2.0, 0.5), V(3.0, -1.5, 2.0);
        for (int I = 0; I < 100; ++I)
            Check(VerletStep([A](const FVec3&) { return A; }, X, V, 0.01) == EStatus::Ok, "verlet step");
        const FVec3 Exact = FVec3(1.0, -2.0, 0.5) + FVec3(3.0, -1.5, 2.0) * 1.0 + A * 0.5;
        Check(Length(X - Exact) < 1e-9, "ballistic exact");
        Check(VerletStep([A](const FVec3&) { return A; }, X, V, 0.0) == EStatus::InvalidInput, "dt<=0 rejected");
    }
    // 4. Clock domain: piecewise rate and deterministic equal-timestamp order (S07)
    {
        FClockScheduler Sch;
        FClockDomain DA; DA.DomainId = "A"; DA.Rate = 1.0;
        FClockDomain DB; DB.DomainId = "B"; DB.Rate = 0.5;
        Check(Sch.AddDomain(DA) == EStatus::Ok && Sch.AddDomain(DB) == EStatus::Ok, "add domains");
        uint64_t IdA = 0, IdB = 0;
        Check(Sch.ScheduleEvent("A", 1.0, IdA) == EStatus::Ok, "schedule A");
        Check(Sch.ScheduleEvent("B", 0.5, IdB) == EStatus::Ok, "schedule B");
        for (int I = 0; I < 100; ++I)
            Check(Sch.Advance(0.01) == EStatus::Ok, "advance");
        const auto& Fired = Sch.GetFired();
        Check(Fired.size() == 2 && Fired[0].DomainId == "A" && Fired[1].DomainId == "B",
              "equal timestamp deterministic order A before B");
        Check(Sch.SetRate("A", -1.0) == EStatus::InvalidInput, "negative rate rejected");
        Check(Sch.Advance(0.0) == EStatus::InvalidInput, "dt<=0 rejected");
        // Frozen domain: rate 0 never advances
        FClockScheduler SF;
        FClockDomain DF; DF.DomainId = "F"; DF.Rate = 0.0;
        SF.AddDomain(DF);
        uint64_t IdF = 0;
        SF.ScheduleEvent("F", 0.0, IdF);
        for (int I = 0; I < 10; ++I) SF.Advance(0.1);
        Check(SF.GetDomains()[0].Tau == 0.0 && SF.GetFired().empty(), "freeze no advance");
    }
    // 5. Portal: roundtrip, mirror rejection, moving work ledger (S10)
    {
        FMat3 R;
        R.M[0][0] = 0.0; R.M[0][1] = -1.0; R.M[0][2] = 0.0;
        R.M[1][0] = 1.0; R.M[1][1] = 0.0;  R.M[1][2] = 0.0;
        R.M[2][0] = 0.0; R.M[2][1] = 0.0;  R.M[2][2] = 1.0;
        FPortalTransform P;
        Check(P.Init(R, FVec3(5.0, 2.0, -1.0), FVec3(0.3, -0.2, 0.1), FVec3(0, 0, 0)) == EStatus::Ok,
              "portal init");
        const FVec3 X(1.2, -0.7, 2.3), V(3.0, -1.5, 2.0);
        Check(Length(P.InversePosition(P.MapPosition(X)) - X) < 1e-11, "portal pos roundtrip");
        Check(Length(P.InverseVelocity(P.MapVelocity(V)) - V) < 1e-11, "portal vel roundtrip");
        Check(Near(P.KineticDeltaJ(V, 2.5), 0.5 * 2.5 * (Dot(P.MapVelocity(V), P.MapVelocity(V)) - Dot(V, V)), 1e-12),
              "moving portal work");
        FMat3 Mirror = R;
        Mirror.M[0][0] = -Mirror.M[0][0]; // determinant flips to -1
        FPortalTransform Pbad;
        Check(Pbad.Init(Mirror, FVec3(0, 0, 0), FVec3(0, 0, 0), FVec3(0, 0, 0)) == EStatus::InvalidInput,
              "mirror portal rejected");
    }
    // 6. Affine chart: det=1.5, gradient transform, degenerate rejection (S11)
    {
        FMat3 A;
        A.M[0][0] = 2.0; A.M[0][1] = 0.3; A.M[1][1] = 1.5; A.M[2][2] = 0.5;
        A.M[0][2] = A.M[1][0] = A.M[1][2] = A.M[2][0] = A.M[2][1] = 0.0;
        FAffineChart Chart;
        Check(Chart.Init(A, FVec3(1.0, -2.0, 0.5)) == EStatus::Ok, "chart init");
        Check(Near(Chart.VolumeScale(), 1.5, 1e-12), "volume scale 1.5");
        const FVec3 G(1.5, -0.7, 2.2);
        const FVec3 GMapped = Chart.MapGradient(G);
        Check(Near(GMapped.X, 1.5 / 2.0, 1e-9) && Near(GMapped.Y, (-0.7 - 0.3 * 1.5 / 2.0) / 1.5, 1e-9),
              "gradient transform A^-T g");
        FMat3 Deg;
        Deg.M[0][1] = 2.0; Deg.M[1][0] = 2.0; Deg.M[1][1] = 4.0; Deg.M[2][2] = 1.0;
        FAffineChart Bad;
        Check(Bad.Init(Deg, FVec3(0, 0, 0)) == EStatus::Degenerate, "degenerate Jacobian rejected");
    }
    // 7. Topology transaction: atomic rollback, stale generation, mass conservation (S12)
    {
        FTopologyGraph Graph;
        Graph.Init({{"A", 10.0}, {"B", 5.0}, {"C", 3.0}}, {{"A", "B"}, {"B", "C"}});
        FTopologyOp Connect; Connect.Kind = FTopologyOp::EKind::Connect; Connect.A = "A"; Connect.B = "C";
        FTopologyOp BadTransfer; BadTransfer.Kind = FTopologyOp::EKind::Transfer;
        BadTransfer.A = "B"; BadTransfer.B = "C"; BadTransfer.MassKg = 999.0;
        Check(Graph.ApplyTransaction({Connect, BadTransfer}, 1) == EStatus::InvalidInput, "bad tx refused");
        Check(Graph.GetGeneration() == 1 && Graph.GetEdges().size() == 2, "rollback bitwise (generation/edges)");
        FTopologyOp Cut; Cut.Kind = FTopologyOp::EKind::Cut; Cut.A = "A"; Cut.B = "B";
        Check(Graph.ApplyTransaction({Cut}, 1) == EStatus::Ok && Graph.GetGeneration() == 2, "cut commit");
        Check(Graph.ApplyTransaction({Connect}, 1) == EStatus::StaleGeneration, "stale generation rejected");
        double Total = 0.0;
        for (const FRegionState& R : Graph.GetRegions()) Total += R.MassKg;
        Check(Near(Total, 18.0, 1e-12), "mass conserved in topology");
    }
    // 8. Capture proxy: mass and energy transferred to reservoir, never deleted (S13)
    {
        FReservoir In, Out;
        Check(CaptureToReservoir(2.0, 10.0, In, Out) == EStatus::Ok, "capture ok");
        Check(Out.MassKg == 2.0 && Out.EnergyJ == 10.0 && Out.CapturedCount == 1, "capture transfer");
        Check(In.MassKg == 0.0 && In.EnergyJ == 0.0, "capture atomic (input untouched)");
        FReservoir Out2;
        Check(CaptureToReservoir(-1.0, 10.0, In, Out2) == EStatus::InvalidInput, "bad capture mass rejected");
    }
    // 9. Deposit ledger exactly-once (S05/S15)
    {
        FDepositLedger Ledger;
        Check(Ledger.Deposit(1, 100.0), "first deposit");
        Check(!Ledger.Deposit(1, 100.0), "duplicate deposit refused");
        Check(Ledger.GetDoubleDeposits() == 0, "no double deposit");
    }
    std::printf("GOLDEN_FAILURES=%d\n", GFailures);
    return GFailures == 0 ? 0 : 1;
}
