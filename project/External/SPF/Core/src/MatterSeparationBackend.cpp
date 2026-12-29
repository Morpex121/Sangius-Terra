// Optional isolated Manifold v4.0.0 adapter implementation.
// Compiled only when SPF_ENABLE_MATTER_SEPARATION_BACKEND=ON; default SPF build
// never includes this translation unit and requires no third-party headers/libs.
#include "spf/MatterSeparationBackend.h"

// Third-party headers are isolated to this translation unit. No warning suppression
// or upstream patch is applied; upstream math.h:174 C4244 remains visible and recorded.
#include <manifold/manifold.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <stdexcept>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace spf::matter_backend
{
namespace
{
const char* ManifoldErrorName(manifold::Manifold::Error e)
{
    switch (e)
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

long long PeakWorkingSetBytes()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pcm;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pcm, sizeof(pcm)))
        return static_cast<long long>(pcm.PeakWorkingSetSize);
#endif
    return -1;
}

BackendSplitResult MakeRefusal(RefusalCode code, const std::string& reason)
{
    BackendSplitResult out;
    out.metadata = GetBackendMetadata();
    out.ok = false;
    out.refusal = code;
    out.refusal_code = RefusalCodeName(code);
    out.reason = reason;
    return out;
}

int CheckedInt(std::uint64_t value, const char* what)
{
    if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
        throw std::overflow_error(std::string("backend integer overflow: ") + what);
    return static_cast<int>(value);
}

template <typename T>
std::vector<std::uint64_t> ToU64(const std::vector<T>& values)
{
    std::vector<std::uint64_t> out;
    out.reserve(values.size());
    for (const T v : values)
        out.push_back(static_cast<std::uint64_t>(v));
    return out;
}

BackendMesh ToBackendMesh(const manifold::Manifold& m)
{
    BackendMesh out;
    manifold::MeshGL64 g = m.GetMeshGL64();
    out.num_prop = CheckedInt(static_cast<std::uint64_t>(g.numProp), "numProp");
    const std::size_t nv = g.numProp > 0 ? g.vertProperties.size() / static_cast<std::size_t>(g.numProp) : 0;
    out.vertices.reserve(nv * 3);
    if (g.numProp > 3)
        out.vertex_properties.reserve(g.vertProperties.size());
    for (std::size_t i = 0; i < nv; ++i)
    {
        const std::size_t base = i * static_cast<std::size_t>(g.numProp);
        if (g.numProp >= 3)
        {
            out.vertices.push_back(g.vertProperties[base]);
            out.vertices.push_back(g.vertProperties[base + 1]);
            out.vertices.push_back(g.vertProperties[base + 2]);
        }
        if (g.numProp > 3)
        {
            for (int c = 0; c < out.num_prop; ++c)
                out.vertex_properties.push_back(g.vertProperties[base + static_cast<std::size_t>(c)]);
        }
    }
    out.faces = ToU64(g.triVerts);
    out.face_ids = ToU64(g.faceID);
    out.run_original_ids = ToU64(g.runOriginalID);
    out.run_index = ToU64(g.runIndex);
    return out;
}

BackendSide ToBackendSide(const manifold::Manifold& m)
{
    BackendSide out;
    const auto e = m.Status();
    out.status = ManifoldErrorName(e);
    out.error_code = static_cast<int>(e);
    out.ok = (e == manifold::Manifold::Error::NoError);
    if (!out.ok)
        return out;
    try
    {
        out.volume = m.Volume();
        out.surface_area = m.SurfaceArea();
        out.genus = m.Genus();
        out.num_vert = CheckedInt(static_cast<std::uint64_t>(m.NumVert()), "NumVert");
        out.num_tri = CheckedInt(static_cast<std::uint64_t>(m.NumTri()), "NumTri");
        const auto comps = m.Decompose();
        out.decompose_count = CheckedInt(static_cast<std::uint64_t>(comps.size()), "components");
        out.mesh = ToBackendMesh(m);
    }
    catch (...)
    {
        out.ok = false;
        out.status = "Exception";
        out.error_code = -1;
    }
    return out;
}

bool AllFinite(const std::vector<double>& v)
{
    for (double x : v)
        if (!std::isfinite(x))
            return false;
    return true;
}
} // namespace

