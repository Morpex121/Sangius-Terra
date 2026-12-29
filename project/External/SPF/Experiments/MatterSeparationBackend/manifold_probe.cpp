// SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1 isolated optional Manifold v4.0.0 probe.
// Text line protocol on stdin/stdout; no filesystem/SAR/Game/UE access.
// This probe is OFF by default and not part of default SPF Core build.
#include <manifold/manifold.h>

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
std::string JStr(const std::string& S)
{
    std::string O = "\"";
    for (unsigned char C : S)
    {
        switch (C)
        {
        case '"': O += "\\\""; break;
        case '\\': O += "\\\\"; break;
        case '\n': O += "\\n"; break;
        case '\r': O += "\\r"; break;
        case '\t': O += "\\t"; break;
        default:
            if (C < 0x20) { char B[8]; std::snprintf(B, sizeof(B), "\\u%04x", C); O += B; }
            else O.push_back(static_cast<char>(C));
        }
    }
    return O + "\"";
}

std::string JNum(double V)
{
    if (!std::isfinite(V)) return "null";
    char B[64];
    auto R = std::to_chars(B, B + sizeof(B), V, std::chars_format::general, 17);
    return std::string(B, R.ptr);
}

const char* ProbeErrorName(manifold::Manifold::Error E)
{
    switch (E)
    {
    case manifold::Manifold::Error::NoError: return "NoError";
    case manifold::Manifold::Error::NonFiniteVertex: return "NonFiniteVertex";
    case manifold::Manifold::Error::NotManifold: return "NotManifold";
    case manifold::Manifold::Error::VertexOutOfBounds: return "VertexOutOfBounds";
    case manifold::Manifold::Error::PropertiesWrongLength: return "PropertiesWrongLength";
    case manifold::Manifold::Error::MissingPositionProperties: return "MissingPositionProperties";
    case manifold::Manifold::Error::MergeVectorsDifferentLengths: return "MergeVectorsDifferentLengths";
    case manifold::Manifold::Error::MergeIndexOutOfBounds: return "MergeIndexOutOfBounds";
    case manifold::Manifold::Error::TransformWrongLength: return "TransformWrongLength";
    case manifold::Manifold::Error::RunIndexWrongLength: return "RunIndexWrongLength";
    case manifold::Manifold::Error::FaceIDWrongLength: return "FaceIDWrongLength";
    case manifold::Manifold::Error::InvalidConstruction: return "InvalidConstruction";
    case manifold::Manifold::Error::ResultTooLarge: return "ResultTooLarge";
    case manifold::Manifold::Error::InvalidTangents: return "InvalidTangents";
    case manifold::Manifold::Error::Cancelled: return "Cancelled";
    default: return "Unknown";
    }
}

std::string MeshJson(const manifold::Manifold& M)
{
    manifold::MeshGL64 G = M.GetMeshGL64();
    std::ostringstream O;
    O << "{\"numProp\":" << G.numProp << ",\"vertices\":[";
    const size_t NV = G.numProp > 0 ? G.vertProperties.size() / G.numProp : 0;
    for (size_t I = 0; I < NV; ++I)
    {
        if (I) O << ",";
        O << "[" << JNum(G.vertProperties[I * G.numProp]) << "," << JNum(G.vertProperties[I * G.numProp + 1])
          << "," << JNum(G.vertProperties[I * G.numProp + 2]) << "]";
    }
    O << "],\"faces\":[";
    const size_t NT = G.triVerts.size() / 3;
    for (size_t I = 0; I < NT; ++I)
    {
        if (I) O << ",";
        O << "[" << G.triVerts[I * 3] << "," << G.triVerts[I * 3 + 1] << "," << G.triVerts[I * 3 + 2] << "]";
    }
    O << "],\"faceIDs\":[";
    for (size_t I = 0; I < G.faceID.size(); ++I) { if (I) O << ","; O << G.faceID[I]; }
    O << "],\"runOriginalIDs\":[";
    for (size_t I = 0; I < G.runOriginalID.size(); ++I) { if (I) O << ","; O << G.runOriginalID[I]; }
    O << "],\"runIndex\":[";
    for (size_t I = 0; I < G.runIndex.size(); ++I) { if (I) O << ","; O << G.runIndex[I]; }
    O << "],\"numPropOut\":" << G.numProp;
    if (G.numProp > 3)
    {
        O << ",\"vertexProperties\":[";
        for (size_t I = 0; I < NV; ++I)
        {
            if (I) O << ",";
            O << "[";
            for (int C = 0; C < G.numProp; ++C)
            {
                if (C) O << ",";
                O << JNum(G.vertProperties[I * G.numProp + C]);
            }
            O << "]";
        }
        O << "]";
    }
    O << "}";
    return O.str();
}

