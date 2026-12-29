#include "spf/FiniteMagnet.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace spf
{
namespace em
{
namespace
{
bool Refuse(EmStatus& OutStatus, const char* Code, const std::string& Message)
{
    OutStatus.bOk = false;
    OutStatus.Code = Code;
    OutStatus.Message = Message;
    return false;
}

bool Ok(EmStatus& OutStatus)
{
    OutStatus.bOk = true;
    OutStatus.Code = "OK";
    OutStatus.Message.clear();
    return true;
}

std::vector<std::pair<double, double>> GaussLegendre(int N)
{
    std::vector<std::pair<double, double>> Pairs;
    const int M = (N + 1) / 2;
    const double Pi = 3.141592653589793238462643383279502884;
    for (int I = 1; I <= M; ++I)
    {
        double Z = std::cos(Pi * (static_cast<double>(I) - 0.25) / (static_cast<double>(N) + 0.5));
        double PP = 0.0;
        for (int It = 0; It < 30; ++It)
        {
            double P0 = 1.0;
            double P1 = Z;
            for (int K = 2; K <= N; ++K)
            {
                const double PK = ((2 * K - 1) * Z * P1 - (K - 1) * P0) / static_cast<double>(K);
                P0 = P1;
                P1 = PK;
            }
            if (N == 1) P1 = Z;
            PP = static_cast<double>(N) * (Z * P1 - P0) / (Z * Z - 1.0);
            const double DZ = P1 / PP;
            Z -= DZ;
            if (std::abs(DZ) <= 1.0e-16) break;
        }
        const double W = 2.0 / ((1.0 - Z * Z) * PP * PP);
        Pairs.emplace_back(Z, W);
        if (I != N + 1 - I) Pairs.emplace_back(-Z, W);
    }
    std::sort(Pairs.begin(), Pairs.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
    return Pairs;
}

std::array<double, 3> MatVec(const std::array<std::array<double, 3>, 3>& R, const std::array<double, 3>& V)
{
    return {R[0][0] * V[0] + R[0][1] * V[1] + R[0][2] * V[2],
            R[1][0] * V[0] + R[1][1] * V[1] + R[1][2] * V[2],
            R[2][0] * V[0] + R[2][1] * V[1] + R[2][2] * V[2]};
}

std::array<double, 3> MatTVec(const std::array<std::array<double, 3>, 3>& R, const std::array<double, 3>& V)
{
    return {R[0][0] * V[0] + R[1][0] * V[1] + R[2][0] * V[2],
            R[0][1] * V[0] + R[1][1] * V[1] + R[2][1] * V[2],
            R[0][2] * V[0] + R[1][2] * V[1] + R[2][2] * V[2]};
}

std::array<std::array<double, 3>, 3> MatMul(const std::array<std::array<double, 3>, 3>& A, const std::array<std::array<double, 3>, 3>& B)
{
    std::array<std::array<double, 3>, 3> C{};
    for (int I = 0; I < 3; ++I)
        for (int J = 0; J < 3; ++J)
            C[I][J] = A[I][0] * B[0][J] + A[I][1] * B[1][J] + A[I][2] * B[2][J];
    return C;
}

std::array<double, 3> Cross(const std::array<double, 3>& A, const std::array<double, 3>& B)
{
    return {A[1] * B[2] - A[2] * B[1], A[2] * B[0] - A[0] * B[2], A[0] * B[1] - A[1] * B[0]};
}

double Norm(const std::array<double, 3>& V)
{
    return std::sqrt(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]);
}

bool ValidateBody(const FiniteMagnetBodyIn& In, const std::string& Label, FiniteMagnetBody& Out, EmStatus& OutStatus)
{
    if (In.bCutOrStateTransfer)
        return Refuse(OutStatus, "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED",
            "magnet cutting/slicing/state transfer is not supported for prescribed finite magnets");
    if (In.bMissingField)
        return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", Label + " missing required field");
    if (In.Shape == EFiniteMagnetShape::Unsupported)
        return Refuse(OutStatus, "REFUSED_UNSUPPORTED_SHAPE", Label + ".shape unsupported; only cylinder/cuboid");
    Out = FiniteMagnetBody{};
    Out.Shape = In.Shape;
    const double D1 = In.D1, D2 = In.D2, D3 = In.D3;
    double Dims[3] = {D1, D2, D3};
    const int NDim = (In.Shape == EFiniteMagnetShape::Cylinder) ? 2 : 3;
    for (int I = 0; I < NDim; ++I)
    {
        if (!IsFiniteNumber(Dims[I])) return Refuse(OutStatus, "REFUSED_NONFINITE", Label + " dimension must be finite");
        if (Dims[I] <= 0.0 || Dims[I] < kFiniteMagnetMinDimM || Dims[I] > kFiniteMagnetMaxDimM)
            return Refuse(OutStatus, "REFUSED_INVALID_DIMENSION", Label + " dimension outside positive declared range");
    }
    if (In.Shape == EFiniteMagnetShape::Cylinder) Out.Dims = {D1, D2, 0.0};
    else Out.Dims = {D1, D2, D3};
    if (!IsFiniteNumber(In.M_A_per_m)) return Refuse(OutStatus, "REFUSED_NONFINITE", Label + ".M_A_per_m must be finite");
    if (In.M_A_per_m == 0.0 || std::abs(In.M_A_per_m) > kFiniteMagnetMaxAbsM)
        return Refuse(OutStatus, "REFUSED_INVALID_MAGNETIZATION", Label + ".M_A_per_m must be nonzero and within bound");
    Out.M = In.M_A_per_m;
    for (int I = 0; I < 3; ++I)
    {
        if (!IsFiniteNumber(In.Center[I])) return Refuse(OutStatus, "REFUSED_NONFINITE", Label + ".center_m must be finite");
        if (std::abs(In.Center[I]) > kFiniteMagnetMaxAbsCoordM)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", Label + ".center_m exceeds coordinate bound");
    }
    Out.Center = In.Center;
    if (!In.bHasRotation)
    {
        Out.R = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    }
    else
    {
        std::array<std::array<double, 3>, 3> R{};
        for (int I = 0; I < 9; ++I)
        {
            if (!IsFiniteNumber(In.Rotation[I])) return Refuse(OutStatus, "REFUSED_NONFINITE", Label + ".rotation must be finite");
            R[I / 3][I % 3] = In.Rotation[I];
        }
        double MaxOrtho = 0.0;
        for (int I = 0; I < 3; ++I)
            for (int J = 0; J < 3; ++J)
            {
                const double Dot = R[0][I] * R[0][J] + R[1][I] * R[1][J] + R[2][I] * R[2][J];
                MaxOrtho = std::max(MaxOrtho, std::abs(Dot - (I == J ? 1.0 : 0.0)));
            }
        const double Det = R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1])
                         - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0])
                         + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]);
        if (MaxOrtho > kFiniteMagnetRotOrthoTol || std::abs(Det - 1.0) > kFiniteMagnetRotDetTol)
            return Refuse(OutStatus, "REFUSED_INVALID_ROTATION", Label + ".rotation must be proper orthonormal");
        Out.R = R;
    }
    if (Out.Shape == EFiniteMagnetShape::Cylinder)
    {
        const double Rr = D1, L = D2;
        Out.VolumeM3 = 3.141592653589793238462643383279502884 * Rr * Rr * L;
        Out.CharLengthM = std::min(Rr, L);
        Out.BoundingRadiusM = std::sqrt(Rr * Rr + 0.25 * L * L);
    }
    else
    {
        const double Lx = D1, Ly = D2, Lz = D3;
        Out.VolumeM3 = Lx * Ly * Lz;
        Out.CharLengthM = std::min({Lx, Ly, Lz});
        Out.BoundingRadiusM = 0.5 * std::sqrt(Lx * Lx + Ly * Ly + Lz * Lz);
    }
    Out.NearBandM = kFiniteMagnetNearBoundaryRel * Out.CharLengthM;
    Out.MagneticMomentAm2 = Out.M * Out.VolumeM3;
    Out.PolarizationT = kFiniteMagnetMu0 * Out.M;
    return true;
}