std::string RefusalCodeName(RefusalCode code)
{
    switch (code)
    {
    case RefusalCode::None: return "OK";
    case RefusalCode::InvalidInput: return "REFUSED_INVALID_INPUT";
    case RefusalCode::NonFiniteInput: return "REFUSED_NONFINITE_INPUT";
    case RefusalCode::InputBudgetExceeded: return "REFUSED_INPUT_BUDGET_EXCEEDED";
    case RefusalCode::PlaneInvalid: return "REFUSED_INVALID_INPUT";
    case RefusalCode::EmptyMesh: return "REFUSED_EMPTY_MESH";
    case RefusalCode::BackendUnavailable: return "REFUSED_BACKEND_UNAVAILABLE";
    case RefusalCode::IncompatibleDependency: return "REFUSED_INCOMPATIBLE_DEPENDENCY";
    case RefusalCode::LibraryError: return "REFUSED_LIBRARY_ERROR";
    case RefusalCode::OutputBudgetExceeded: return "REFUSED_OUTPUT_BUDGET_EXCEEDED";
    case RefusalCode::HeterogeneousVolumeTransferUnproven: return "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN";
    default: return "REFUSED_INTERNAL_ERROR";
    }
}

BackendMetadata GetBackendMetadata()
{
    BackendMetadata m;
    m.gate = kGate;
    m.interface_version = kInterfaceVersion;
    m.backend_id = kBackendId;
    m.dependency_version = kDependencyVersion;
    m.dependency_commit = kDependencyCommit;
    m.dependency_license = kDependencyLicense;
    return m;
}

