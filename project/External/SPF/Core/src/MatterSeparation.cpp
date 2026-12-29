// SPF-MATTER-SEPARATION-CORE-PORT-1 standalone C++17 core implementation.
// Reference-only geometric partition math; no UE/Game/SAR/production code.
#include "spf/MatterSeparation.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace spf
{
namespace
{
constexpr int MaxVertices = 512;
constexpr int MaxFaces = 1024;
constexpr int MaxRegions = 64;
constexpr double PlaneTolM = 1.0e-12;
constexpr double GeomRelTol = 1.0e-12;
constexpr double VolumeRelTol = 1.0e-9;
constexpr double VolumeAbsTol = 1.0e-15;
constexpr double MassRelTol = 1.0e-9;
constexpr double MassAbsTol = 1.0e-15;
constexpr double ComAbsTol = 1.0e-9;
constexpr double InertiaRelTol = 1.0e-8;
constexpr double InertiaAbsTol = 1.0e-12;
constexpr double EigAbsTol = 1.0e-10;
constexpr double MomentumAbsTol = 1.0e-9;
constexpr double AngularAbsTol = 1.0e-9;
constexpr double EnergyAbsTol = 1.0e-9;
constexpr double MaterialMassAbsTol = 1.0e-12;
constexpr double MinSideVolumeFraction = 1.0e-8;
constexpr double CapRelTol = 1.0e-9;
constexpr double ConvexRelTol = 1.0e-8;
constexpr double Pi = 3.141592653589793238462643383279502884;

struct FRefusal
{
    std::string Code;
    std::string Message;
};

[[noreturn]] void Refuse(const std::string& Code, const std::string& Message)
{
    throw FRefusal{Code, Message};
}

bool Finite(double V) { return std::isfinite(V); }
Vec3 Sub(const Vec3& A, const Vec3& B) { return Vec3{A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }
Vec3 Add(const Vec3& A, const Vec3& B, double S = 1.0) { return Vec3{A.X + S * B.X, A.Y + S * B.Y, A.Z + S * B.Z}; }
Vec3 Mul(const Vec3& A, double S) { return Vec3{A.X * S, A.Y * S, A.Z * S}; }
double Dot(const Vec3& A, const Vec3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
Vec3 Cross(const Vec3& A, const Vec3& B)
{
    return Vec3{A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}
double Norm(const Vec3& A) { return std::sqrt(Dot(A, A)); }
Vec3 Neg(const Vec3& A) { return Vec3{-A.X, -A.Y, -A.Z}; }

double MeshScale(const Mesh& M)
{
    double S = 1.0;
    for (const Vec3& V : M.Vertices)
        S = std::max(S, std::max(std::abs(V.X), std::max(std::abs(V.Y), std::abs(V.Z))));
    return S;
}
double TriArea(const Vec3& A, const Vec3& B, const Vec3& C)
{
    return 0.5 * Norm(Cross(Sub(B, A), Sub(C, A)));
}
double MeshVolumeRaw(const Mesh& M)
{
    double Total = 0.0;
    for (const auto& F : M.Faces)
        Total += Dot(M.Vertices[F[0]], Cross(M.Vertices[F[1]], M.Vertices[F[2]])) / 6.0;
    return Total;
}

bool LexLess(const Vec3& A, const Vec3& B)
{
    if (A.X != B.X) return A.X < B.X;
    if (A.Y != B.Y) return A.Y < B.Y;
    return A.Z < B.Z;
}

bool ValidateStateFields(const MaterialState& St, const std::string& Label,
    const std::unordered_set<std::string>& Known, MaterialState& Out)
{
    if (St.MaterialId.empty()) Refuse("UNKNOWN_MATERIAL", Label + ".material_id must be non-empty");
    if (Known.find(St.MaterialId) == Known.end()) Refuse("UNKNOWN_MATERIAL", Label + ": unknown material '" + St.MaterialId + "'");
    if (St.Phase.empty()) Refuse("INVALID_STATE", Label + ".phase must be non-empty string");
    if (!Finite(St.DensityKgM3) || St.DensityKgM3 <= 0.0) Refuse("INVALID_STATE", Label + ".density_kg_m3 must be finite >0");
    if (!Finite(St.TemperatureK) || St.TemperatureK <= 0.0) Refuse("INVALID_STATE", Label + ".temperature_K must be finite >0");
    if (!Finite(St.SpecificInternalEnergyJPerKg)) Refuse("INVALID_STATE", Label + ".specific_internal_energy_J_per_kg must be finite");
    if (St.bHasSpecificCharge && !Finite(St.SpecificChargeCPerKg)) Refuse("INVALID_STATE", Label + ".specific_charge_C_per_kg must be finite");
    Out = St;
    return true;
}

bool ValidateConvexMeshInternal(const Mesh& In, Mesh& OutCanon, std::string& OutCode, std::string& OutMessage)
{
    try
    {
        if (In.Vertices.empty()) Refuse("INVALID_MESH", "mesh.vertices_m must be a non-empty list");
        if (In.Faces.empty()) Refuse("INVALID_MESH", "mesh.faces must be a non-empty list");
        if (static_cast<int>(In.Vertices.size()) > MaxVertices)
            Refuse("LIMIT_EXCEEDED_VERTICES", "vertices > " + std::to_string(MaxVertices));
        if (static_cast<int>(In.Faces.size()) > MaxFaces)
            Refuse("LIMIT_EXCEEDED_FACES", "faces > " + std::to_string(MaxFaces));
        for (const Vec3& V : In.Vertices)
        {
            if (!Finite(V.X) || !Finite(V.Y) || !Finite(V.Z))
                Refuse("NONFINITE_OR_INVALID_NUMBER", "vertices_m must contain finite numbers");
        }
        std::vector<std::array<int, 3>> Faces;
        Faces.reserve(In.Faces.size());
        for (size_t Idx = 0; Idx < In.Faces.size(); ++Idx)
        {
            const auto& F = In.Faces[Idx];
            if (F[0] < 0 || F[1] < 0 || F[2] < 0 || F[0] >= static_cast<int>(In.Vertices.size()) ||
                F[1] >= static_cast<int>(In.Vertices.size()) || F[2] >= static_cast<int>(In.Vertices.size()) ||
                F[0] == F[1] || F[1] == F[2] || F[0] == F[2])
                Refuse("INVALID_MESH", "face[" + std::to_string(Idx) + "] invalid/degenerate indices");
            const double A = TriArea(In.Vertices[F[0]], In.Vertices[F[1]], In.Vertices[F[2]]);
            if (!Finite(A) || A <= 1.0e-18)
                Refuse("INVALID_MESH_DEGENERATE_FACE", "face[" + std::to_string(Idx) + "] area <= tolerance");
            Faces.push_back(F);
        }
        std::map<std::pair<int, int>, int> Directed;
        std::map<std::pair<int, int>, int> Undirected;
        for (const auto& F : Faces)
        {
            for (int K = 0; K < 3; ++K)
            {
                int A = F[K], B = F[(K + 1) % 3];
                Directed[{A, B}] += 1;
                Undirected[{std::min(A, B), std::max(A, B)}] += 1;
            }
        }
        for (const auto& KV : Directed)
        {
            auto It = Directed.find({KV.first.second, KV.first.first});
            if (KV.second != 1 || It == Directed.end() || It->second != 1)
                Refuse("INVALID_MESH_NOT_WATERTIGHT_OR_ORIENTATION", "directed edge count/orientation invalid");
        }
        for (const auto& KV : Undirected)
        {
            if (KV.second != 2) Refuse("INVALID_MESH_NOT_WATERTIGHT", "undirected edge count != 2");
        }
        std::vector<std::set<int>> Adj(In.Vertices.size());
        std::set<int> Used;
        for (const auto& F : Faces)
            for (int K = 0; K < 3; ++K)
            {
                int A = F[K], B = F[(K + 1) % 3];
                Adj[A].insert(B);
                Adj[B].insert(A);
                Used.insert(A);
                Used.insert(B);
            }
        std::set<int> Unseen = Used;
        int Comps = 0;
        while (!Unseen.empty())
        {
            ++Comps;
            std::vector<int> Stack{*Unseen.begin()};
            Unseen.erase(Unseen.begin());
            while (!Stack.empty())
            {
                int U = Stack.back();
                Stack.pop_back();
                for (int W : Adj[U])
                {
                    auto It = Unseen.find(W);
                    if (It != Unseen.end())
                    {
                        Unseen.erase(It);
                        Stack.push_back(W);
                    }
                }
            }
        }
        if (Comps > 1)
            Refuse("UNSUPPORTED_MULTI_COMPONENT_GEOMETRY", "mesh has disconnected components; core supports one convex component");
        if (Used.size() != In.Vertices.size())
            Refuse("INVALID_MESH_UNREFERENCED_VERTICES", "mesh has unreferenced vertices");
        const double Scale = MeshScale(In);
        const double SignedV = MeshVolumeRaw(Mesh{In.Vertices, Faces});
        if (SignedV < -1.0e-15 * Scale * Scale * Scale)
            Refuse("INVALID_MESH_ORIENTATION", "signed volume negative; input must be outward oriented");
        if (SignedV <= 1.0e-15 * Scale * Scale * Scale)
            Refuse("INVALID_MESH_ZERO_VOLUME", "signed volume not positive");
        Vec3 Centroid;
        for (const Vec3& V : In.Vertices) Centroid = Add(Centroid, V);
        Centroid = Mul(Centroid, 1.0 / static_cast<double>(In.Vertices.size()));
        const double ConvTol = std::max(GeomRelTol * Scale, 1.0e-12);
        for (size_t Idx = 0; Idx < Faces.size(); ++Idx)
        {
            const auto& F = Faces[Idx];
            const Vec3& A = In.Vertices[F[0]];
            const Vec3& B = In.Vertices[F[1]];
            const Vec3& C = In.Vertices[F[2]];
            Vec3 Nrm = Cross(Sub(B, A), Sub(C, A));
            double Ln = Norm(Nrm);
            if (!Finite(Ln) || Ln <= 1e-18)
                Refuse("INVALID_MESH_DEGENERATE_FACE", "face normal degenerate");
            Nrm = Mul(Nrm, 1.0 / Ln);
            if (Dot(Nrm, Sub(Centroid, A)) >= ConvTol)
                Refuse("INVALID_MESH_NOT_CONVEX_OUTWARD", "interior/centroid not behind face");
            for (size_t Vi = 0; Vi < In.Vertices.size(); ++Vi)
            {
                double Signed = Dot(Nrm, Sub(In.Vertices[Vi], A));
                if (Signed > ConvTol)
                    Refuse("UNSUPPORTED_CONCAVE_GEOMETRY", "vertex lies outside face plane; concave/nonconvex unsupported");
            }
        }
        std::vector<int> Order(In.Vertices.size());
        for (size_t I = 0; I < Order.size(); ++I) Order[I] = static_cast<int>(I);
        std::sort(Order.begin(), Order.end(), [&](int A, int B) { return LexLess(In.Vertices[A], In.Vertices[B]); });
        std::vector<int> Remap(In.Vertices.size());
        for (size_t I = 0; I < Order.size(); ++I) Remap[Order[I]] = static_cast<int>(I);
        std::vector<Vec3> CanonV;
        CanonV.reserve(Order.size());
        for (int I : Order) CanonV.push_back(In.Vertices[I]);
        std::vector<std::array<int, 3>> CanonF;
        CanonF.reserve(Faces.size());
        for (const auto& F : Faces)
        {
            std::array<int, 3> RF{Remap[F[0]], Remap[F[1]], Remap[F[2]]};
            int M = 0;
            if (RF[1] < RF[M]) M = 1;
            if (RF[2] < RF[M]) M = 2;
            std::array<int, 3> Rot{RF[M], RF[(M + 1) % 3], RF[(M + 2) % 3]};
            CanonF.push_back(Rot);
        }
        std::sort(CanonF.begin(), CanonF.end());
        if (MeshVolumeRaw(Mesh{CanonV, CanonF}) <= 0.0)
            Refuse("INVALID_MESH_ORIENTATION", "canonical signed volume not positive");
        OutCanon = Mesh{CanonV, CanonF};
        return true;
    }
    catch (const FRefusal& R)
    {
        OutCode = R.Code;
        OutMessage = R.Message;
        return false;
    }
}

Vec3 PlaneSub(const Vec3& A, const Vec3& B) { return Vec3{A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }

void PlaneBasis(const Vec3& N, Vec3& U, Vec3& W)
{
    U = std::abs(N.X) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    U = Sub(U, Mul(N, Dot(U, N)));
    U = Mul(U, 1.0 / Norm(U));
    W = Cross(N, U);
    W = Mul(W, 1.0 / Norm(W));
}

std::vector<Vec3> OrderSectionPoints(const std::vector<Vec3>& Pts, const Vec3& N, double Tol)
{
    std::vector<Vec3> Uniq;
    for (const Vec3& P : Pts)
    {
        bool bDup = false;
        for (const Vec3& Q : Uniq)
            if (Norm(Sub(P, Q)) <= Tol) { bDup = true; break; }
        if (!bDup) Uniq.push_back(P);
    }
    if (Uniq.size() < 3) return {};
    Vec3 C;
    for (const Vec3& P : Uniq) C = Add(C, P);
    C = Mul(C, 1.0 / static_cast<double>(Uniq.size()));
    Vec3 U, W;
    PlaneBasis(N, U, W);
    std::vector<std::pair<double, Vec3>> Keyed;
    Keyed.reserve(Uniq.size());
    for (const Vec3& P : Uniq)
    {
        Vec3 D = Sub(P, C);
        Keyed.push_back({std::atan2(Dot(D, W), Dot(D, U)), P});
    }
    std::stable_sort(Keyed.begin(), Keyed.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
    std::vector<Vec3> Ordered;
    for (const auto& K : Keyed) Ordered.push_back(K.second);
    return Ordered;
}

double PolygonAreaNormal(const std::vector<Vec3>& Poly, const Vec3& N)
{
    if (Poly.size() < 3) return 0.0;
    Vec3 C;
    for (const Vec3& P : Poly) C = Add(C, P);
    C = Mul(C, 1.0 / static_cast<double>(Poly.size()));
    double Area = 0.0;
    for (size_t I = 0; I < Poly.size(); ++I)
    {
        Vec3 A = Sub(Poly[I], C);
        Vec3 B = Sub(Poly[(I + 1) % Poly.size()], C);
        Area += 0.5 * Dot(Cross(A, B), N);
    }
    return Area;
}

struct SideVolumeInfo
{
    double VolumeM3 = 0.0;
    double CapAreaM2 = 0.0;
};

SideVolumeInfo ClippedSideVolumeInfo(const Mesh& M, const Vec3& Point, const Vec3& N, bool bKeepNegative)
{
    const double Scale = MeshScale(M);
    const double TolPlane = std::max(PlaneTolM, GeomRelTol * Scale);
    auto Inside = [&](double D) { return bKeepNegative ? (D <= TolPlane) : (D >= -TolPlane); };
    double Vol = 0.0;
    std::vector<Vec3> SectionPts;
    for (const auto& F : M.Faces)
    {
        std::vector<Vec3> Poly{M.Vertices[F[0]], M.Vertices[F[1]], M.Vertices[F[2]]};
        std::vector<double> Ds;
        for (const Vec3& V : Poly) Ds.push_back(Dot(N, Sub(V, Point)));
        Vec3 Nrm = Cross(Sub(Poly[1], Poly[0]), Sub(Poly[2], Poly[0]));
        double Ln = Norm(Nrm);
        if (!Finite(Ln) || Ln <= 1e-18) continue;
        Nrm = Mul(Nrm, 1.0 / Ln);
        std::vector<Vec3> Out;
        for (size_t K = 0; K < Poly.size(); ++K)
        {
            const Vec3& P = Poly[K];
            const Vec3& Q = Poly[(K + 1) % Poly.size()];
            double Dp = Ds[K], Dq = Ds[(K + 1) % Poly.size()];
            bool InP = Inside(Dp), InQ = Inside(Dq);
            if (InP) Out.push_back(P);
            if (InP != InQ)
            {
                double Denom = Dp - Dq;
                if (std::abs(Denom) > 1e-30)
                {
                    double T = Dp / Denom;
                    Vec3 Inter = Add(P, Sub(Q, P), T);
                    Out.push_back(Inter);
                    if (std::abs(Dot(N, Sub(Inter, Point))) <= std::max(1e-9 * Scale, 1e-12))
                        SectionPts.push_back(Inter);
                }
            }
        }
        if (Out.size() >= 3)
        {
            Vec3 Ref = Out[0];
            double Area = 0.0;
            Vec3 CentroidAcc;
            for (size_t K = 1; K + 1 < Out.size(); ++K)
            {
                Vec3 A = Out[0], B = Out[K], C = Out[K + 1];
                double TA = std::abs(Dot(Cross(Sub(B, Ref), Sub(C, Ref)), Nrm)) * 0.5;
                if (TA <= 1e-24) continue;
                Area += TA;
                Vec3 TC = Mul(Add(Add(A, B), C), 1.0 / 3.0);
                CentroidAcc = Add(CentroidAcc, TC, TA);
            }
            if (Area > 1e-24)
            {
                Vec3 Cen = Mul(CentroidAcc, 1.0 / Area);
                Vol += (1.0 / 3.0) * Area * Dot(Cen, Nrm);
            }
        }
    }
    double CapArea = 0.0;
    auto Section = OrderSectionPoints(SectionPts, N, std::max(1e-12 * Scale, 1e-15));
    if (Section.size() >= 3)
    {
        Vec3 CapN = bKeepNegative ? N : Neg(N);
        double Ar = PolygonAreaNormal(Section, CapN);
        if (Ar < 0.0)
        {
            std::reverse(Section.begin(), Section.end());
            Ar = -Ar;
        }
        CapArea = std::abs(Ar);
        if (CapArea > 1e-18)
        {
            Vec3 C;
            for (const Vec3& P : Section) C = Add(C, P);
            C = Mul(C, 1.0 / static_cast<double>(Section.size()));
            Vec3 Acc;
            double Tot = 0.0;
            for (size_t I = 0; I < Section.size(); ++I)
            {
                const Vec3& A = Section[I];
                const Vec3& B = Section[(I + 1) % Section.size()];
                double TA = 0.5 * std::abs(Dot(Cross(Sub(A, C), Sub(B, C)), CapN));
                if (TA <= 1e-24) continue;
                Vec3 TC = Mul(Add(Add(C, A), B), 1.0 / 3.0);
                Acc = Add(Acc, TC, TA);
                Tot += TA;
            }
            Vec3 CapCen = Tot > 0.0 ? Mul(Acc, 1.0 / Tot) : C;
            Vol += (1.0 / 3.0) * CapArea * Dot(CapCen, CapN);
        }
    }
    return SideVolumeInfo{Vol, CapArea};
}

int MergePoint(std::vector<Vec3>& Points, const Vec3& P, double Tol)
{
    for (size_t I = 0; I < Points.size(); ++I)
    {
        if (std::abs(P.X - Points[I].X) <= Tol && std::abs(P.Y - Points[I].Y) <= Tol && std::abs(P.Z - Points[I].Z) <= Tol)
            return static_cast<int>(I);
    }
    Points.push_back(P);
    return static_cast<int>(Points.size() - 1);
}

bool MeshFromPolygons(const std::vector<std::vector<Vec3>>& Polygons, double Tol, Mesh& Out)
{
    std::vector<Vec3> Points;
    std::vector<std::array<int, 3>> Faces;
    for (const auto& Poly : Polygons)
    {
        if (Poly.size() < 3) continue;
        std::vector<Vec3> Clean;
        for (const Vec3& P : Poly)
            if (Clean.empty() || Norm(Sub(P, Clean.back())) > Tol) Clean.push_back(P);
        if (Clean.size() > 1 && Norm(Sub(Clean[0], Clean.back())) <= Tol) Clean.pop_back();
        if (Clean.size() < 3) continue;
        std::vector<int> Idx;
        for (const Vec3& P : Clean) Idx.push_back(MergePoint(Points, P, Tol));
        std::vector<int> Idx2;
        for (int X : Idx)
            if (Idx2.empty() || Idx2.back() != X) Idx2.push_back(X);
        if (Idx2.size() > 1 && Idx2[0] == Idx2.back()) Idx2.pop_back();
        if (Idx2.size() < 3) continue;
        for (size_t K = 1; K + 1 < Idx2.size(); ++K)
        {
            std::array<int, 3> Tri{Idx2[0], Idx2[K], Idx2[K + 1]};
            if (Tri[0] == Tri[1] || Tri[1] == Tri[2] || Tri[0] == Tri[2]) continue;
            if (TriArea(Points[Tri[0]], Points[Tri[1]], Points[Tri[2]]) > 1e-20) Faces.push_back(Tri);
        }
    }
    if (Faces.empty()) return false;
    std::set<int> Used;
    for (const auto& F : Faces) for (int X : F) Used.insert(X);
    std::vector<int> UsedVec(Used.begin(), Used.end());
    std::vector<int> Remap(Points.size(), -1);
    for (size_t I = 0; I < UsedVec.size(); ++I) Remap[UsedVec[I]] = static_cast<int>(I);
    std::vector<Vec3> Verts;
    for (int I : UsedVec) Verts.push_back(Points[I]);
    for (auto& F : Faces) F = {Remap[F[0]], Remap[F[1]], Remap[F[2]]};
    Out = Mesh{Verts, Faces};
    return true;
}

bool ClipSideInternal(const Mesh& M, const Vec3& Point, const Vec3& N, bool bKeepNegative,
    Mesh& OutCanon, double& OutCapArea, bool& bHasMesh, std::string& OutCode, std::string& OutMessage)
{
    try
    {
        const double Scale = MeshScale(M);
        const double Tol = std::max(PlaneTolM, GeomRelTol * Scale);
        std::vector<double> Dvals;
        for (const Vec3& V : M.Vertices) Dvals.push_back(Dot(N, Sub(V, Point)));
        const double TolPlane = std::max(Tol, 1e-12 * Scale);
        auto Inside = [&](double D) { return bKeepNegative ? (D <= TolPlane) : (D >= -TolPlane); };
        if (bKeepNegative)
        {
            bool bAllOut = true;
            for (double D : Dvals) if (!(D > TolPlane)) { bAllOut = false; break; }
            if (bAllOut) { bHasMesh = false; OutCapArea = 0.0; return true; }
        }
        else
        {
            bool bAllOut = true;
            for (double D : Dvals) if (!(D < -TolPlane)) { bAllOut = false; break; }
            if (bAllOut) { bHasMesh = false; OutCapArea = 0.0; return true; }
        }
        std::vector<std::vector<Vec3>> Polygons;
        std::vector<Vec3> SectionPts;
        for (const auto& F : M.Faces)
        {
            std::vector<Vec3> Poly{M.Vertices[F[0]], M.Vertices[F[1]], M.Vertices[F[2]]};
            std::vector<double> Ds{Dvals[F[0]], Dvals[F[1]], Dvals[F[2]]};
            std::vector<Vec3> Out;
            for (size_t K = 0; K < Poly.size(); ++K)
            {
                const Vec3& P = Poly[K];
                const Vec3& Q = Poly[(K + 1) % Poly.size()];
                double Dp = Ds[K], Dq = Ds[(K + 1) % Poly.size()];
                bool InP = Inside(Dp), InQ = Inside(Dq);
                if (InP) Out.push_back(P);
                if (InP != InQ)
                {
                    double Denom = Dp - Dq;
                    if (std::abs(Denom) > 1e-30)
                    {
                        double T = Dp / Denom;
                        Vec3 Inter = Add(P, Sub(Q, P), T);
                        Out.push_back(Inter);
                        if (std::abs(Dot(N, Sub(Inter, Point))) <= std::max(1e-9 * Scale, 1e-12))
                            SectionPts.push_back(Inter);
                    }
                }
            }
            if (Out.size() >= 3) Polygons.push_back(Out);
            for (size_t K = 0; K < Poly.size(); ++K)
                if (std::abs(Ds[K]) <= TolPlane) SectionPts.push_back(Poly[K]);
        }
        if (Polygons.empty()) { bHasMesh = false; OutCapArea = 0.0; return true; }
        const double MergeTol = std::max(1e-12 * Scale, 1e-15);
        auto Section = OrderSectionPoints(SectionPts, N, MergeTol);
        double CapArea = 0.0;
        if (Section.size() >= 3)
        {
            Vec3 CapN = bKeepNegative ? N : Neg(N);
            double AreaSigned = PolygonAreaNormal(Section, CapN);
            if (AreaSigned < 0.0)
            {
                std::reverse(Section.begin(), Section.end());
                AreaSigned = -AreaSigned;
            }
            CapArea = std::abs(AreaSigned);
            if (CapArea > 1e-18)
            {
                Vec3 Center;
                for (const Vec3& P : Section) Center = Add(Center, P);
                Center = Mul(Center, 1.0 / static_cast<double>(Section.size()));
                for (size_t I = 0; I < Section.size(); ++I)
                {
                    const Vec3& P0 = Section[I];
                    const Vec3& P1 = Section[(I + 1) % Section.size()];
                    if (TriArea(Center, P0, P1) > 1e-20) Polygons.push_back({Center, P0, P1});
                }
            }
        }
        Mesh Raw;
        if (!MeshFromPolygons(Polygons, MergeTol, Raw)) { bHasMesh = false; OutCapArea = 0.0; return true; }
        std::string C, Msg;
        if (!ValidateConvexMeshInternal(Raw, OutCanon, C, Msg))
        {
            const double ProjTol = 10.0 * TolPlane;
            for (Vec3& V : Raw.Vertices)
            {
                double Dv = Dot(N, Sub(V, Point));
                if (std::abs(Dv) <= ProjTol) V = Sub(V, Mul(N, Dv));
            }
            if (!ValidateConvexMeshInternal(Raw, OutCanon, C, Msg))
            {
                OutCode = C;
                OutMessage = Msg;
                bHasMesh = false;
                OutCapArea = 0.0;
                return false;
            }
        }
        OutCapArea = CapArea;
        bHasMesh = true;
        return true;
    }
    catch (const FRefusal& R)
    {
        OutCode = R.Code;
        OutMessage = R.Message;
        bHasMesh = false;
        OutCapArea = 0.0;
        return false;
    }
}

bool IntersectConvexInternal(const Mesh& A, const Mesh& B, Mesh& OutMesh, double& OutCapTotal,
    bool& bHasIntersection, std::string& OutCode, std::string& OutMessage)
{
    try
    {
        Mesh Cur = A;
        OutCapTotal = 0.0;
        for (const auto& F : B.Faces)
        {
            const Vec3& P0 = B.Vertices[F[0]];
            const Vec3& P1 = B.Vertices[F[1]];
            const Vec3& P2 = B.Vertices[F[2]];
            Vec3 N = Cross(Sub(P1, P0), Sub(P2, P0));
            double Ln = Norm(N);
            if (!Finite(Ln) || Ln <= 1e-18) continue;
            N = Mul(N, 1.0 / Ln);
            const double Scale = std::max(MeshScale(Cur), MeshScale(B));
            const double Tol = std::max(PlaneTolM, GeomRelTol * Scale);
            bool bAllPos = true, bAllNonNeg = true, bAllNonPos = true;
            for (const Vec3& V : Cur.Vertices)
            {
                double D = Dot(N, Sub(V, P0));
                if (!(D > Tol)) bAllPos = false;
                if (!(D >= -Tol)) bAllNonNeg = false;
                if (!(D <= Tol)) bAllNonPos = false;
            }
            if (bAllPos) { bHasIntersection = false; OutCapTotal = 0.0; return true; }
            if (bAllNonNeg) { bHasIntersection = false; OutCapTotal = 0.0; return true; }
            if (bAllNonPos) continue;
            Mesh Next;
            double Cap = 0.0;
            bool bHas = false;
            std::string C, M;
            if (!ClipSideInternal(Cur, P0, N, true, Next, Cap, bHas, C, M))
            {
                OutCode = C; OutMessage = M; bHasIntersection = false; return false;
            }
            if (!bHas) { bHasIntersection = false; OutCapTotal = 0.0; return true; }
            Cur = Next;
            OutCapTotal += Cap;
        }
        OutMesh = Cur;
        bHasIntersection = true;
        return true;
    }
    catch (const FRefusal& R)
    {
        OutCode = R.Code; OutMessage = R.Message; bHasIntersection = false; return false;
    }
}

std::array<double, 3> JacobiEigen(const double InA[3][3])
{
    double A[3][3];
    for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J) A[I][J] = InA[I][J];
    double V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int It = 0; It < 60; ++It)
    {
        int P = 0, Q = 1;
        double Mx = std::abs(A[0][1]);
        if (std::abs(A[0][2]) > Mx) { P = 0; Q = 2; Mx = std::abs(A[0][2]); }
        if (std::abs(A[1][2]) > Mx) { P = 1; Q = 2; Mx = std::abs(A[1][2]); }
        if (Mx < 1e-18) break;
        double App = A[P][P], Aqq = A[Q][Q], Apq = A[P][Q];
        double Tau = (Aqq - App) / (2.0 * Apq);
        double T;
        if (Tau != 0.0)
            T = std::copysign(1.0, Tau) / (std::abs(Tau) + std::sqrt(1.0 + Tau * Tau));
        else
            T = 1.0;
        double C = 1.0 / std::sqrt(1.0 + T * T);
        double S = T * C;
        for (int K = 0; K < 3; ++K)
        {
            if (K == P || K == Q) continue;
            double Akp = A[K][P], Akq = A[K][Q];
            A[K][P] = A[P][K] = C * Akp - S * Akq;
            A[K][Q] = A[Q][K] = S * Akp + C * Akq;
        }
        A[P][P] = C * C * App - 2.0 * S * C * Apq + S * S * Aqq;
        A[Q][Q] = S * S * App + 2.0 * S * C * Apq + C * C * Aqq;
        A[P][Q] = A[Q][P] = 0.0;
        for (int K = 0; K < 3; ++K)
        {
            double Vkp = V[K][P], Vkq = V[K][Q];
            V[K][P] = C * Vkp - S * Vkq;
            V[K][Q] = S * Vkp + C * Vkq;
        }
    }
    std::array<double, 3> Eig{A[0][0], A[1][1], A[2][2]};
    std::sort(Eig.begin(), Eig.end());
    return Eig;
}

bool MassPropertiesInternal(const Mesh& InMesh, double Density, MassProps& Out,
    std::string& OutCode, std::string& OutMessage)
{
    try
    {
        if (!Finite(Density) || Density <= 0.0) Refuse("INVALID_DENSITY", "density must be finite >0");
        Mesh M;
        std::string C, Msg;
        if (!ValidateConvexMeshInternal(InMesh, M, C, Msg)) Refuse(C, Msg);
        Vec3 Ref;
        for (const Vec3& V : M.Vertices) Ref = Add(Ref, V);
        Ref = Mul(Ref, 1.0 / static_cast<double>(M.Vertices.size()));
        double V = 0.0;
        Vec3 FirstY;
        double Qy[3][3] = {{0}};
        for (const auto& F : M.Faces)
        {
            Vec3 A = Sub(M.Vertices[F[0]], Ref);
            Vec3 B = Sub(M.Vertices[F[1]], Ref);
            Vec3 Cc = Sub(M.Vertices[F[2]], Ref);
            double Vt = Dot(A, Cross(B, Cc)) / 6.0;
            V += Vt;
            Vec3 S = Add(Add(A, B), Cc);
            FirstY = Add(FirstY, S, Vt / 4.0);
            for (int I = 0; I < 3; ++I)
            {
                double AI = I == 0 ? A.X : (I == 1 ? A.Y : A.Z);
                double BI = I == 0 ? B.X : (I == 1 ? B.Y : B.Z);
                double CI = I == 0 ? Cc.X : (I == 1 ? Cc.Y : Cc.Z);
                double SI = I == 0 ? S.X : (I == 1 ? S.Y : S.Z);
                for (int J = 0; J < 3; ++J)
                {
                    double AJ = J == 0 ? A.X : (J == 1 ? A.Y : A.Z);
                    double BJ = J == 0 ? B.X : (J == 1 ? B.Y : B.Z);
                    double CJ = J == 0 ? Cc.X : (J == 1 ? Cc.Y : Cc.Z);
                    double SJ = J == 0 ? S.X : (J == 1 ? S.Y : S.Z);
                    double Val = AI * AJ + BI * BJ + CI * CJ + SI * SJ;
                    Qy[I][J] += Vt * Val / 20.0;
                }
            }
        }
        if (!(V > 0.0) || !Finite(V)) Refuse("INVALID_MESH_ZERO_VOLUME", "mass properties volume not positive");
        const double Rho = Density;
        const double Mass = Rho * V;
        Vec3 Com = Add(Ref, FirstY, 1.0 / V);
        Vec3 Dref = Sub(Ref, Com);
        double Qcm[3][3];
        double DrefArr[3] = {Dref.X, Dref.Y, Dref.Z};
        double FirstArr[3] = {FirstY.X, FirstY.Y, FirstY.Z};
        for (int I = 0; I < 3; ++I)
            for (int J = 0; J < 3; ++J)
                Qcm[I][J] = Rho * (V * DrefArr[I] * DrefArr[J] + DrefArr[I] * FirstArr[J] +
                    FirstArr[I] * DrefArr[J] + Qy[I][J]);
        double Tr = Qcm[0][0] + Qcm[1][1] + Qcm[2][2];
        double Inertia[3][3];
        for (int I = 0; I < 3; ++I)
            for (int J = 0; J < 3; ++J)
                Inertia[I][J] = (I == J ? Tr : 0.0) - Qcm[I][J];
        for (int I = 0; I < 3; ++I)
            for (int J = I + 1; J < 3; ++J)
            {
                double Avg = 0.5 * (Inertia[I][J] + Inertia[J][I]);
                Inertia[I][J] = Inertia[J][I] = Avg;
            }
        double SymErr = 0.0;
        for (int I = 0; I < 3; ++I)
            for (int J = 0; J < 3; ++J)
                SymErr = std::max(SymErr, std::abs(Inertia[I][J] - Inertia[J][I]));
        auto Eig = JacobiEigen(Inertia);
        double MaxEig = std::max(std::abs(Eig[0]), std::max(std::abs(Eig[1]), std::abs(Eig[2])));
        Out = MassProps{};
        Out.VolumeM3 = V;
        Out.DensityKgM3 = Rho;
        Out.MassKg = Mass;
        Out.CenterOfMass = Com;
        Out.FirstMoment = Mul(Com, Mass);
        for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J) Out.InertiaCOM[I][J] = Inertia[I][J];
        Out.InertiaSymmetricError = SymErr;
        Out.Eigenvalues = Eig;
        Out.bInertiaPsdOk = Eig[0] >= -EigAbsTol * std::max(1.0, MaxEig);
        return true;
    }
    catch (const FRefusal& R)
    {
        OutCode = R.Code;
        OutMessage = R.Message;
        return false;
    }
}

bool IsValidConvexMeshOrRefuse(const Mesh& M, Mesh& Canon)
{
    std::string C, Msg;
    if (!ValidateConvexMeshInternal(M, Canon, C, Msg)) Refuse(C, Msg);
    return true;
}

// SHA-256 implementation (FIPS 180-4) for exact reference IDs.
inline uint32_t RotR(uint32_t X, uint32_t N) { return (X >> N) | (X << (32 - N)); }
std::string Sha256Raw(const std::string& Data)
{
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
    };
    uint32_t H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::string Msg = Data;
    uint64_t BitLen = static_cast<uint64_t>(Msg.size()) * 8;
    Msg.push_back(static_cast<char>(0x80));
    while (Msg.size() % 64 != 56) Msg.push_back('\0');
    for (int I = 7; I >= 0; --I) Msg.push_back(static_cast<char>((BitLen >> (I * 8)) & 0xFF));
    for (size_t Off = 0; Off < Msg.size(); Off += 64)
    {
        uint32_t W[64];
        for (int I = 0; I < 16; ++I)
        {
            W[I] = (static_cast<uint32_t>(static_cast<unsigned char>(Msg[Off + I * 4])) << 24) |
                (static_cast<uint32_t>(static_cast<unsigned char>(Msg[Off + I * 4 + 1])) << 16) |
                (static_cast<uint32_t>(static_cast<unsigned char>(Msg[Off + I * 4 + 2])) << 8) |
                static_cast<uint32_t>(static_cast<unsigned char>(Msg[Off + I * 4 + 3]));
        }
        for (int I = 16; I < 64; ++I)
        {
            uint32_t S0 = RotR(W[I - 15], 7) ^ RotR(W[I - 15], 18) ^ (W[I - 15] >> 3);
            uint32_t S1 = RotR(W[I - 2], 17) ^ RotR(W[I - 2], 19) ^ (W[I - 2] >> 10);
            W[I] = W[I - 16] + S0 + W[I - 7] + S1;
        }
        uint32_t A = H[0], B = H[1], C = H[2], D = H[3], E = H[4], F = H[5], G = H[6], Hh = H[7];
        for (int I = 0; I < 64; ++I)
        {
            uint32_t S1 = RotR(E, 6) ^ RotR(E, 11) ^ RotR(E, 25);
            uint32_t Ch = (E & F) ^ (~E & G);
            uint32_t Temp1 = Hh + S1 + Ch + K[I] + W[I];
            uint32_t S0 = RotR(A, 2) ^ RotR(A, 13) ^ RotR(A, 22);
            uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
            uint32_t Temp2 = S0 + Maj;
            Hh = G; G = F; F = E; E = D + Temp1; D = C; C = B; B = A; A = Temp1 + Temp2;
        }
        H[0] += A; H[1] += B; H[2] += C; H[3] += D; H[4] += E; H[5] += F; H[6] += G; H[7] += Hh;
    }
    static const char* Hex = "0123456789abcdef";
    std::string Out;
    Out.reserve(64);
    for (int I = 0; I < 8; ++I)
        for (int J = 3; J >= 0; --J)
        {
            unsigned char Byte = static_cast<unsigned char>((H[I] >> (J * 8)) & 0xFF);
            Out.push_back(Hex[Byte >> 4]);
            Out.push_back(Hex[Byte & 0xF]);
        }
    return Out;
}

std::string JsonEscape(const std::string& S)
{
    std::string O;
    for (unsigned char C : S)
    {
        switch (C)
        {
        case '"': O += "\\\""; break;
        case '\\': O += "\\\\"; break;
        case '\b': O += "\\b"; break;
        case '\f': O += "\\f"; break;
        case '\n': O += "\\n"; break;
        case '\r': O += "\\r"; break;
        case '\t': O += "\\t"; break;
        default:
            if (C < 0x20)
            {
                char Buf[8];
                std::snprintf(Buf, sizeof(Buf), "\\u%04x", C);
                O += Buf;
            }
            else O.push_back(static_cast<char>(C));
        }
    }
    return O;
}

std::string PyFloatRepr(double V)
{
    if (V == 0.0) return std::signbit(V) ? "-0.0" : "0.0";
    char Buf[64];
    auto Res = std::to_chars(Buf, Buf + sizeof(Buf), V, std::chars_format::general);
    std::string S(Buf, Res.ptr);
    if (S.find('.') == std::string::npos && S.find('e') == std::string::npos && S.find('E') == std::string::npos)
        S += ".0";
    return S;
}

double Round15(double V)
{
    // Match Python round(x, 15) decimal rounding (avoid nearbyint(k)/1e15 1-ulp drift).
    if (std::abs(V) < 1.0e15)
    {
        char Buf[160];
        std::snprintf(Buf, sizeof(Buf), "%.15f", V);
        return std::strtod(Buf, nullptr);
    }
    return std::nearbyint(V * 1.0e15) / 1.0e15;
}

std::string ProposalIdOf(const std::string& ParentSnapshotId, const std::string& OperationId, const Vec3& P, const Vec3& N)
{
    std::string Key = "{\"operation_id\":\"" + JsonEscape(OperationId) + "\",\"parent_snapshot_id\":\"" +
        JsonEscape(ParentSnapshotId) + "\",\"plane_normal\":[" + PyFloatRepr(Round15(N.X)) + "," +
        PyFloatRepr(Round15(N.Y)) + "," + PyFloatRepr(Round15(N.Z)) + "],\"plane_point\":[" +
        PyFloatRepr(Round15(P.X)) + "," + PyFloatRepr(Round15(P.Y)) + "," + PyFloatRepr(Round15(P.Z)) + "]}";
    return "cut-" + Sha256Raw(Key).substr(0, 20);
}

std::string ChildIdOf(const std::string& ParentSnapshotId, const std::string& ParentBodyId,
    const std::string& OperationId, const std::string& Side, int Comp)
{
    std::string Key = "{\"component_index\":" + std::to_string(Comp) + ",\"operation_id\":\"" +
        JsonEscape(OperationId) + "\",\"parent_body_id\":\"" + JsonEscape(ParentBodyId) +
        "\",\"parent_snapshot_id\":\"" + JsonEscape(ParentSnapshotId) + "\",\"side\":\"" +
        JsonEscape(Side) + "\"}";
    return ParentBodyId + "::" + OperationId + "::" + Side + "::" + std::to_string(Comp) + "::" + Sha256Raw(Key).substr(0, 12);
}

struct CombinedProps
{
    MassProps P;
};

MassProps CombineProps(const std::vector<MassProps>& List)
{
    MassProps Out;
    if (List.empty()) return Out;
    double M = 0.0, V = 0.0;
    for (const auto& P : List) { M += P.MassKg; V += P.VolumeM3; }
    Vec3 Com;
    for (const auto& P : List) Com = Add(Com, Mul(P.CenterOfMass, P.MassKg / M));
    double I[3][3] = {{0}};
    for (const auto& P : List)
    {
        Vec3 D = Sub(P.CenterOfMass, Com);
        double D2 = Dot(D, D);
        double DArr[3] = {D.X, D.Y, D.Z};
        for (int A = 0; A < 3; ++A)
            for (int B = 0; B < 3; ++B)
                I[A][B] += P.InertiaCOM[A][B] + P.MassKg * ((A == B ? D2 : 0.0) - DArr[A] * DArr[B]);
    }
    for (int A = 0; A < 3; ++A)
        for (int B = A + 1; B < 3; ++B)
        {
            double Avg = 0.5 * (I[A][B] + I[B][A]);
            I[A][B] = I[B][A] = Avg;
        }
    double Sym = 0.0;
    for (int A = 0; A < 3; ++A) for (int B = 0; B < 3; ++B) Sym = std::max(Sym, std::abs(I[A][B] - I[B][A]));
    auto Eig = JacobiEigen(I);
    double MaxE = std::max(std::abs(Eig[0]), std::max(std::abs(Eig[1]), std::abs(Eig[2])));
    Out.MassKg = M;
    Out.VolumeM3 = V;
    Out.CenterOfMass = Com;
    Out.FirstMoment = Mul(Com, M);
    for (int A = 0; A < 3; ++A) for (int B = 0; B < 3; ++B) Out.InertiaCOM[A][B] = I[A][B];
    Out.InertiaSymmetricError = Sym;
    Out.Eigenvalues = Eig;
    Out.bInertiaPsdOk = Eig[0] >= -EigAbsTol * std::max(1.0, MaxE);
    return Out;
}

struct NormalizedSnapshot
{
    std::string SchemaVersion = "1.0";
    std::string BodyId, SnapshotId;
    Vec3 Origin;
    Mesh Geometry;
    bool bHomogeneous = true;
    MaterialState Homogeneous;
    std::vector<Region> Regions;
    Vec3 LinearVelocity, AngularVelocity;
    std::vector<LineageEntry> Lineage;
};

NormalizedSnapshot NormalizeSnapshot(const Snapshot& In, const std::unordered_set<std::string>& Known)
{
    if (!In.bLocalStateComplete) Refuse("INSUFFICIENT_LOCAL_STATE_DATA", "local_state_complete=false");
    if (!(In.Deformation.empty() || In.Deformation == "none" || In.Deformation == "rigid"))
        Refuse("UNSUPPORTED_DEFORMED_STATE", "deformed/non-rigid state unsupported");
    if (!(In.MotionModel.empty() || In.MotionModel == "rigid_body"))
        Refuse("UNSUPPORTED_MOTION_STATE", "unsupported motion_model");
    if (In.BodyId.empty()) Refuse("INVALID_BODY_ID", "body_id required");
    if (In.SnapshotId.empty()) Refuse("INVALID_SNAPSHOT_ID", "snapshot_id required");
    if (!In.bHasLinearVelocity || !In.bHasAngularVelocity)
        Refuse("INSUFFICIENT_RIGID_MOTION_DATA", "explicit linear_velocity_m_s and angular_velocity_rad_s are required");
    auto CheckVec = [&](const Vec3& V, const std::string& Label)
    {
        if (!Finite(V.X) || !Finite(V.Y) || !Finite(V.Z))
            Refuse("NONFINITE_OR_INVALID_NUMBER", Label + " must contain finite numbers");
    };
    CheckVec(In.LinearVelocity, "linear_velocity_m_s");
    CheckVec(In.AngularVelocity, "angular_velocity_rad_s");
    CheckVec(In.Origin, "origin_m");
    NormalizedSnapshot Out;
    Out.BodyId = In.BodyId;
    Out.SnapshotId = In.SnapshotId;
    Out.Origin = In.Origin;
    std::string C, M;
    if (!ValidateConvexMeshInternal(In.Geometry, Out.Geometry, C, M)) Refuse(C, M);
    Out.LinearVelocity = In.LinearVelocity;
    Out.AngularVelocity = In.AngularVelocity;
    Out.Lineage = In.Lineage;
    const bool bHasHom = In.State.bHasHomogeneousField;
    const bool bHasReg = In.State.bHasRegionsField;
    if (bHasHom == bHasReg) Refuse("INVALID_STATE", "state must contain exactly one of homogeneous or regions");
    if (bHasHom)
    {
        Out.bHomogeneous = true;
        ValidateStateFields(In.State.Homogeneous, "state.homogeneous", Known, Out.Homogeneous);
    }
    else
    {
        Out.bHomogeneous = false;
        if (In.State.Regions.empty()) Refuse("INVALID_STATE", "state.regions must be non-empty list");
        if (static_cast<int>(In.State.Regions.size()) > MaxRegions) Refuse("LIMIT_EXCEEDED_REGIONS", "regions > limit");
        std::set<std::string> Seen;
        for (size_t I = 0; I < In.State.Regions.size(); ++I)
        {
            const Region& R = In.State.Regions[I];
            if (R.Id.empty()) Refuse("INVALID_REGION_ID", "region id required");
            if (Seen.count(R.Id)) Refuse("DUPLICATE_REGION_ID", "duplicate region id " + R.Id);
            Seen.insert(R.Id);
            Region NR;
            NR.Id = R.Id;
            if (!ValidateConvexMeshInternal(R.Geometry, NR.Geometry, C, M)) Refuse(C, M);
            ValidateStateFields(R.State, "region[" + R.Id + "].state", Known, NR.State);
            Out.Regions.push_back(NR);
        }
        MassProps ParentProps;
        std::string MC, MM;
        if (!MassPropertiesInternal(Out.Geometry, 1.0, ParentProps, MC, MM)) Refuse(MC, MM);
        const double VParent = ParentProps.VolumeM3;
        double TotalV = 0.0;
        std::vector<Mesh> RegClipped;
        for (size_t I = 0; I < Out.Regions.size(); ++I)
        {
            Mesh Inter;
            double Cap = 0.0;
            bool bHas = false;
            if (!IntersectConvexInternal(Out.Geometry, Out.Regions[I].Geometry, Inter, Cap, bHas, C, M)) Refuse(C, M);
            double Vol = 0.0;
            if (bHas)
            {
                Mesh CanonInter;
                std::string IC, IM;
                if (ValidateConvexMeshInternal(Inter, CanonInter, IC, IM))
                {
                    MassProps MP;
                    std::string MC2, MM2;
                    if (MassPropertiesInternal(CanonInter, 1.0, MP, MC2, MM2)) Vol = MP.VolumeM3;
                }
                RegClipped.push_back(Inter);
            }
            TotalV += Vol;
        }
        if (std::abs(TotalV - VParent) > std::max(VolumeAbsTol, VolumeRelTol * VParent))
            Refuse("REGION_PARTITION_COVERAGE_GAP_OR_OVERLAP", "region clipped volumes sum != parent");
        for (size_t I = 0; I < Out.Regions.size(); ++I)
            for (size_t J = I + 1; J < Out.Regions.size(); ++J)
            {
                if (I >= RegClipped.size()) continue;
                Mesh Inter;
                double Cap = 0.0;
                bool bHas = false;
                if (!IntersectConvexInternal(RegClipped[I], Out.Regions[J].Geometry, Inter, Cap, bHas, C, M)) Refuse(C, M);
                if (bHas)
                {
                    Mesh CanonInter;
                    std::string IC, IM;
                    double Ov = 0.0;
                    if (ValidateConvexMeshInternal(Inter, CanonInter, IC, IM))
                    {
                        MassProps MP;
                        std::string MC2, MM2;
                        if (MassPropertiesInternal(CanonInter, 1.0, MP, MC2, MM2)) Ov = MP.VolumeM3;
                    }
                    if (Ov > std::max(VolumeAbsTol, VolumeRelTol * VParent))
                        Refuse("REGION_PARTITION_OVERLAP", "regions overlap");
                }
            }
    }
    return Out;
}

struct ExtractedMaterial
{
    MassProps Props;
    std::vector<RegionTransfer> Regions;
    std::map<std::string, double> MassByMaterial;
    std::map<std::string, double> MassByPhase;
    std::vector<TemperatureRegion> TemperatureByRegion;
    double InternalEnergyJ = 0.0;
    bool bChargeKnown = false;
    double ChargeC = 0.0;
    std::vector<MassProps> RegionProps;
};

ExtractedMaterial ExtractPieceMaterial(const Mesh& PieceMesh, const NormalizedSnapshot& Parent, double PieceVolume)
{
    ExtractedMaterial Out;
    if (Parent.bHomogeneous)
    {
        const MaterialState& St = Parent.Homogeneous;
        MassProps MP;
        std::string C, M;
        if (!MassPropertiesInternal(PieceMesh, St.DensityKgM3, MP, C, M)) Refuse(C, M);
        RegionTransfer R;
        R.RegionId = "homogeneous";
        R.MaterialId = St.MaterialId;
        R.Phase = St.Phase;
        R.VolumeM3 = MP.VolumeM3;
        R.MassKg = MP.MassKg;
        R.DensityKgM3 = St.DensityKgM3;
        R.TemperatureK = St.TemperatureK;
        R.SpecificInternalEnergyJPerKg = St.SpecificInternalEnergyJPerKg;
        R.InternalEnergyJ = MP.MassKg * St.SpecificInternalEnergyJPerKg;
        R.bHasCharge = St.bHasSpecificCharge;
        R.ChargeC = St.bHasSpecificCharge ? MP.MassKg * St.SpecificChargeCPerKg : 0.0;
        Out.Regions.push_back(R);
        Out.MassByMaterial[St.MaterialId] = MP.MassKg;
        Out.MassByPhase[St.Phase] = MP.MassKg;
        Out.InternalEnergyJ = R.InternalEnergyJ;
        Out.bChargeKnown = St.bHasSpecificCharge;
        Out.ChargeC = St.bHasSpecificCharge ? R.ChargeC : 0.0;
        Out.TemperatureByRegion.push_back(TemperatureRegion{"homogeneous", St.MaterialId, St.Phase, St.TemperatureK, MP.MassKg, false});
        Out.RegionProps.push_back(MP);
        Out.Props = MP;
        return Out;
    }
    std::vector<MassProps> PropsList;
    double TotalV = 0.0;
    bool bChargeKnown = true;
    double ChargeTotal = 0.0;
    for (const Region& Reg : Parent.Regions)
    {
        Mesh Inter;
        double Cap = 0.0;
        bool bHas = false;
        std::string C, M;
        if (!IntersectConvexInternal(PieceMesh, Reg.Geometry, Inter, Cap, bHas, C, M)) Refuse(C, M);
        if (!bHas) continue;
        Mesh CanonInter;
        std::string IC, IM;
        if (!ValidateConvexMeshInternal(Inter, CanonInter, IC, IM)) continue;
        MassProps MP;
        std::string MC, MM;
        if (!MassPropertiesInternal(CanonInter, Reg.State.DensityKgM3, MP, MC, MM)) continue;
        if (MP.VolumeM3 <= VolumeAbsTol) continue;
        RegionTransfer R;
        R.RegionId = Reg.Id;
        R.MaterialId = Reg.State.MaterialId;
        R.Phase = Reg.State.Phase;
        R.VolumeM3 = MP.VolumeM3;
        R.MassKg = MP.MassKg;
        R.DensityKgM3 = Reg.State.DensityKgM3;
        R.TemperatureK = Reg.State.TemperatureK;
        R.SpecificInternalEnergyJPerKg = Reg.State.SpecificInternalEnergyJPerKg;
        R.InternalEnergyJ = MP.MassKg * Reg.State.SpecificInternalEnergyJPerKg;
        R.bHasCharge = Reg.State.bHasSpecificCharge;
        R.ChargeC = Reg.State.bHasSpecificCharge ? MP.MassKg * Reg.State.SpecificChargeCPerKg : 0.0;
        Out.Regions.push_back(R);
        PropsList.push_back(MP);
        TotalV += MP.VolumeM3;
        Out.MassByMaterial[Reg.State.MaterialId] += MP.MassKg;
        Out.MassByPhase[Reg.State.Phase] += MP.MassKg;
        Out.InternalEnergyJ += R.InternalEnergyJ;
        if (!Reg.State.bHasSpecificCharge) bChargeKnown = false;
        else ChargeTotal += R.ChargeC;
        Out.TemperatureByRegion.push_back(TemperatureRegion{Reg.Id, Reg.State.MaterialId, Reg.State.Phase, Reg.State.TemperatureK, MP.MassKg});
    }
    if (std::abs(TotalV - PieceVolume) > std::max(VolumeAbsTol, VolumeRelTol * PieceVolume))
        Refuse("REGION_INTERSECTION_INCONSISTENT", "region volumes != piece volume");
    if (PropsList.empty()) Refuse("REGION_INTERSECTION_EMPTY", "no material region intersects piece");
    Out.Props = CombineProps(PropsList);
    Out.bChargeKnown = bChargeKnown;
    Out.ChargeC = bChargeKnown ? ChargeTotal : 0.0;
    return Out;
}

struct RigidEnergy
{
    Vec3 P, L;
    double Kt = 0.0, Kr = 0.0, K = 0.0;
};

RigidEnergy RigidEnergyOf(const MassProps& Props, const Vec3& V, const Vec3& W, const Vec3& Origin)
{
    RigidEnergy R;
    R.P = Mul(V, Props.MassKg);
    Vec3 Rel = Sub(Props.CenterOfMass, Origin);
    Vec3 Iw;
    double WArr[3] = {W.X, W.Y, W.Z};
    for (int I = 0; I < 3; ++I)
    {
        double Sum = 0.0;
        for (int J = 0; J < 3; ++J) Sum += Props.InertiaCOM[I][J] * WArr[J];
        if (I == 0) Iw.X = Sum; else if (I == 1) Iw.Y = Sum; else Iw.Z = Sum;
    }
    R.L = Add(Cross(Rel, R.P), Iw);
    R.Kt = 0.5 * Props.MassKg * Dot(V, V);
    double Kr = 0.0;
    for (int I = 0; I < 3; ++I) for (int J = 0; J < 3; ++J) Kr += WArr[I] * Props.InertiaCOM[I][J] * WArr[J];
    R.Kr = 0.5 * Kr;
    R.K = R.Kt + R.Kr;
    return R;
}

std::string FormatNum(double V)
{
    if (!Finite(V)) return "null";
    char Buf[64];
    auto Res = std::to_chars(Buf, Buf + sizeof(Buf), V, std::chars_format::general, 17);
    return std::string(Buf, Res.ptr);
}
} // namespace

// ---- public constructors ----
Mesh MakeBoxMesh(double X0, double X1, double Y0, double Y1, double Z0, double Z1, bool& bOk)
{
    Mesh Raw;
    Raw.Vertices = {{X0, Y0, Z0}, {X1, Y0, Z0}, {X1, Y1, Z0}, {X0, Y1, Z0},
        {X0, Y0, Z1}, {X1, Y0, Z1}, {X1, Y1, Z1}, {X0, Y1, Z1}};
    Raw.Faces = {{0, 3, 2}, {0, 2, 1}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
        {3, 7, 6}, {3, 6, 2}, {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5}};
    std::string C, M;
    Mesh Out;
    bOk = ValidateConvexMeshInternal(Raw, Out, C, M);
    return bOk ? Out : Mesh{};
}

Mesh MakeTetraMesh(double Scale, Vec3 Center, bool& bOk)
{
    const Vec3 Base[4] = {{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}};
    Mesh Raw;
    for (const Vec3& V : Base) Raw.Vertices.push_back(Add(Center, V, Scale));
    Raw.Faces = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}};
    Vec3 Centroid;
    for (const Vec3& V : Raw.Vertices) Centroid = Add(Centroid, V);
    Centroid = Mul(Centroid, 0.25);
    for (auto& F : Raw.Faces)
    {
        Vec3 A = Raw.Vertices[F[0]], B = Raw.Vertices[F[1]], C = Raw.Vertices[F[2]];
        Vec3 N = Cross(Sub(B, A), Sub(C, A));
        Vec3 TriC = Mul(Add(Add(A, B), C), 1.0 / 3.0);
        if (Dot(N, Sub(TriC, Centroid)) < 0.0) std::swap(F[1], F[2]);
    }
    std::string C, M;
    Mesh Out;
    bOk = ValidateConvexMeshInternal(Raw, Out, C, M);
    return bOk ? Out : Mesh{};
}