void LocalSignedDistance(const FiniteMagnetBody& Body, const std::array<double, 3>& P, double& OutSigned, bool& bOutInside)
{
    if (Body.Shape == EFiniteMagnetShape::Cuboid)
    {
        const double Ax = 0.5 * Body.Dims[0], Ay = 0.5 * Body.Dims[1], Az = 0.5 * Body.Dims[2];
        const double Dx = std::abs(P[0]) - Ax, Dy = std::abs(P[1]) - Ay, Dz = std::abs(P[2]) - Az;
        if (Dx <= 0.0 && Dy <= 0.0 && Dz <= 0.0)
        {
            OutSigned = std::max({Dx, Dy, Dz}); bOutInside = true; return;
        }
        const double Px = std::max(Dx, 0.0), Py = std::max(Dy, 0.0), Pz = std::max(Dz, 0.0);
        OutSigned = std::sqrt(Px * Px + Py * Py + Pz * Pz); bOutInside = false; return;
    }
    const double Rr = Body.Dims[0], H = 0.5 * Body.Dims[1];
    const double Rho = std::hypot(P[0], P[1]);
    const double Dr = Rho - Rr, Dz = std::abs(P[2]) - H;
    if (Dr <= 0.0 && Dz <= 0.0)
    {
        OutSigned = std::max(Dr, Dz); bOutInside = true; return;
    }
    OutSigned = std::hypot(std::max(Dr, 0.0), std::max(Dz, 0.0)); bOutInside = false;
}

