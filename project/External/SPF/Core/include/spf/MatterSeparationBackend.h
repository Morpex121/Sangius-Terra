// SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1 optional public C++ interface.
// OFF by default; only compiled when SPF_ENABLE_MATTER_SEPARATION_BACKEND=ON.
// Geometry adapter only: homogeneous physical transfer/validation is performed by
// the independent SPF boundary layer with Python signed-tetra oracles.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace spf::matter_backend
{
inline constexpr const char* kGate = "SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1";
inline constexpr const char* kInterfaceVersion = "1.0";
inline constexpr const char* kBackendId = "manifold_v4.0.0";
inline constexpr const char* kDependencyVersion = "v4.0.0";
inline constexpr const char* kDependencyCommit = "2800e3b453e4c16b4c28530d8cdaa6451d423369";
inline constexpr const char* kDependencyLicense = "Apache-2.0";
inline constexpr const char* kPhysicalCuttingLaw = "NOT_MODELED";
inline constexpr double kCompensationJ = 0.0;
inline constexpr bool kAutomaticActuator = false;
inline constexpr const char* kUeSpeedup = "NOT_MEASURED";

enum class RequestedScope
{
    GeometryOnly,
    HomogeneousConstantPhysical,
    HeterogeneousNonConvexPhysical,
};

enum class RefusalCode
{
    None,
    InvalidInput,
    NonFiniteInput,
    InputBudgetExceeded,
    PlaneInvalid,
    EmptyMesh,
    BackendUnavailable,
    IncompatibleDependency,
    LibraryError,
    OutputBudgetExceeded,
    HeterogeneousVolumeTransferUnproven,
};

struct BackendBudgets
{
    int max_vertices = 2000;
    int max_triangles = 4000;
    int max_components = 32;
    int max_output_fragments = 64;
    double max_coordinate_abs_m = 1000000.0;
    double max_mesh_extent_m = 1000000.0;
};

struct BackendMetadata
{
    std::string gate;
    std::string interface_version;
    std::string backend_id;
    std::string dependency_version;
    std::string dependency_commit;
    std::string dependency_license;
    std::string geometry_scope = "GENERAL_CLOSED_ORIENTED_2_MANIFOLD_BOUNDED";
    std::string physical_scope = "HOMOGENEOUS_CONSTANT_STATE_TRANSFER_IN_SPF_BOUNDARY";
    std::string heterogeneous_physical_refusal = "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN";
    bool geometry_only_supported = true;
    bool homogeneous_physical_supported_in_spf_boundary = true;
    bool heterogeneous_nonconvex_physical_supported = false;
    bool production_integration = false;
    bool automatic_actuator = false;
    std::string physical_cutting_law = "NOT_MODELED";
    std::string cu_spf_speedup = "NOT_MEASURED";
    BackendBudgets budgets;
};

struct BackendRequest
{
    std::string operation_id;
    std::vector<double> vertices;          // xyz triplets
    std::vector<std::uint64_t> faces;      // triangle vertex-index triplets
    std::vector<double> plane_point = {0.0, 0.0, 0.0};
    std::vector<double> plane_normal = {0.0, 0.0, 1.0};
    std::vector<std::uint64_t> face_ids;   // optional per-triangle surface provenance
    int num_props = 3;                     // 3 = position only; >3 optional float surface props
    std::vector<double> vertex_properties; // flattened extra props per vertex (num_props-3 each)
    RequestedScope scope = RequestedScope::GeometryOnly;
};

struct BackendMesh
{
    int num_prop = 3;
    std::vector<double> vertices;
    std::vector<std::uint64_t> faces;
    std::vector<std::uint64_t> face_ids;
    std::vector<std::uint64_t> run_original_ids;
    std::vector<std::uint64_t> run_index;
    std::vector<double> vertex_properties; // flattened per-vertex property values including xyz when num_prop > 3
};

struct BackendSide
{
    bool ok = false;
    std::string status = "NoError";
    int error_code = 0;
    double volume = 0.0;
    double surface_area = 0.0;
    int genus = 0;
    int num_vert = 0;
    int num_tri = 0;
    int decompose_count = 0;
    BackendMesh mesh;
};

struct BackendSplitResult
{
    bool ok = false;
    RefusalCode refusal = RefusalCode::None;
    std::string refusal_code;
    std::string reason;
    std::string input_status = "NoError";
    int input_error_code = 0;
    double input_volume = 0.0;
    double input_surface_area = 0.0;
    int input_genus = 0;
    int input_num_vert = 0;
    int input_num_tri = 0;
    int input_components = 0;
    BackendMesh input_mesh;
    std::vector<double> normal = {0.0, 0.0, 1.0};
    double origin_offset = 0.0;
    double split_core_ms = 0.0;
    BackendSide first;  // Manifold first = side B (+normal, dot >= offset)
    BackendSide second; // Manifold second = side A (-normal, dot <= offset)
    double trim_plus_volume = 0.0;
    double trim_minus_volume = 0.0;
    long long peak_working_set_bytes = -1;
    BackendMetadata metadata;
};

std::string RefusalCodeName(RefusalCode code);
BackendMetadata GetBackendMetadata();
BackendSplitResult SplitClosedMeshByPlane(const BackendRequest& request,
                                          const BackendBudgets& budgets = BackendBudgets{});
} // namespace spf::matter_backend