long long ProbePeakWorkingSetBytes()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS Pcm;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &Pcm, sizeof(Pcm)))
        return static_cast<long long>(Pcm.PeakWorkingSetSize);
#endif
    return -1;
}

std::string SideJson(const manifold::Manifold& M)
{
    std::ostringstream O;
    auto E = M.Status();
    O << "{\"status\":" << JStr(ProbeErrorName(E)) << ",\"error_code\":" << static_cast<int>(E);
    if (E != manifold::Manifold::Error::NoError)
    {
        O << ",\"volume\":0,\"surface_area\":0,\"genus\":0,\"num_vert\":0,\"num_tri\":0,\"decompose_count\":0,\"mesh\":null}";
        return O.str();
    }
    O << ",\"volume\":" << JNum(M.Volume()) << ",\"surface_area\":" << JNum(M.SurfaceArea())
      << ",\"genus\":" << M.Genus() << ",\"num_vert\":" << M.NumVert() << ",\"num_tri\":" << M.NumTri();
    std::vector<manifold::Manifold> Comps;
    try { Comps = M.Decompose(); } catch (...) { Comps.clear(); }
    O << ",\"decompose_count\":" << Comps.size() << ",\"mesh\":" << MeshJson(M) << "}";
    return O.str();
}

bool ParseHeader(const std::string& Line, std::string& OutId, int& OutNumProp, int& OutUseFaceID)
{
    std::istringstream S(Line);
    std::string Kw, Id;
    int NP = 3, FID = 0;
    if (!(S >> Kw >> Id >> NP >> FID)) return false;
    if (Kw != "BEGIN") return false;
    OutId = Id;
    OutNumProp = NP;
    OutUseFaceID = FID;
    return true;
}
} // namespace