bool ValidatePairDomain(const FiniteMagnetBody& A, const FiniteMagnetBody& B, EmStatus& OutStatus)
{
    const std::array<double, 3> Diff = {B.Center[0] - A.Center[0], B.Center[1] - A.Center[1], B.Center[2] - A.Center[2]};
    const double D = Norm(Diff);
    const double Gap = D - A.BoundingRadiusM - B.BoundingRadiusM;
    const double Margin = kFiniteMagnetNearGapRel * std::max(A.BoundingRadiusM, B.BoundingRadiusM);
    if (D <= 0.0 || Gap < Margin)
        return Refuse(OutStatus, "REFUSED_NEAR_CONTACT_OR_OVERLAP", "bodies outside conservative separated domain");
    return true;
}

bool ValidateFieldProtocol(const FiniteMagnetProtocol& P, std::vector<FiniteMagnetBody>& OutBodies, std::array<double, 3>& OutPoint, EmStatus& OutStatus)
{
    OutBodies.clear();
    if (P.bCutOrStateTransfer)
        return Refuse(OutStatus, "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED", "magnet cutting/slicing/state transfer unsupported");
    if (P.bInvalidProtocol) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "invalid protocol");
    if (P.Bodies.empty()) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "field requires body or bodies");
    if (static_cast<int>(P.Bodies.size()) > kFiniteMagnetMaxBodies)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "body count exceeds max");
    for (std::size_t I = 0; I < P.Bodies.size(); ++I)
    {
        FiniteMagnetBody Body;
        if (!ValidateBody(P.Bodies[I], "bodies[" + std::to_string(I) + "]", Body, OutStatus)) return false;
        OutBodies.push_back(Body);
    }
    if (!P.bHasPoint) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "field requires point_m");
    for (int I = 0; I < 3; ++I)
    {
        if (!IsFiniteNumber(P.Point[I])) return Refuse(OutStatus, "REFUSED_NONFINITE", "point_m must be finite");
        if (std::abs(P.Point[I]) > kFiniteMagnetMaxAbsCoordM)
            return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "point_m exceeds coordinate bound");
    }
    OutPoint = P.Point;
    for (std::size_t I = 0; I < OutBodies.size(); ++I)
        for (std::size_t J = I + 1; J < OutBodies.size(); ++J)
            if (!ValidatePairDomain(OutBodies[I], OutBodies[J], OutStatus)) return false;
    return true;
}

bool FieldLocal(const FiniteMagnetBody& Body, const FiniteMagnetProtocol&, const std::array<double, 3>& PLocal,
    std::array<double, 3>& OutH, std::array<double, 3>& OutB)
{
    const std::vector<FiniteMagnetNode> Nodes = BuildFiniteMagnetNodes(Body, kFiniteMagnetFieldCuboidOrder,
        kFiniteMagnetFieldCylRadialOrder, kFiniteMagnetFieldCylAngularOrder);
    double Hx = 0.0, Hy = 0.0, Hz = 0.0;
    for (const auto& Nd : Nodes)
    {
        const double Q = Body.M * Nd.UnitChargeAreaWeight;
        const double Rx = PLocal[0] - Nd.X, Ry = PLocal[1] - Nd.Y, Rz = PLocal[2] - Nd.Z;
        const double R2 = Rx * Rx + Ry * Ry + Rz * Rz;
        const double InvR3 = 1.0 / (R2 * std::sqrt(R2));
        const double Coeff = kFiniteMagnetInv4Pi * Q * InvR3;
        Hx += Coeff * Rx; Hy += Coeff * Ry; Hz += Coeff * Rz;
    }
    OutH = {Hx, Hy, Hz};
    double Signed = 0.0; bool bInside = false;
    LocalSignedDistance(Body, PLocal, Signed, bInside);
    OutB = {kFiniteMagnetMu0 * (OutH[0]), kFiniteMagnetMu0 * (OutH[1]),
            kFiniteMagnetMu0 * (OutH[2] + (bInside ? Body.M : 0.0))};
    return true;
}
} // namespace