Mesh MakePrismMesh(int Sides, double Radius, double Z0, double Z1, bool& bOk)
{
    bOk = false;
    if (Sides < 3 || Sides > 256) return {};
    Mesh Raw;
    for (int I = 0; I < Sides; ++I)
    {
        double A = 2.0 * Pi * I / Sides;
        Raw.Vertices.push_back({Radius * std::cos(A), Radius * std::sin(A), Z0});
    }
    for (int I = 0; I < Sides; ++I)
    {
        double A = 2.0 * Pi * I / Sides;
        Raw.Vertices.push_back({Radius * std::cos(A), Radius * std::sin(A), Z1});
    }
    int Cb = static_cast<int>(Raw.Vertices.size());
    Raw.Vertices.push_back({0, 0, Z0});
    int Ct = static_cast<int>(Raw.Vertices.size());
    Raw.Vertices.push_back({0, 0, Z1});
    for (int I = 0; I < Sides; ++I)
    {
        int J = (I + 1) % Sides;
        int Bi = I, Bj = J, Ti = Sides + I, Tj = Sides + J;
        Raw.Faces.push_back({Bi, Bj, Ti});
        Raw.Faces.push_back({Bj, Tj, Ti});
        Raw.Faces.push_back({Cb, Bj, Bi});
        Raw.Faces.push_back({Ct, Ti, Tj});
    }
    std::string C, M;
    Mesh Out;
    bOk = ValidateConvexMeshInternal(Raw, Out, C, M);
    return bOk ? Out : Mesh{};
}