int main()
{
    std::string Line;
    bool bInCase = false;
    manifold::Manifold Current;
    std::string CaseId;
    int NumProp = 3, UseFaceID = 0;
    std::vector<double> Verts;
    std::vector<uint64_t> Tris;
    std::vector<uint64_t> FaceIDs;
    double PlaneN[3] = {0, 0, 1};
    double PlaneOffset = 0.0;
    bool bHavePlane = false;
    while (std::getline(std::cin, Line))
    {
        if (Line.empty()) continue;
        std::istringstream S(Line);
        std::string Kw;
        S >> Kw;
        if (Kw == "BEGIN")
        {
            if (!ParseHeader(Line, CaseId, NumProp, UseFaceID)) { std::cout << "{\"status\":\"PROBE_BAD_HEADER\"}\n"; continue; }
            bInCase = true;
            Verts.clear(); Tris.clear(); FaceIDs.clear(); bHavePlane = false; PlaneOffset = 0.0;
        }
        else if (Kw == "OP" && bInCase)
        {
            S >> PlaneN[0] >> PlaneN[1] >> PlaneN[2] >> PlaneOffset;
            bHavePlane = true;
        }
        else if (Kw == "V" && bInCase)
        {
            double X = 0, Y = 0, Z = 0;
            S >> X >> Y >> Z;
            Verts.push_back(X); Verts.push_back(Y); Verts.push_back(Z);
            for (int I = 3; I < NumProp; ++I) { double P = 0; S >> P; Verts.push_back(P); }
        }
        else if (Kw == "T" && bInCase)
        {
            uint64_t A = 0, B = 0, C = 0, F = 0;
            S >> A >> B >> C;
            Tris.push_back(A); Tris.push_back(B); Tris.push_back(C);
            if (UseFaceID)
            {
                S >> F;
                FaceIDs.push_back(F);
            }
        }
        else if (Kw == "END" && bInCase)
        {
            bInCase = false;
            manifold::MeshGL64 Mesh;
            Mesh.numProp = NumProp;
            Mesh.vertProperties = Verts;
            Mesh.triVerts = Tris;
            if (UseFaceID) Mesh.faceID = FaceIDs;
            manifold::Manifold M(Mesh);
            auto E = M.Status();
            std::ostringstream O;
            O << "{\"id\":" << JStr(CaseId) << ",\"probe\":\"MANIFOLD_V4_0_0\"";
            O << ",\"version\":[" << manifold::Version()[0] << "," << manifold::Version()[1] << "," << manifold::Version()[2] << "]";
            O << ",\"input_status\":" << JStr(ProbeErrorName(E)) << ",\"input_error_code\":" << static_cast<int>(E);
            if (E == manifold::Manifold::Error::NoError)
            {
                std::vector<manifold::Manifold> Comps;
                try { Comps = M.Decompose(); } catch (...) { Comps.clear(); }
                O << ",\"input_volume\":" << JNum(M.Volume()) << ",\"input_surface_area\":" << JNum(M.SurfaceArea())
                  << ",\"input_genus\":" << M.Genus() << ",\"input_num_vert\":" << M.NumVert()
                  << ",\"input_num_tri\":" << M.NumTri() << ",\"input_components\":" << Comps.size();
                if (bHavePlane)
                {
                    double Norm = std::sqrt(PlaneN[0] * PlaneN[0] + PlaneN[1] * PlaneN[1] + PlaneN[2] * PlaneN[2]);
                    manifold::vec3 N = Norm > 1e-12 ? manifold::vec3(PlaneN[0] / Norm, PlaneN[1] / Norm, PlaneN[2] / Norm) : manifold::vec3(0, 0, 0);
                    auto T0 = std::chrono::steady_clock::now();
                    auto Halves = M.SplitByPlane(N, PlaneOffset);
                    // Force lazy CSG evaluation while timing geometry-only split core path.
                    if (Halves.first.Status() == manifold::Manifold::Error::NoError) { volatile double V1 = Halves.first.Volume(); (void)V1; }
                    if (Halves.second.Status() == manifold::Manifold::Error::NoError) { volatile double V2 = Halves.second.Volume(); (void)V2; }
                    auto T1 = std::chrono::steady_clock::now();
                    double SplitMs = std::chrono::duration<double, std::milli>(T1 - T0).count();
                    auto TrimNorm = Norm > 1e-12 ? N : manifold::vec3(0, 0, 1);
                    manifold::Manifold TrimPlus = M.TrimByPlane(TrimNorm, PlaneOffset);
                    manifold::Manifold TrimMinus = M.TrimByPlane(-TrimNorm, -PlaneOffset);
                    O << ",\"normal\":[" << JNum(N[0]) << "," << JNum(N[1]) << "," << JNum(N[2]) << "]"
                      << ",\"origin_offset\":" << JNum(PlaneOffset)
                      << ",\"split_core_ms\":" << JNum(SplitMs)
                      << ",\"first\":" << SideJson(Halves.first)
                      << ",\"second\":" << SideJson(Halves.second)
                      << ",\"trim_plus_volume\":" << JNum(TrimPlus.Volume())
                      << ",\"trim_minus_volume\":" << JNum(TrimMinus.Volume());
                }
                O << ",\"input_mesh\":" << MeshJson(M);
            }
            else
            {
                O << ",\"first\":null,\"second\":null";
            }
            long long PeakWS = ProbePeakWorkingSetBytes();
            if (PeakWS >= 0) O << ",\"probe_peak_working_set_bytes\":" << PeakWS;
            O << "}\n";
            std::cout << O.str();
            std::cout.flush();
        }
    }
    return 0;
}