std::vector<FiniteMagnetNode> BuildFiniteMagnetNodes(const FiniteMagnetBody& Body, int CubOrder, int RadOrder, int AngOrder)
{
    std::vector<FiniteMagnetNode> Nodes;
    if (Body.Shape == EFiniteMagnetShape::Cuboid)
    {
        const double Ax = 0.5 * Body.Dims[0], Ay = 0.5 * Body.Dims[1], Az = 0.5 * Body.Dims[2];
        const auto G = GaussLegendre(CubOrder);
        for (const auto& Face : {std::pair<double, double>{1.0, Az}, {-1.0, -Az}})
        {
            for (const auto& [Xi, Wi] : G)
            {
                const double X = Ax * Xi, Wx = Ax * Wi;
                for (const auto& [Eta, Wj] : G)
                {
                    const double Y = Ay * Eta, Wy = Ay * Wj;
                    Nodes.push_back(FiniteMagnetNode{X, Y, Face.second, Face.first * Wx * Wy});
                }
            }
        }
    }
    else
    {
        const double Rr = Body.Dims[0], H = 0.5 * Body.Dims[1];
        const auto Gr = GaussLegendre(RadOrder);
        const auto Gp = GaussLegendre(AngOrder);
        std::vector<std::pair<double, double>> Radial, Angular;
        for (const auto& [Xi, Wi] : Gr)
        {
            const double S = 0.5 * Rr * (Xi + 1.0);
            const double Ws = 0.5 * Rr * Wi;
            Radial.emplace_back(S, S * Ws);
        }
        for (const auto& [Eta, Wj] : Gp)
        {
            const double Phi = 3.141592653589793238462643383279502884 * (Eta + 1.0);
            Angular.emplace_back(Phi, 3.141592653589793238462643383279502884 * Wj);
        }
        for (const auto& Face : {std::pair<double, double>{1.0, H}, {-1.0, -H}})
        {
            for (const auto& [S, Wr] : Radial)
            {
                for (const auto& [Phi, Wp] : Angular)
                {
                    Nodes.push_back(FiniteMagnetNode{S * std::cos(Phi), S * std::sin(Phi), Face.second, Face.first * Wr * Wp});
                }
            }
        }
    }
    return Nodes;
}

bool EvaluateFiniteMagnetField(const FiniteMagnetProtocol& Protocol, FiniteMagnetFieldResult& OutResult, EmStatus& OutStatus)
{
    OutResult = FiniteMagnetFieldResult{};
    std::vector<FiniteMagnetBody> Bodies;
    std::array<double, 3> Point{};
    if (!ValidateFieldProtocol(Protocol, Bodies, Point, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
    }
    std::array<double, 3> HWorld{0, 0, 0}, BWorld{0, 0, 0};
    for (const auto& Body : Bodies)
    {
        const std::array<double, 3> Delta = {Point[0] - Body.Center[0], Point[1] - Body.Center[1], Point[2] - Body.Center[2]};
        const auto PLocal = MatTVec(Body.R, Delta);
        double Signed = 0.0; bool bInside = false;
        LocalSignedDistance(Body, PLocal, Signed, bInside);
        if (std::abs(Signed) < Body.NearBandM)
        {
            OutResult.StatusCode = "REFUSED_NEAR_BOUNDARY";
            return Refuse(OutStatus, "REFUSED_NEAR_BOUNDARY", "query point within near-boundary band");
        }
        std::array<double, 3> HL{}, BL{};
        FieldLocal(Body, Protocol, PLocal, HL, BL);
        const auto HW = MatVec(Body.R, HL);
        const auto BW = MatVec(Body.R, BL);
        for (int I = 0; I < 3; ++I) { HWorld[I] += HW[I]; BWorld[I] += BW[I]; }
        OutResult.Regions.push_back(bInside ? "interior" : "exterior");
        OutResult.ClearancesM.push_back(bInside ? -Signed : Signed);
    }
    for (int I = 0; I < 3; ++I)
        if (!IsFiniteNumber(HWorld[I]) || !IsFiniteNumber(BWorld[I]))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "field evaluation nonfinite/overflow");
        }
    for (double B : BWorld)
        if (std::abs(B) > kFiniteMagnetMaxB_T)
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "B exceeds declared bound");
        }
    OutResult.bOk = true; OutResult.StatusCode = "OK"; OutResult.Operation = "field";
    OutResult.H_A_per_m = HWorld; OutResult.B_T = BWorld; OutResult.BodiesCount = static_cast<int>(Bodies.size());
    return Ok(OutStatus);
}