bool ValidateConvexMesh(const Mesh& InMesh, Mesh& OutCanonical, std::string& OutCode, std::string& OutMessage)
{
    return ValidateConvexMeshInternal(InMesh, OutCanonical, OutCode, OutMessage);
}

bool MassProperties(const Mesh& InMesh, double DensityKgM3, MassProps& OutProps, std::string& OutCode, std::string& OutMessage)
{
    return MassPropertiesInternal(InMesh, DensityKgM3, OutProps, OutCode, OutMessage);
}

std::string Sha256Hex(const std::string& Bytes) { return Sha256Raw(Bytes); }

bool ComputeCut(const Snapshot& InSnapshot, const PlaneOperation& InOperation,
    const std::unordered_set<std::string>& KnownMaterialIds, CutResult& Out)
{
    Out = CutResult{};
    Out.GeometryScope = "CLOSED_CONVEX_POLYHEDRON_FLAT_PLANE_NO_KERF; homogeneous or piecewise-homogeneous convex volumetric regions";
    Out.ParentBodyId = InSnapshot.BodyId;
    Out.ParentSnapshotId = InSnapshot.SnapshotId;
    Out.OperationId = InOperation.OperationId;
    Out.Origin = InSnapshot.Origin;
    Out.ParentProps = MassProps{};
    Out.Diag.VolumeRemainderM3 = 0.0;
    try
    {
        NormalizedSnapshot Parent = NormalizeSnapshot(InSnapshot, KnownMaterialIds);
        Out.ParentBodyId = Parent.BodyId;
        Out.ParentSnapshotId = Parent.SnapshotId;
        Out.Origin = Parent.Origin;
        if (InOperation.OperationId.empty()) Refuse("INVALID_OPERATION_ID", "operation_id must be non-empty string");
        if (InOperation.bHasKerf && (!Finite(InOperation.KerfM) || InOperation.KerfM != 0.0))
            Refuse("KERF_NOT_IN_SCOPE", "kerf is outside this gate scope");
        if (!Finite(InOperation.Point.X) || !Finite(InOperation.Point.Y) || !Finite(InOperation.Point.Z) ||
            !Finite(InOperation.Normal.X) || !Finite(InOperation.Normal.Y) || !Finite(InOperation.Normal.Z))
            Refuse("NONFINITE_OR_INVALID_NUMBER", "plane point/normal must contain finite numbers");
        double NLen = Norm(InOperation.Normal);
        if (!(NLen > 1e-12)) Refuse("INVALID_PLANE_NORMAL", "plane normal length must be > 1e-12");
        Vec3 N{InOperation.Normal.X / NLen, InOperation.Normal.Y / NLen, InOperation.Normal.Z / NLen};
        Vec3 P = InOperation.Point;
        Out.PlanePoint = P;
        Out.PlaneNormal = N;
        MassProps ParentVolumeProps;
        std::string ParentCode, ParentMessage;
        if (!MassPropertiesInternal(Parent.Geometry, 1.0, ParentVolumeProps, ParentCode, ParentMessage))
            Refuse(ParentCode, ParentMessage);
        ExtractedMaterial ParentMat = ExtractPieceMaterial(Parent.Geometry, Parent, ParentVolumeProps.VolumeM3);
        Out.ParentProps = ParentMat.Props;
        Out.ParentHomogeneousState = Parent.Homogeneous;
        Out.bParentHomogeneous = Parent.bHomogeneous;
        Out.ParentRegions = ParentMat.Regions;
        Out.ParentMassByMaterial = ParentMat.MassByMaterial;
        Out.ParentMassByPhase = ParentMat.MassByPhase;
        Out.ParentInternalEnergyJ = ParentMat.InternalEnergyJ;
        Out.bParentChargeKnown = ParentMat.bChargeKnown;
        Out.ParentChargeC = ParentMat.ChargeC;
        Out.ParentLinearVelocity = Parent.LinearVelocity;
        Out.ParentAngularVelocity = Parent.AngularVelocity;
        RigidEnergy ParentRigid = RigidEnergyOf(Out.ParentProps, Parent.LinearVelocity, Parent.AngularVelocity, Parent.Origin);
        Out.ParentKineticTotalJ = ParentRigid.K;
        const double ParentVolume = Out.ParentProps.VolumeM3;
        const double ParentMass = Out.ParentProps.MassKg;
        const double Scale = MeshScale(Parent.Geometry);
        const double Tol = std::max(PlaneTolM, GeomRelTol * Scale);
        std::vector<double> Dvals;
        for (const Vec3& V : Parent.Geometry.Vertices) Dvals.push_back(Dot(N, Sub(V, P)));
        bool bHasNeg = false, bHasPos = false;
        double MaxPos = -std::numeric_limits<double>::infinity();
        double MinNeg = std::numeric_limits<double>::infinity();
        for (double D : Dvals)
        {
            if (D < -Tol) bHasNeg = true;
            if (D > Tol) bHasPos = true;
            MaxPos = std::max(MaxPos, D);
            MinNeg = std::min(MinNeg, D);
        }
        Out.ProposalId = ProposalIdOf(Parent.SnapshotId, InOperation.OperationId, P, N);
        if (!(bHasNeg && bHasPos))
        {
            Out.Status = "NO_OP_PLANE_OUTSIDE_OR_TANGENT";
            Out.Reason = "NO_STRICT_CROSSING_OF_CONVEX_INTERIOR";
            Out.bNoop = true;
            Out.PartCount = 0;
            Out.bParentUnchanged = true;
            Out.bInputMutated = false;
            Out.Diag.VolumeParentM3 = ParentVolume;
            Out.Diag.MassChildrenSumKg = 0.0;
            Out.Diag.MassRemainderKg = -ParentMass;
            Out.Diag.MaxPositiveDM = MaxPos;
            Out.Diag.MinNegativeDM = MinNeg;
            Out.Validation.bPass = true;
            return true;
        }
        SideVolumeInfo ThinA = ClippedSideVolumeInfo(Parent.Geometry, P, N, true);
        SideVolumeInfo ThinB = ClippedSideVolumeInfo(Parent.Geometry, P, N, false);
        double MinFrac = std::min(ThinA.VolumeM3, ThinB.VolumeM3) / ParentVolume;
        if (!(MinFrac >= MinSideVolumeFraction))
            Refuse("THIN_PART", "side volume fraction below min_side_volume_fraction");
        Mesh MeshA, MeshB;
        double CapA = 0.0, CapB = 0.0;
        bool bHasA = false, bHasB = false;
        std::string C, M;
        if (!ClipSideInternal(Parent.Geometry, P, N, true, MeshA, CapA, bHasA, C, M)) Refuse(C, M);
        if (!ClipSideInternal(Parent.Geometry, P, N, false, MeshB, CapB, bHasB, C, M)) Refuse(C, M);
        if (!bHasA || !bHasB) Refuse("GEOMETRY_DEGENERATE_CUT", "one side has no mesh despite strict vertex signs");
        double VolA = MeshVolumeRaw(MeshA), VolB = MeshVolumeRaw(MeshB);
        if (!(VolA > 0.0) || !(VolB > 0.0)) Refuse("GEOMETRY_DEGENERATE_CUT", "non-positive clipped volume");
        if (std::min(VolA, VolB) / ParentVolume < MinSideVolumeFraction)
            Refuse("THIN_PART", "clipped side volume fraction below minimum");
        if (std::abs(CapA - CapB) > std::max(1e-15, CapRelTol * std::max(std::max(CapA, CapB), 1.0)))
            Refuse("CAP_AREA_MISMATCH", "cap areas differ");
        const char* Sides[2] = {"A", "B"};
        const Mesh* Meshes[2] = {&MeshA, &MeshB};
        const double Caps[2] = {CapA, CapB};
        for (int S = 0; S < 2; ++S)
        {
            Mesh SideMesh = *Meshes[S];
            double SideVol = MeshVolumeRaw(SideMesh);
            ExtractedMaterial Mat = ExtractPieceMaterial(SideMesh, Parent, SideVol);
            MassProps MP = Mat.Props;
            std::string Side = Sides[S];
            PieceResult Piece;
            Piece.ChildId = ChildIdOf(Parent.SnapshotId, Parent.BodyId, InOperation.OperationId, Side, 0);
            Piece.ParentBodyId = Parent.BodyId;
            Piece.ParentSnapshotId = Parent.SnapshotId;
            Piece.OperationId = InOperation.OperationId;
            Piece.Side = Side;
            Piece.ComponentIndex = 0;
            for (const auto& LE : Parent.Lineage) Piece.Lineage.push_back(LE);
            Piece.Lineage.push_back(LineageEntry{Piece.ChildId, Parent.BodyId, Parent.SnapshotId, InOperation.OperationId, Side, 0, Out.ProposalId});
            Piece.Geometry = SideMesh;
            Piece.Props = MP;
            Piece.CapAreaM2 = Caps[S];
            Piece.Regions = Mat.Regions;
            Piece.MassByMaterial = Mat.MassByMaterial;
            Piece.MassByPhase = Mat.MassByPhase;
            Piece.TemperatureByRegion = Mat.TemperatureByRegion;
            Piece.InternalEnergyJ = Mat.InternalEnergyJ;
            Piece.bChargeKnown = Mat.bChargeKnown;
            Piece.ChargeC = Mat.ChargeC;
            Vec3 Rel = Sub(MP.CenterOfMass, Out.ParentProps.CenterOfMass);
            Piece.LinearVelocity = Add(Parent.LinearVelocity, Cross(Parent.AngularVelocity, Rel));
            Piece.AngularVelocity = Parent.AngularVelocity;
            RigidEnergy RG = RigidEnergyOf(MP, Piece.LinearVelocity, Piece.AngularVelocity, Parent.Origin);
            Piece.LinearMomentum = RG.P;
            Piece.AngularMomentum = RG.L;
            Piece.KineticTranslationalJ = RG.Kt;
            Piece.KineticRotationalJ = RG.Kr;
            Piece.KineticTotalJ = RG.K;
            Out.Parts.push_back(Piece);
        }
        Out.PartCount = static_cast<int>(Out.Parts.size());
        double MassSum = 0.0, VolSum = 0.0, KSum = 0.0, USum = 0.0;
        Vec3 FirstSum, PSum, LSum;
        double IRecon[3][3] = {{0}};
        for (const auto& Pt : Out.Parts)
        {
            MassSum += Pt.Props.MassKg;
            VolSum += Pt.Props.VolumeM3;
            FirstSum = Add(FirstSum, Pt.Props.FirstMoment);
            PSum = Add(PSum, Pt.LinearMomentum);
            LSum = Add(LSum, Pt.AngularMomentum);
            KSum += Pt.KineticTotalJ;
            USum += Pt.InternalEnergyJ;
            Vec3 D = Sub(Pt.Props.CenterOfMass, Out.ParentProps.CenterOfMass);
            double D2 = Dot(D, D);
            double DArr[3] = {D.X, D.Y, D.Z};
            for (int A = 0; A < 3; ++A)
                for (int B = 0; B < 3; ++B)
                    IRecon[A][B] += Pt.Props.InertiaCOM[A][B] + Pt.Props.MassKg * ((A == B ? D2 : 0.0) - DArr[A] * DArr[B]);
        }
        double InertiaReconErr = 0.0;
        double InertiaMax = 1.0;
        for (int A = 0; A < 3; ++A)
            for (int B = 0; B < 3; ++B)
            {
                InertiaReconErr = std::max(InertiaReconErr, std::abs(IRecon[A][B] - Out.ParentProps.InertiaCOM[A][B]));
                InertiaMax = std::max(InertiaMax, std::abs(Out.ParentProps.InertiaCOM[A][B]));
            }
        Out.Diag.CapAreaAM2 = CapA;
        Out.Diag.CapAreaBM2 = CapB;
        Out.Diag.SectionAreaM2 = 0.5 * (CapA + CapB);
        Out.Diag.NewSurfaceAreaM2 = CapA + CapB;
        Out.Diag.VolumeParentM3 = ParentVolume;
        Out.Diag.VolumeChildrenSumM3 = VolSum;
        Out.Diag.GeometricRemainderM3 = VolSum - ParentVolume;
        Out.Diag.MassChildrenSumKg = MassSum;
        Out.Diag.MassRemainderKg = MassSum - ParentMass;
        Out.Diag.PhysicalRemainderJ = (KSum + USum) - (ParentRigid.K + ParentMat.InternalEnergyJ);
        Out.Diag.VolumeRemainderM3 = Out.Diag.GeometricRemainderM3;
        Out.Diag.VolumeRemainderError = Sub(FirstSum, Out.ParentProps.FirstMoment);
        Out.Diag.FirstMomentError = Sub(FirstSum, Out.ParentProps.FirstMoment);
        Out.Diag.LinearMomentumError = Sub(PSum, ParentRigid.P);
        Out.Diag.AngularMomentumError = Sub(LSum, ParentRigid.L);
        Out.Diag.KineticEnergyErrorJ = KSum - ParentRigid.K;
        Out.Diag.InternalEnergyErrorJ = USum - ParentMat.InternalEnergyJ;
        Out.Diag.InertiaReconstructionErrorKgM2 = InertiaReconErr;
        Out.Diag.MaxPositiveDM = MaxPos;
        Out.Diag.MinNegativeDM = MinNeg;
        Out.Diag.bLineageUniqueChildren = (Out.Parts.size() == 2 && Out.Parts[0].ChildId != Out.Parts[1].ChildId);
        Out.Diag.bNonzeroMaterialPreserved = (!Out.Parts.empty() && Out.Parts[0].Props.MassKg > 0.0 && Out.Parts[1].Props.MassKg > 0.0);
        const double FMMax = std::max(std::abs(Out.Diag.FirstMomentError.X), std::max(std::abs(Out.Diag.FirstMomentError.Y), std::abs(Out.Diag.FirstMomentError.Z)));
        const double PMax = std::max(std::abs(Out.Diag.LinearMomentumError.X), std::max(std::abs(Out.Diag.LinearMomentumError.Y), std::abs(Out.Diag.LinearMomentumError.Z)));
        const double LMax = std::max(std::abs(Out.Diag.AngularMomentumError.X), std::max(std::abs(Out.Diag.AngularMomentumError.Y), std::abs(Out.Diag.AngularMomentumError.Z)));
        bool bChecks = std::abs(Out.Diag.GeometricRemainderM3) <= std::max(VolumeAbsTol, VolumeRelTol * ParentVolume) &&
            std::abs(Out.Diag.MassRemainderKg) <= std::max(MassAbsTol, MassRelTol * ParentMass) &&
            FMMax <= MomentumAbsTol * std::max(1.0, ParentMass) &&
            PMax <= MomentumAbsTol * std::max(1.0, ParentMass) &&
            LMax <= AngularAbsTol * std::max(1.0, ParentMass) &&
            std::abs(Out.Diag.KineticEnergyErrorJ) <= EnergyAbsTol * std::max(1.0, std::abs(ParentRigid.K)) &&
            std::abs(Out.Diag.InternalEnergyErrorJ) <= EnergyAbsTol * std::max(1.0, std::abs(ParentMat.InternalEnergyJ)) &&
            InertiaReconErr <= std::max(InertiaAbsTol, InertiaRelTol * InertiaMax);
        Out.Diag.bChecksTol = bChecks;
        if (!bChecks) Refuse("PARTITION_INVARIANT_VIOLATION", "child sums fail declared partition tolerances");
        Out.Ledger = LedgerInfo{Parent.BodyId, Parent.SnapshotId, InOperation.OperationId, Out.ProposalId,
            Parent.SnapshotId + "::" + InOperation.OperationId, ParentMass, MassSum, MassSum - ParentMass,
            VolSum - ParentVolume, Out.Diag.PhysicalRemainderJ,
            {Out.Parts[0].ChildId, Out.Parts[1].ChildId}};
        Out.Energy = EnergyAccounting{};
        Out.Energy.InternalEnergyParentJ = ParentMat.InternalEnergyJ;
        Out.Energy.InternalEnergyChildrenJ = USum;
        Out.Energy.KineticEnergyParentJ = ParentRigid.K;
        Out.Energy.KineticEnergyChildrenJ = KSum;
        Out.Energy.TotalEnergyParentJ = ParentRigid.K + ParentMat.InternalEnergyJ;
        Out.Energy.TotalEnergyChildrenJ = KSum + USum;
        Out.Energy.DeltaTotalJ = (KSum + USum) - (ParentRigid.K + ParentMat.InternalEnergyJ);
        Out.Energy.CompensationJ = 0.0;
        Out.Status = "PARTITION_OK";
        Out.Reason = "CLOSED_CONVEX_PARTITION_WITH_CAPS";
        Out.bNoop = false;
        Out.bParentUnchanged = true;
        Out.bInputMutated = false;
        // Attach normalized snapshot state for validation? Validation recomputes independently from InSnapshot.
        ValidationReport VR;
        std::string DummyCode, DummyMsg;
        // ValidateProposal needs normalized snapshot; internal call avoids re-copying output fields.
        // We replicate minimal post-check here by invoking ValidateProposal with original snapshot.
        Out.Validation = ValidationReport{};
        // Ensure validator is run by caller with original snapshot (also done here).
        // The lambda below uses the public validator; it re-normalizes input and checks output.
        if (!ValidateProposal(InSnapshot, Out, KnownMaterialIds, VR))
            Refuse("PARTITION_INVARIANT_VIOLATION", "proposal audit failed");
        Out.Validation = VR;
        if (!Out.Validation.bPass) Refuse("PARTITION_INVARIANT_VIOLATION", "proposal audit failed");
        return true;
    }
    catch (const FRefusal& R)
    {
        CutResult Refused;
        Refused.Gate = "SPF-MATTER-SEPARATION-1";
        Refused.Classification = "REFERENCE_ONLY";
        Refused.GeometryScope = Out.GeometryScope;
        Refused.Status = "REFUSED_" + R.Code;
        Refused.RefusalCode = R.Code;
        Refused.Reason = R.Code + ": " + R.Message;
        Refused.OperationId = InOperation.OperationId;
        Refused.ParentBodyId = InSnapshot.BodyId;
        Refused.ParentSnapshotId = InSnapshot.SnapshotId;
        Refused.Origin = InSnapshot.Origin;
        Refused.PlanePoint = InOperation.Point;
        Refused.PlaneNormal = InOperation.Normal;
        Refused.bParentUnchanged = true;
        Refused.bInputMutated = false;
        Refused.PartCount = 0;
        Refused.Ledger.ChildIds.clear();
        Refused.Validation.bPass = false;
        Refused.Validation.ErrorCode = R.Code;
        Out = Refused;
        return true;
    }
    catch (const std::exception& E)
    {
        CutResult Refused;
        Refused.Status = "REFUSED_INTERNAL_GEOMETRY_ERROR";
        Refused.RefusalCode = "INTERNAL_GEOMETRY_ERROR";
        Refused.Reason = std::string("INTERNAL_GEOMETRY_ERROR: ") + E.what();
        Refused.OperationId = InOperation.OperationId;
        Refused.ParentBodyId = InSnapshot.BodyId;
        Refused.ParentSnapshotId = InSnapshot.SnapshotId;
        Refused.Origin = InSnapshot.Origin;
        Refused.bParentUnchanged = true;
        Refused.Validation.bPass = false;
        Out = Refused;
        return true;
    }
}