BackendSplitResult SplitClosedMeshByPlane(const BackendRequest& request, const BackendBudgets& budgets)
{
    BackendSplitResult out;
    out.metadata = GetBackendMetadata();
    if (request.scope == RequestedScope::HeterogeneousNonConvexPhysical)
        return MakeRefusal(RefusalCode::HeterogeneousVolumeTransferUnproven,
                           "heterogeneous non-convex volume transfer is not proven and is refused");
    if (request.operation_id.empty())
        return MakeRefusal(RefusalCode::InvalidInput, "operation_id required");
    if (request.num_props < 3)
        return MakeRefusal(RefusalCode::InvalidInput, "num_props must be >= 3");
    if (request.vertices.empty() || request.faces.empty())
        return MakeRefusal(RefusalCode::EmptyMesh, "mesh vertices/faces required");
    if (request.vertices.size() % 3 != 0 || request.faces.size() % 3 != 0)
        return MakeRefusal(RefusalCode::InvalidInput, "vertices/faces must be coordinate/index triplets");
    const std::size_t nv = request.vertices.size() / 3;
    const std::size_t nt = request.faces.size() / 3;
    if (nv > static_cast<std::size_t>(budgets.max_vertices) || nt > static_cast<std::size_t>(budgets.max_triangles))
        return MakeRefusal(RefusalCode::InputBudgetExceeded, "mesh exceeds vertex/triangle budget");
    if (request.num_props > 3 && request.vertex_properties.size() != nv * static_cast<std::size_t>(request.num_props - 3))
        return MakeRefusal(RefusalCode::InvalidInput, "vertex properties length mismatch");
    if (!AllFinite(request.vertices) || !AllFinite(request.vertex_properties)
        || !AllFinite(request.plane_point) || !AllFinite(request.plane_normal))
        return MakeRefusal(RefusalCode::NonFiniteInput, "non-finite vertex/property/plane value");
    if (request.plane_point.size() != 3 || request.plane_normal.size() != 3)
        return MakeRefusal(RefusalCode::PlaneInvalid, "plane point/normal must be 3-vectors");
    double minc[3] = {request.vertices[0], request.vertices[1], request.vertices[2]};
    double maxc[3] = {request.vertices[0], request.vertices[1], request.vertices[2]};
    for (std::size_t i = 0; i < nv; ++i)
    {
        for (int k = 0; k < 3; ++k)
        {
            const double v = request.vertices[i * 3 + static_cast<std::size_t>(k)];
            if (std::fabs(v) > budgets.max_coordinate_abs_m)
                return MakeRefusal(RefusalCode::InputBudgetExceeded, "coordinate exceeds max_coordinate_abs_m");
            minc[k] = std::min(minc[k], v);
            maxc[k] = std::max(maxc[k], v);
        }
    }
    for (int k = 0; k < 3; ++k)
        if (maxc[k] - minc[k] > budgets.max_mesh_extent_m)
            return MakeRefusal(RefusalCode::InputBudgetExceeded, "mesh extent exceeds max_mesh_extent_m");
    const double nlen = std::sqrt(request.plane_normal[0] * request.plane_normal[0]
                                   + request.plane_normal[1] * request.plane_normal[1]
                                   + request.plane_normal[2] * request.plane_normal[2]);
    if (!(nlen > 1e-12))
        return MakeRefusal(RefusalCode::PlaneInvalid, "plane normal too small");
    const double nn[3] = {request.plane_normal[0] / nlen, request.plane_normal[1] / nlen, request.plane_normal[2] / nlen};
    const double offset = nn[0] * request.plane_point[0] + nn[1] * request.plane_point[1] + nn[2] * request.plane_point[2];
    out.normal = {nn[0], nn[1], nn[2]};
    out.origin_offset = offset;

    try
    {
        manifold::MeshGL64 mesh;
        mesh.numProp = request.num_props;
        if (request.num_props == 3)
        {
            mesh.vertProperties = request.vertices;
        }
        else
        {
            mesh.vertProperties.reserve(nv * static_cast<std::size_t>(request.num_props));
            for (std::size_t i = 0; i < nv; ++i)
            {
                mesh.vertProperties.push_back(request.vertices[i * 3]);
                mesh.vertProperties.push_back(request.vertices[i * 3 + 1]);
                mesh.vertProperties.push_back(request.vertices[i * 3 + 2]);
                for (int c = 3; c < request.num_props; ++c)
                    mesh.vertProperties.push_back(request.vertex_properties[i * static_cast<std::size_t>(request.num_props - 3) + static_cast<std::size_t>(c - 3)]);
            }
        }
        mesh.triVerts = request.faces;
        if (!request.face_ids.empty())
        {
            if (request.face_ids.size() != nt)
                return MakeRefusal(RefusalCode::InvalidInput, "face_ids length must equal triangle count");
            mesh.faceID = request.face_ids;
        }
        manifold::Manifold m(mesh);
        const auto err = m.Status();
        out.input_status = ManifoldErrorName(err);
        out.input_error_code = static_cast<int>(err);
        if (err != manifold::Manifold::Error::NoError)
        {
            if (err == manifold::Manifold::Error::NonFiniteVertex)
                return MakeRefusal(RefusalCode::NonFiniteInput, "Manifold reported NonFiniteVertex");
            if (err == manifold::Manifold::Error::NotManifold || err == manifold::Manifold::Error::InvalidConstruction)
                return MakeRefusal(RefusalCode::InvalidInput, "Manifold rejected input as NotManifold/InvalidConstruction");
            if (err == manifold::Manifold::Error::ResultTooLarge)
                return MakeRefusal(RefusalCode::OutputBudgetExceeded, "Manifold input ResultTooLarge");
            return MakeRefusal(RefusalCode::LibraryError, "Manifold construction error");
        }
        out.input_volume = m.Volume();
        out.input_surface_area = m.SurfaceArea();
        out.input_genus = m.Genus();
        out.input_num_vert = CheckedInt(static_cast<std::uint64_t>(m.NumVert()), "input NumVert");
        out.input_num_tri = CheckedInt(static_cast<std::uint64_t>(m.NumTri()), "input NumTri");
        const auto comps = m.Decompose();
        out.input_components = CheckedInt(static_cast<std::uint64_t>(comps.size()), "input components");
        if (out.input_components > budgets.max_components)
            return MakeRefusal(RefusalCode::InputBudgetExceeded, "component count exceeds budget");
        out.input_mesh = ToBackendMesh(m);
        const manifold::vec3 n(nn[0], nn[1], nn[2]);
        const auto t0 = std::chrono::steady_clock::now();
        const auto halves = m.SplitByPlane(n, offset);
        if (halves.first.Status() == manifold::Manifold::Error::NoError)
        {
            volatile double v1 = halves.first.Volume();
            (void)v1;
        }
        if (halves.second.Status() == manifold::Manifold::Error::NoError)
        {
            volatile double v2 = halves.second.Volume();
            (void)v2;
        }
        const auto t1 = std::chrono::steady_clock::now();
        out.split_core_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        out.first = ToBackendSide(halves.first);
        out.second = ToBackendSide(halves.second);
        if (!out.first.ok || !out.second.ok)
            return MakeRefusal(RefusalCode::LibraryError, "Manifold split returned error/empty status");
        const int frags = out.first.decompose_count + out.second.decompose_count;
        if (frags > budgets.max_output_fragments)
            return MakeRefusal(RefusalCode::OutputBudgetExceeded, "output fragments exceed budget");
        const auto trimPlus = m.TrimByPlane(n, offset);
        const auto trimMinus = m.TrimByPlane(manifold::vec3(-nn[0], -nn[1], -nn[2]), -offset);
        out.trim_plus_volume = trimPlus.Volume();
        out.trim_minus_volume = trimMinus.Volume();
        out.peak_working_set_bytes = PeakWorkingSetBytes();
        out.ok = true;
        out.refusal = RefusalCode::None;
        out.refusal_code.clear();
        return out;
    }
    catch (const std::exception& ex)
    {
        return MakeRefusal(RefusalCode::LibraryError, std::string("Manifold exception: ") + ex.what());
    }
    catch (...)
    {
        return MakeRefusal(RefusalCode::LibraryError, "Manifold unknown exception");
    }
}
} // namespace spf::matter_backend