bool EvaluateFiniteMagnetPair(const FiniteMagnetProtocol& Protocol, FiniteMagnetPairResult& OutResult, EmStatus& OutStatus)
{
    OutResult = FiniteMagnetPairResult{};
    if (Protocol.bCutOrStateTransfer)
    {
        OutResult.StatusCode = "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED";
        return Refuse(OutStatus, "REFUSED_CUT_OR_STATE_TRANSFER_UNSUPPORTED", "magnet cutting/slicing/state transfer unsupported");
    }
    if (Protocol.bInvalidProtocol) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "invalid protocol");
    if (Protocol.Bodies.size() != 2) return Refuse(OutStatus, "REFUSED_INVALID_PROTOCOL", "pair requires exactly 2 bodies");
    FiniteMagnetBody A, B;
    if (!ValidateBody(Protocol.Bodies[0], "bodies[0]", A, OutStatus) ||
        !ValidateBody(Protocol.Bodies[1], "bodies[1]", B, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
    }
    if (!ValidatePairDomain(A, B, OutStatus))
    {
        OutResult.StatusCode = OutStatus.Code; OutResult.Reason = OutStatus.Message; return false;
    }
    std::array<std::array<double, 3>, 3> RaT{}, Rrel{};
    for (int I = 0; I < 3; ++I)
        for (int J = 0; J < 3; ++J) RaT[I][J] = A.R[J][I];
    Rrel = MatMul(RaT, B.R);
    const std::array<double, 3> DeltaC = {B.Center[0] - A.Center[0], B.Center[1] - A.Center[1], B.Center[2] - A.Center[2]};
    const auto CRel = MatTVec(A.R, DeltaC);
    const auto NodesA = BuildFiniteMagnetNodes(A, kFiniteMagnetPairCuboidOrder, kFiniteMagnetPairCylRadialOrder, kFiniteMagnetPairCylAngularOrder);
    const auto NodesB = BuildFiniteMagnetNodes(B, kFiniteMagnetPairCuboidOrder, kFiniteMagnetPairCylRadialOrder, kFiniteMagnetPairCylAngularOrder);
    struct BNode { double X, Y, Z, Uw; };
    std::vector<BNode> BRel;
    BRel.reserve(NodesB.size());
    for (const auto& Nd : NodesB)
    {
        const std::array<double, 3> V = {
            Rrel[0][0] * Nd.X + Rrel[0][1] * Nd.Y + Rrel[0][2] * Nd.Z + CRel[0],
            Rrel[1][0] * Nd.X + Rrel[1][1] * Nd.Y + Rrel[1][2] * Nd.Z + CRel[1],
            Rrel[2][0] * Nd.X + Rrel[2][1] * Nd.Y + Rrel[2][2] * Nd.Z + CRel[2]};
        BRel.push_back(BNode{V[0], V[1], V[2], Nd.UnitChargeAreaWeight});
    }
    const double Pref = kFiniteMagnetMu0 * kFiniteMagnetInv4Pi;
    double U = 0.0;
    std::array<double, 3> F1{0, 0, 0}, Tau1{0, 0, 0}, Tau2{0, 0, 0};
    for (const auto& N1 : NodesA)
    {
        const double Q1 = A.M * N1.UnitChargeAreaWeight;
        for (const auto& N2 : BRel)
        {
            const double Q2 = B.M * N2.Uw;
            const double Rx = N1.X - N2.X, Ry = N1.Y - N2.Y, Rz = N1.Z - N2.Z;
            const double R2 = Rx * Rx + Ry * Ry + Rz * Rz;
            if (R2 <= 0.0)
            {
                OutResult.StatusCode = "REFUSED_NEAR_CONTACT_OR_OVERLAP";
                return Refuse(OutStatus, "REFUSED_NEAR_CONTACT_OR_OVERLAP", "coincident quadrature nodes");
            }
            const double R = std::sqrt(R2);
            const double QQ = Pref * Q1 * Q2;
            U += QQ / R;
            const double InvR3 = 1.0 / (R2 * R);
            const double Fx = QQ * Rx * InvR3, Fy = QQ * Ry * InvR3, Fz = QQ * Rz * InvR3;
            F1[0] += Fx; F1[1] += Fy; F1[2] += Fz;
            Tau1[0] += N1.Y * Fz - N1.Z * Fy;
            Tau1[1] += N1.Z * Fx - N1.X * Fz;
            Tau1[2] += N1.X * Fy - N1.Y * Fx;
            const double Lx = N2.X - CRel[0], Ly = N2.Y - CRel[1], Lz = N2.Z - CRel[2];
            Tau2[0] += Ly * (-Fz) - Lz * (-Fy);
            Tau2[1] += Lz * (-Fx) - Lx * (-Fz);
            Tau2[2] += Lx * (-Fy) - Ly * (-Fx);
        }
    }
    const std::array<double, 3> F2 = {-F1[0], -F1[1], -F1[2]};
    const auto F1W = MatVec(A.R, F1);
    const auto F2W = MatVec(A.R, F2);
    const auto Tau1W = MatVec(A.R, Tau1);
    const auto Tau2W = MatVec(A.R, Tau2);
    for (int I = 0; I < 3; ++I)
        if (!IsFiniteNumber(U) || !IsFiniteNumber(F1W[I]) || !IsFiniteNumber(F2W[I]) ||
            !IsFiniteNumber(Tau1W[I]) || !IsFiniteNumber(Tau2W[I]))
        {
            OutResult.StatusCode = "REFUSED_OVERFLOW";
            return Refuse(OutStatus, "REFUSED_OVERFLOW", "pair interaction evaluation nonfinite/overflow");
        }
    if (std::abs(U) > kFiniteMagnetMaxEnergyJ || std::max({std::abs(F1W[0]), std::abs(F1W[1]), std::abs(F1W[2])}) > kFiniteMagnetMaxForceN ||
        std::max({std::abs(Tau1W[0]), std::abs(Tau1W[1]), std::abs(Tau1W[2]), std::abs(Tau2W[0]), std::abs(Tau2W[1]), std::abs(Tau2W[2])}) > kFiniteMagnetMaxTorqueNm)
    {
        OutResult.StatusCode = "REFUSED_OVERFLOW";
        return Refuse(OutStatus, "REFUSED_OVERFLOW", "pair interaction exceeds declared bounds");
    }
    const auto CaF1 = Cross(A.Center, F1W);
    const auto CbF2 = Cross(B.Center, F2W);
    OutResult.bOk = true; OutResult.StatusCode = "OK"; OutResult.Operation = "pair";
    OutResult.InteractionEnergyJ = U;
    OutResult.ForceOnA_N = F1W; OutResult.ForceOnB_N = F2W;
    OutResult.TorqueOnA_Nm = Tau1W; OutResult.TorqueOnB_Nm = Tau2W;
    for (int I = 0; I < 3; ++I)
    {
        OutResult.TotalTorqueAboutOriginNm[I] = Tau1W[I] + Tau2W[I] + CaF1[I] + CbF2[I];
        OutResult.ActionReactionForceResidualN[I] = F1W[I] + F2W[I];
        OutResult.TorqueBalanceResidualNm[I] = OutResult.TotalTorqueAboutOriginNm[I];
    }
    OutResult.CentersM = {A.Center, B.Center};
    OutResult.BoundingRadiiM = {A.BoundingRadiusM, B.BoundingRadiusM};
    OutResult.BoundingGapM = Norm(DeltaC) - A.BoundingRadiusM - B.BoundingRadiusM;
    OutResult.QuadratureNodes = {static_cast<int>(NodesA.size()), static_cast<int>(NodesB.size())};
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