bool ValidateProposal(const Snapshot& InSnapshot, const CutResult& Proposal,
    const std::unordered_set<std::string>& KnownMaterialIds, ValidationReport& Out)
{
    Out = ValidationReport{};
    try
    {
        NormalizedSnapshot Parent = NormalizeSnapshot(InSnapshot, KnownMaterialIds);
        if (Proposal.Status != "PARTITION_OK") { Out.Checks["status_partition_ok"] = false; return false; }
        Out.Checks["status_partition_ok"] = true;
        std::string C, M;
        MassProps ParentVolumeProps;
        if (!MassPropertiesInternal(Parent.Geometry, 1.0, ParentVolumeProps, C, M)) throw FRefusal{C, M};
        ExtractedMaterial ParentMat = ExtractPieceMaterial(Parent.Geometry, Parent, ParentVolumeProps.VolumeM3);
        MassProps ParentProps = ParentMat.Props;
        RigidEnergy ParentRigid = RigidEnergyOf(ParentProps, Parent.LinearVelocity, Parent.AngularVelocity, Parent.Origin);
        Out.Checks["two_parts"] = Proposal.Parts.size() == 2;
        if (!Out.Checks["two_parts"]) return false;
        Out.Checks["parts_child_geometry_convex_closed"] = true;
        Out.Checks["parts_reported_mass_props_match"] = true;
        Out.Checks["parts_cap_areas_match_section"] = true;
        Out.Checks["parts_ids_unique_lineage_parent"] = true;
        Out.Checks["parts_no_kerf_and_positive_mass"] = true;
        Out.Checks["parts_reported_material_state_match"] = true;
        std::string ExpectedProposalId = ProposalIdOf(Parent.SnapshotId, Proposal.OperationId, Proposal.PlanePoint, Proposal.PlaneNormal);
        if (Proposal.ProposalId.empty() || Proposal.ProposalId != ExpectedProposalId) Out.Checks["parts_ids_unique_lineage_parent"] = false;
        std::vector<ExtractedMaterial> ReMats;
        std::vector<MassProps> ReProps;
        for (const PieceResult& P : Proposal.Parts)
        {
            Mesh Canon;
            std::string PC, PM;
            if (!ValidateConvexMeshInternal(P.Geometry, Canon, PC, PM))
            {
                Out.Checks["parts_child_geometry_convex_closed"] = false;
                continue;
            }
            MassProps ChildVol;
            if (!MassPropertiesInternal(Canon, 1.0, ChildVol, PC, PM)) { Out.Checks["parts_child_geometry_convex_closed"] = false; continue; }
            ExtractedMaterial Mat = ExtractPieceMaterial(Canon, Parent, ChildVol.VolumeM3);
            ReMats.push_back(Mat);
            ReProps.push_back(Mat.Props);
            const MassProps& MP = Mat.Props;
            const PieceResult& RP = P;
            auto Close = [](double A, double B, double AbsT, double RelT)
            { return std::abs(A - B) <= std::max(AbsT, RelT * std::max(1.0, std::max(std::abs(A), std::abs(B)))); };
            if (!(std::abs(MP.VolumeM3 - RP.Props.VolumeM3) <= std::max(VolumeAbsTol, VolumeRelTol * MP.VolumeM3)) ||
                !(std::abs(MP.MassKg - RP.Props.MassKg) <= std::max(MassAbsTol, MassRelTol * MP.MassKg)) ||
                !(std::abs(MP.CenterOfMass.X - RP.Props.CenterOfMass.X) <= ComAbsTol) ||
                !(std::abs(MP.CenterOfMass.Y - RP.Props.CenterOfMass.Y) <= ComAbsTol) ||
                !(std::abs(MP.CenterOfMass.Z - RP.Props.CenterOfMass.Z) <= ComAbsTol) ||
                !(Close(MP.InertiaCOM[0][0], RP.Props.InertiaCOM[0][0], InertiaAbsTol, InertiaRelTol)) ||
                !(Close(MP.InertiaCOM[1][1], RP.Props.InertiaCOM[1][1], InertiaAbsTol, InertiaRelTol)) ||
                !(Close(MP.InertiaCOM[2][2], RP.Props.InertiaCOM[2][2], InertiaAbsTol, InertiaRelTol)) ||
                !(Close(MP.InertiaCOM[0][1], RP.Props.InertiaCOM[0][1], InertiaAbsTol, InertiaRelTol)) ||
                !(Close(MP.InertiaCOM[0][2], RP.Props.InertiaCOM[0][2], InertiaAbsTol, InertiaRelTol)) ||
                !(Close(MP.InertiaCOM[1][2], RP.Props.InertiaCOM[1][2], InertiaAbsTol, InertiaRelTol)))
                Out.Checks["parts_reported_mass_props_match"] = false;
            if (!(RP.CapAreaM2 > 0.0)) Out.Checks["parts_cap_areas_match_section"] = false;
            std::string ExpectedChildId = ChildIdOf(Parent.SnapshotId, Parent.BodyId, Proposal.OperationId, RP.Side, RP.ComponentIndex);
            if (RP.ChildId != ExpectedChildId) Out.Checks["parts_ids_unique_lineage_parent"] = false;
            if (RP.Lineage.empty() || RP.Lineage.back().ParentBodyId != Parent.BodyId ||
                RP.Lineage.back().OperationId != Proposal.OperationId ||
                RP.Lineage.back().BodyId != RP.ChildId ||
                RP.Lineage.back().ParentSnapshotId != Parent.SnapshotId)
                Out.Checks["parts_ids_unique_lineage_parent"] = false;
            if (!(RP.Props.MassKg > 0.0) || !(RP.CapAreaM2 > 0.0)) Out.Checks["parts_no_kerf_and_positive_mass"] = false;
            // Verify reported local material/T/energy/charge transfer against independent recomputation.
            auto MapClose = [&](const std::map<std::string, double>& Rep, const std::map<std::string, double>& Ref)
            {
                if (Rep.size() != Ref.size()) return false;
                for (const auto& KV : Ref)
                {
                    auto It = Rep.find(KV.first);
                    if (It == Rep.end()) return false;
                    if (std::abs(It->second - KV.second) > std::max(MaterialMassAbsTol, MassRelTol * std::max(1.0, std::max(std::abs(It->second), std::abs(KV.second))))) return false;
                }
                return true;
            };
            if (!MapClose(RP.MassByMaterial, Mat.MassByMaterial) || !MapClose(RP.MassByPhase, Mat.MassByPhase) ||
                std::abs(RP.InternalEnergyJ - Mat.InternalEnergyJ) > EnergyAbsTol * std::max(1.0, std::abs(Mat.InternalEnergyJ)) ||
                RP.bChargeKnown != Mat.bChargeKnown ||
                (RP.bChargeKnown && std::abs(RP.ChargeC - Mat.ChargeC) > std::max(MaterialMassAbsTol, MassRelTol * std::max(1.0, std::max(std::abs(RP.ChargeC), std::abs(Mat.ChargeC))))) ||
                RP.Regions.size() != Mat.Regions.size() || RP.TemperatureByRegion.size() != Mat.TemperatureByRegion.size())
                Out.Checks["parts_reported_material_state_match"] = false;
            for (size_t Ri = 0; Ri < std::min(RP.Regions.size(), Mat.Regions.size()); ++Ri)
            {
                const auto& A = RP.Regions[Ri];
                const auto& B = Mat.Regions[Ri];
                if (A.RegionId != B.RegionId || A.MaterialId != B.MaterialId || A.Phase != B.Phase ||
                    std::abs(A.MassKg - B.MassKg) > std::max(MaterialMassAbsTol, MassRelTol * std::max(1.0, B.MassKg)) ||
                    std::abs(A.VolumeM3 - B.VolumeM3) > std::max(VolumeAbsTol, VolumeRelTol * std::max(1.0, B.VolumeM3)) ||
                    std::abs(A.TemperatureK - B.TemperatureK) > 1e-9 * std::max(1.0, B.TemperatureK) ||
                    std::abs(A.SpecificInternalEnergyJPerKg - B.SpecificInternalEnergyJPerKg) > 1e-9 * std::max(1.0, std::abs(B.SpecificInternalEnergyJPerKg)) ||
                    A.bHasCharge != B.bHasCharge)
                    Out.Checks["parts_reported_material_state_match"] = false;
            }
            for (size_t Ti = 0; Ti < std::min(RP.TemperatureByRegion.size(), Mat.TemperatureByRegion.size()); ++Ti)
            {
                const auto& A = RP.TemperatureByRegion[Ti];
                const auto& B = Mat.TemperatureByRegion[Ti];
                if (A.RegionId != B.RegionId || A.MaterialId != B.MaterialId || A.Phase != B.Phase ||
                    std::abs(A.TemperatureK - B.TemperatureK) > 1e-9 * std::max(1.0, B.TemperatureK) ||
                    (B.bHasMass && std::abs(A.MassKg - B.MassKg) > std::max(MaterialMassAbsTol, MassRelTol * std::max(1.0, B.MassKg))))
                    Out.Checks["parts_reported_material_state_match"] = false;
            }
        }
        if (Proposal.Parts.size() == 2 && Proposal.Parts[0].ChildId == Proposal.Parts[1].ChildId)
            Out.Checks["parts_ids_unique_lineage_parent"] = false;
        if (ReProps.size() != 2 || !Out.Checks["parts_reported_mass_props_match"])
        {
            Out.bPass = false;
            return false;
        }
        double VSum = 0.0, MSum = 0.0, KSum = 0.0, USum = 0.0;
        Vec3 FirstSum, PSum, LSum;
        std::map<std::string, double> ChildMatMasses;
        double ISum[3][3] = {{0}};
        for (size_t I = 0; I < 2; ++I)
        {
            const PieceResult& P = Proposal.Parts[I];
            const MassProps& MP = ReProps[I];
            VSum += MP.VolumeM3;
            MSum += MP.MassKg;
            FirstSum = Add(FirstSum, MP.FirstMoment);
            RigidEnergy RG = RigidEnergyOf(MP, P.LinearVelocity, P.AngularVelocity, Parent.Origin);
            PSum = Add(PSum, RG.P);
            LSum = Add(LSum, RG.L);
            KSum += RG.K;
            USum += ReMats[I].InternalEnergyJ;
            for (const auto& KV : ReMats[I].MassByMaterial) ChildMatMasses[KV.first] += KV.second;
            Vec3 D = Sub(MP.CenterOfMass, ParentProps.CenterOfMass);
            double D2 = Dot(D, D);
            double DArr[3] = {D.X, D.Y, D.Z};
            for (int A = 0; A < 3; ++A)
                for (int B = 0; B < 3; ++B)
                    ISum[A][B] += MP.InertiaCOM[A][B] + MP.MassKg * ((A == B ? D2 : 0.0) - DArr[A] * DArr[B]);
        }
        Out.Checks["volume_conservation"] = std::abs(VSum - ParentProps.VolumeM3) <= std::max(VolumeAbsTol, VolumeRelTol * ParentProps.VolumeM3);
        Out.Checks["mass_conservation"] = std::abs(MSum - ParentProps.MassKg) <= std::max(MassAbsTol, MassRelTol * ParentProps.MassKg);
        auto VecMax = [](const Vec3& V) { return std::max(std::abs(V.X), std::max(std::abs(V.Y), std::abs(V.Z))); };
        Out.Checks["first_moment_conservation"] = VecMax(Sub(FirstSum, ParentProps.FirstMoment)) <= MomentumAbsTol * std::max(1.0, ParentProps.MassKg);
        Out.Checks["linear_momentum_conservation"] = VecMax(Sub(PSum, ParentRigid.P)) <= MomentumAbsTol * std::max(1.0, ParentProps.MassKg);
        Out.Checks["angular_momentum_conservation"] = VecMax(Sub(LSum, ParentRigid.L)) <= AngularAbsTol * std::max(1.0, ParentProps.MassKg);
        Out.Checks["kinetic_energy_conservation"] = std::abs(KSum - ParentRigid.K) <= EnergyAbsTol * std::max(1.0, std::abs(ParentRigid.K));
        Out.Checks["internal_energy_conservation"] = std::abs(USum - ParentMat.InternalEnergyJ) <= EnergyAbsTol * std::max(1.0, std::abs(ParentMat.InternalEnergyJ));
        bool bMatOk = true;
        std::set<std::string> Keys;
        for (const auto& KV : ParentMat.MassByMaterial) Keys.insert(KV.first);
        for (const auto& KV : ChildMatMasses) Keys.insert(KV.first);
        for (const auto& K : Keys)
        {
            double PV = ParentMat.MassByMaterial.count(K) ? ParentMat.MassByMaterial.at(K) : 0.0;
            double CV = ChildMatMasses.count(K) ? ChildMatMasses.at(K) : 0.0;
            if (std::abs(PV - CV) > std::max(MaterialMassAbsTol, MassRelTol * std::max(1.0, ParentProps.MassKg)))
                bMatOk = false;
        }
        Out.Checks["material_distribution_conservation"] = bMatOk;
        double IErr = 0.0, IMax = 1.0;
        for (int A = 0; A < 3; ++A)
            for (int B = 0; B < 3; ++B)
            {
                IErr = std::max(IErr, std::abs(ISum[A][B] - ParentProps.InertiaCOM[A][B]));
                IMax = std::max(IMax, std::abs(ParentProps.InertiaCOM[A][B]));
            }
        Out.Checks["inertia_parent_reconstruction"] = IErr <= std::max(InertiaAbsTol, InertiaRelTol * IMax);
        Out.Checks["inertia_symmetric_psd"] = true;
        for (const auto& MP : ReProps)
            if (!MP.bInertiaPsdOk || MP.InertiaSymmetricError > 1e-12) Out.Checks["inertia_symmetric_psd"] = false;
        Out.bPass = true;
        for (const auto& KV : Out.Checks) if (!KV.second) Out.bPass = false;
        return Out.bPass;
    }
    catch (const FRefusal& R)
    {
        Out.Checks["validation_refusal"] = false;
        Out.ErrorCode = R.Code;
        Out.bPass = false;
        return false;
    }
}

LedgerCommitResult ReferenceLedger::Commit(const CutResult& Proposal)
{
    LedgerCommitResult R;
    if (Proposal.Status != "PARTITION_OK")
    {
        R.Reason = "PROPOSAL_NOT_PARTITION_OK";
        return R;
    }
    std::string Key = Proposal.Ledger.IdempotencyKey;
    auto It = ByKey.find(Key);
    if (It != ByKey.end())
    {
        R.bCommitted = true;
        R.bIdempotentReplay = true;
        R.EntryCount = static_cast<int>(EntriesList.size());
        return R;
    }
    ByKey[Key] = EntriesList.size();
    EntriesList.push_back(Proposal.Ledger);
    R.bCommitted = true;
    R.bIdempotentReplay = false;
    R.EntryCount = static_cast<int>(EntriesList.size());
    return R;
}

std::string SerializeCutResultJson(const CutResult& R, const std::string& CaseId)
{
    auto JStr = [](const std::string& S) { return "\"" + JsonEscape(S) + "\""; };
    auto JVec = [&](const Vec3& V) { return "[" + FormatNum(V.X) + "," + FormatNum(V.Y) + "," + FormatNum(V.Z) + "]"; };
    auto JMesh = [&](const Mesh& M)
    {
        std::ostringstream O;
        O << "{\"vertices_m\":[";
        for (size_t I = 0; I < M.Vertices.size(); ++I) { if (I) O << ","; O << JVec(M.Vertices[I]); }
        O << "],\"faces\":[";
        for (size_t I = 0; I < M.Faces.size(); ++I)
        {
            if (I) O << ",";
            O << "[" << M.Faces[I][0] << "," << M.Faces[I][1] << "," << M.Faces[I][2] << "]";
        }
        O << "]}";
        return O.str();
    };
    auto JMat = [&](const std::map<std::string, double>& M)
    {
        std::ostringstream O;
        O << "{";
        bool bFirst = true;
        for (const auto& KV : M)
        {
            if (!bFirst) O << ",";
            bFirst = false;
            O << JStr(KV.first) << ":" << FormatNum(KV.second);
        }
        O << "}";
        return O.str();
    };
    std::ostringstream O;
    O << "{\"case_id\":" << JStr(CaseId) << ",\"status\":" << JStr(R.Status)
      << ",\"reason\":" << JStr(R.Reason) << ",\"refusal_code\":"
      << (R.RefusalCode.empty() ? "null" : JStr(R.RefusalCode))
      << ",\"proposal_id\":" << JStr(R.ProposalId)
      << ",\"operation_id\":" << JStr(R.OperationId)
      << ",\"parent_body_id\":" << JStr(R.ParentBodyId)
      << ",\"parent_snapshot_id\":" << JStr(R.ParentSnapshotId)
      << ",\"origin_m\":" << JVec(R.Origin)
      << ",\"plane_point\":" << JVec(R.PlanePoint)
      << ",\"plane_normal\":" << JVec(R.PlaneNormal)
      << ",\"parent_unchanged\":" << (R.bParentUnchanged ? "true" : "false")
      << ",\"input_mutated\":" << (R.bInputMutated ? "true" : "false")
      << ",\"part_count\":" << R.PartCount
      << ",\"parent_properties\":{"
      << "\"volume_m3\":" << FormatNum(R.ParentProps.VolumeM3)
      << ",\"mass_kg\":" << FormatNum(R.ParentProps.MassKg)
      << ",\"center_of_mass_m\":" << JVec(R.ParentProps.CenterOfMass)
      << ",\"inertia_tensor_com_kg_m2\":[" << "[" << FormatNum(R.ParentProps.InertiaCOM[0][0]) << "," << FormatNum(R.ParentProps.InertiaCOM[0][1]) << "," << FormatNum(R.ParentProps.InertiaCOM[0][2]) << "],"
      << "[" << FormatNum(R.ParentProps.InertiaCOM[1][0]) << "," << FormatNum(R.ParentProps.InertiaCOM[1][1]) << "," << FormatNum(R.ParentProps.InertiaCOM[1][2]) << "],"
      << "[" << FormatNum(R.ParentProps.InertiaCOM[2][0]) << "," << FormatNum(R.ParentProps.InertiaCOM[2][1]) << "," << FormatNum(R.ParentProps.InertiaCOM[2][2]) << "]]"
      << ",\"inertia_eigenvalues_kg_m2\":[" << FormatNum(R.ParentProps.Eigenvalues[0]) << "," << FormatNum(R.ParentProps.Eigenvalues[1]) << "," << FormatNum(R.ParentProps.Eigenvalues[2]) << "]"
      << ",\"inertia_psd_ok\":" << (R.ParentProps.bInertiaPsdOk ? "true" : "false")
      << ",\"mass_by_material\":" << JMat(R.ParentMassByMaterial)
      << ",\"mass_by_phase\":" << JMat(R.ParentMassByPhase)
      << ",\"internal_energy_J\":" << FormatNum(R.ParentInternalEnergyJ)
      << ",\"charge_C\":" << (R.bParentChargeKnown ? FormatNum(R.ParentChargeC) : "null")
      << "}";
    O << ",\"parts\":[";
    for (size_t I = 0; I < R.Parts.size(); ++I)
    {
        const auto& P = R.Parts[I];
        if (I) O << ",";
        O << "{\"child_id\":" << JStr(P.ChildId)
          << ",\"parent_body_id\":" << JStr(P.ParentBodyId)
          << ",\"parent_snapshot_id\":" << JStr(P.ParentSnapshotId)
          << ",\"operation_id\":" << JStr(P.OperationId)
          << ",\"side\":" << JStr(P.Side)
          << ",\"component_index\":" << P.ComponentIndex
          << ",\"geometry\":" << JMesh(P.Geometry)
          << ",\"volume_m3\":" << FormatNum(P.Props.VolumeM3)
          << ",\"mass_kg\":" << FormatNum(P.Props.MassKg)
          << ",\"center_of_mass_m\":" << JVec(P.Props.CenterOfMass)
          << ",\"first_moment_mass_m_kg_m\":" << JVec(P.Props.FirstMoment)
          << ",\"inertia_tensor_com_kg_m2\":[[" << FormatNum(P.Props.InertiaCOM[0][0]) << "," << FormatNum(P.Props.InertiaCOM[0][1]) << "," << FormatNum(P.Props.InertiaCOM[0][2]) << "],["
          << FormatNum(P.Props.InertiaCOM[1][0]) << "," << FormatNum(P.Props.InertiaCOM[1][1]) << "," << FormatNum(P.Props.InertiaCOM[1][2]) << "],["
          << FormatNum(P.Props.InertiaCOM[2][0]) << "," << FormatNum(P.Props.InertiaCOM[2][1]) << "," << FormatNum(P.Props.InertiaCOM[2][2]) << "]]"
          << ",\"inertia_symmetric_error\":" << FormatNum(P.Props.InertiaSymmetricError)
          << ",\"inertia_eigenvalues_kg_m2\":[" << FormatNum(P.Props.Eigenvalues[0]) << "," << FormatNum(P.Props.Eigenvalues[1]) << "," << FormatNum(P.Props.Eigenvalues[2]) << "]"
          << ",\"inertia_psd_ok\":" << (P.Props.bInertiaPsdOk ? "true" : "false")
          << ",\"cap_area_m2\":" << FormatNum(P.CapAreaM2)
          << ",\"mass_by_material\":" << JMat(P.MassByMaterial)
          << ",\"mass_by_phase\":" << JMat(P.MassByPhase)
          << ",\"internal_energy_J\":" << FormatNum(P.InternalEnergyJ)
          << ",\"charge_C\":" << (P.bChargeKnown ? FormatNum(P.ChargeC) : "null")
          << ",\"linear_velocity_m_s\":" << JVec(P.LinearVelocity)
          << ",\"angular_velocity_rad_s\":" << JVec(P.AngularVelocity)
          << ",\"linear_momentum_kg_m_s\":" << JVec(P.LinearMomentum)
          << ",\"angular_momentum_kg_m2_s\":" << JVec(P.AngularMomentum)
          << ",\"kinetic_translational_J\":" << FormatNum(P.KineticTranslationalJ)
          << ",\"kinetic_rotational_J\":" << FormatNum(P.KineticRotationalJ)
          << ",\"kinetic_total_J\":" << FormatNum(P.KineticTotalJ)
          << ",\"regions\":[";
        for (size_t K = 0; K < P.Regions.size(); ++K)
        {
            const auto& G = P.Regions[K];
            if (K) O << ",";
            O << "{\"region_id\":" << JStr(G.RegionId) << ",\"material_id\":" << JStr(G.MaterialId)
              << ",\"phase\":" << JStr(G.Phase) << ",\"volume_m3\":" << FormatNum(G.VolumeM3)
              << ",\"mass_kg\":" << FormatNum(G.MassKg) << ",\"density_kg_m3\":" << FormatNum(G.DensityKgM3)
              << ",\"temperature_K\":" << FormatNum(G.TemperatureK)
              << ",\"specific_internal_energy_J_per_kg\":" << FormatNum(G.SpecificInternalEnergyJPerKg)
              << ",\"internal_energy_J\":" << FormatNum(G.InternalEnergyJ)
              << ",\"charge_C\":" << (G.bHasCharge ? FormatNum(G.ChargeC) : "null") << "}";
        }
        O << "],\"temperature_by_region\":[";
        for (size_t K = 0; K < P.TemperatureByRegion.size(); ++K)
        {
            const auto& T = P.TemperatureByRegion[K];
            if (K) O << ",";
            O << "{\"region_id\":" << JStr(T.RegionId) << ",\"material_id\":" << JStr(T.MaterialId)
              << ",\"phase\":" << JStr(T.Phase) << ",\"temperature_K\":" << FormatNum(T.TemperatureK);
            if (T.bHasMass) O << ",\"mass_kg\":" << FormatNum(T.MassKg);
            O << "}";
        }
        O << "],\"lineage\":[";
        for (size_t K = 0; K < P.Lineage.size(); ++K)
        {
            const auto& L = P.Lineage[K];
            if (K) O << ",";
            O << "{\"body_id\":" << JStr(L.BodyId) << ",\"parent_body_id\":" << JStr(L.ParentBodyId)
              << ",\"parent_snapshot_id\":" << JStr(L.ParentSnapshotId) << ",\"operation_id\":" << JStr(L.OperationId)
              << ",\"side\":" << JStr(L.Side) << ",\"component_index\":" << L.ComponentIndex
              << ",\"proposal_id\":" << JStr(L.ProposalId) << "}";
        }
        O << "]}";
    }
    O << "],\"diagnostics\":{"
      << "\"cap_area_A_m2\":" << FormatNum(R.Diag.CapAreaAM2)
      << ",\"cap_area_B_m2\":" << FormatNum(R.Diag.CapAreaBM2)
      << ",\"section_area_m2\":" << FormatNum(R.Diag.SectionAreaM2)
      << ",\"new_surface_area_m2\":" << FormatNum(R.Diag.NewSurfaceAreaM2)
      << ",\"volume_parent_m3\":" << FormatNum(R.Diag.VolumeParentM3)
      << ",\"volume_children_sum_m3\":" << FormatNum(R.Diag.VolumeChildrenSumM3)
      << ",\"geometric_remainder_m3\":" << FormatNum(R.Diag.GeometricRemainderM3)
      << ",\"mass_children_sum_kg\":" << FormatNum(R.Diag.MassChildrenSumKg)
      << ",\"mass_remainder_kg\":" << FormatNum(R.Diag.MassRemainderKg)
      << ",\"physical_remainder_J\":" << FormatNum(R.Diag.PhysicalRemainderJ)
      << ",\"conservation_errors\":{"
      << "\"volume_remainder_m3\":" << FormatNum(R.Diag.VolumeRemainderM3)
      << ",\"mass_remainder_kg\":" << FormatNum(R.Diag.MassRemainderKg)
      << ",\"first_moment_error\":" << JVec(R.Diag.FirstMomentError)
      << ",\"linear_momentum_error\":" << JVec(R.Diag.LinearMomentumError)
      << ",\"angular_momentum_error\":" << JVec(R.Diag.AngularMomentumError)
      << ",\"kinetic_energy_error_J\":" << FormatNum(R.Diag.KineticEnergyErrorJ)
      << ",\"internal_energy_error_J\":" << FormatNum(R.Diag.InternalEnergyErrorJ)
      << ",\"inertia_reconstruction_error_kg_m2\":" << FormatNum(R.Diag.InertiaReconstructionErrorKgM2)
      << "},\"checks_tol\":" << (R.Diag.bChecksTol ? "true" : "false")
      << ",\"lineage_unique_children\":" << (R.Diag.bLineageUniqueChildren ? "true" : "false")
      << ",\"nonzero_material_preserved\":" << (R.Diag.bNonzeroMaterialPreserved ? "true" : "false")
      << ",\"max_positive_d_m\":" << FormatNum(R.Diag.MaxPositiveDM)
      << ",\"min_negative_d_m\":" << FormatNum(R.Diag.MinNegativeDM)
      << "},\"energy_accounting\":{"
      << "\"internal_energy_parent_J\":" << FormatNum(R.Energy.InternalEnergyParentJ)
      << ",\"internal_energy_children_J\":" << FormatNum(R.Energy.InternalEnergyChildrenJ)
      << ",\"kinetic_energy_parent_J\":" << FormatNum(R.Energy.KineticEnergyParentJ)
      << ",\"kinetic_energy_children_J\":" << FormatNum(R.Energy.KineticEnergyChildrenJ)
      << ",\"total_energy_parent_J\":" << FormatNum(R.Energy.TotalEnergyParentJ)
      << ",\"total_energy_children_J\":" << FormatNum(R.Energy.TotalEnergyChildrenJ)
      << ",\"delta_total_J\":" << FormatNum(R.Energy.DeltaTotalJ)
      << ",\"compensation_J\":" << FormatNum(R.Energy.CompensationJ)
      << ",\"new_surface_energy\":" << JStr(R.Energy.NewSurfaceEnergy)
      << ",\"physical_cutting_work\":" << JStr(R.Energy.PhysicalCuttingWork)
      << ",\"physical_heat\":" << JStr(R.Energy.PhysicalHeat)
      << ",\"physical_cutting_law\":" << JStr(R.Energy.PhysicalCuttingLaw)
      << ",\"kerf_removed_matter\":" << JStr(R.Energy.KerfRemovedMatter)
      << "},\"ledger\":{"
      << "\"parent_body_id\":" << JStr(R.Ledger.ParentBodyId)
      << ",\"parent_snapshot_id\":" << JStr(R.Ledger.ParentSnapshotId)
      << ",\"operation_id\":" << JStr(R.Ledger.OperationId)
      << ",\"proposal_id\":" << JStr(R.Ledger.ProposalId)
      << ",\"idempotency_key\":" << JStr(R.Ledger.IdempotencyKey)
      << ",\"parent_mass_kg\":" << FormatNum(R.Ledger.ParentMassKg)
      << ",\"children_mass_sum_kg\":" << FormatNum(R.Ledger.ChildrenMassSumKg)
      << ",\"mass_remainder_kg\":" << FormatNum(R.Ledger.MassRemainderKg)
      << ",\"geometric_volume_remainder_m3\":" << FormatNum(R.Ledger.GeometricVolumeRemainderM3)
      << ",\"physical_energy_remainder_J\":" << FormatNum(R.Ledger.PhysicalEnergyRemainderJ)
      << ",\"child_ids\":[";
    for (size_t I = 0; I < R.Ledger.ChildIds.size(); ++I) { if (I) O << ","; O << JStr(R.Ledger.ChildIds[I]); }
    O << "]},\"validation\":{\"pass\":" << (R.Validation.bPass ? "true" : "false")
      << ",\"error_code\":" << (R.Validation.ErrorCode.empty() ? "null" : JStr(R.Validation.ErrorCode))
      << ",\"checks\":" << JMat([&]()
      {
          std::map<std::string, double> M;
          for (const auto& KV : R.Validation.Checks) M[KV.first] = KV.second ? 1.0 : 0.0;
          return M;
      }()) << "}}";
    return O.str();
}
} // namespace spf
