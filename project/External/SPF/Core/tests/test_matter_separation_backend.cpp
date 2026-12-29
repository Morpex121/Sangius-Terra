// Native tests for optional SPF matter separation backend adapter (OFF default target).
#include "spf/MatterSeparationBackend.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace spf::matter_backend;

namespace
{
int g_pass = 0;
int g_fail = 0;
void Check(bool ok, const std::string& name)
{
    if (ok) { ++g_pass; std::cout << "PASS " << name << "\n"; }
    else { ++g_fail; std::cout << "FAIL " << name << "\n"; }
}

BackendRequest UnitCube(const std::string& id = "cube")
{
    BackendRequest r;
    r.operation_id = id;
    r.vertices = {0,0,0, 1,0,0, 1,1,0, 0,1,0, 0,0,1, 1,0,1, 1,1,1, 0,1,1};
    r.faces = {0,3,2, 0,2,1, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 3,7,6, 3,6,2, 0,4,7, 0,7,3, 1,2,6, 1,6,5};
    r.plane_point = {0.3, 0.0, 0.0};
    r.plane_normal = {1.0, 0.0, 0.0};
    return r;
}
}

int main()
{
    const auto meta = GetBackendMetadata();
    Check(meta.backend_id == "manifold_v4.0.0", "metadata_backend_id");
    Check(meta.dependency_version == "v4.0.0" && meta.dependency_commit == "2800e3b453e4c16b4c28530d8cdaa6451d423369", "metadata_pinned_dependency");
    Check(meta.dependency_license == "Apache-2.0", "metadata_license");
    Check(meta.interface_version == "1.0", "metadata_interface_version");
    Check(meta.geometry_only_supported && meta.homogeneous_physical_supported_in_spf_boundary && !meta.heterogeneous_nonconvex_physical_supported, "metadata_scope");
    Check(!meta.production_integration && !meta.automatic_actuator && meta.physical_cutting_law == "NOT_MODELED", "metadata_boundary_flags");
    Check(meta.heterogeneous_physical_refusal == "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "metadata_hetero_refusal");
    Check(meta.budgets.max_vertices == 2000 && meta.budgets.max_triangles == 4000 && meta.budgets.max_output_fragments == 64, "metadata_budgets");

    const auto r = SplitClosedMeshByPlane(UnitCube());
    Check(r.ok, "cube_split_ok");
    Check(std::fabs(r.input_volume - 1.0) < 1e-12, "cube_input_volume");
    Check(std::fabs(r.first.volume - 0.7) < 1e-9 && std::fabs(r.second.volume - 0.3) < 1e-9, "cube_split_volumes_sign_mapping");
    Check(std::fabs(r.trim_plus_volume - 0.7) < 1e-9 && std::fabs(r.trim_minus_volume - 0.3) < 1e-9, "cube_trim_matches_split");
    Check(r.first.mesh.faces.size() > 0 && r.second.mesh.faces.size() > 0, "cube_output_meshes_present");
    Check(r.first.decompose_count == 1 && r.second.decompose_count == 1, "cube_component_counts");

    // Reversed plane normal swaps first/second.
    auto rev = UnitCube("rev");
    rev.plane_normal = {-1.0, 0.0, 0.0};
    const auto rr = SplitClosedMeshByPlane(rev);
    Check(rr.ok && std::fabs(rr.first.volume - 0.3) < 1e-9 && std::fabs(rr.second.volume - 0.7) < 1e-9, "reversed_plane_swaps_sides");

    // Repeated split of first fragment preserves volume sum.
    BackendRequest second;
    second.operation_id = "second";
    second.vertices = r.first.mesh.vertices;
    second.faces = r.first.mesh.faces;
    second.plane_point = {0.0, 0.5, 0.0};
    second.plane_normal = {0.0, 1.0, 0.0};
    const auto rs = SplitClosedMeshByPlane(second);
    Check(rs.ok && std::fabs((rs.first.volume + rs.second.volume) - r.first.volume) < 1e-8, "repeated_split_volume_conservation");

    // Translated coordinates and matching plane point.
    auto shifted = UnitCube("shifted");
    for (std::size_t i = 0; i < shifted.vertices.size(); i += 3) { shifted.vertices[i] += 1000.0; shifted.vertices[i+1] -= 250.0; shifted.vertices[i+2] += 7.0; }
    shifted.plane_point = {1000.3, -250.0, 7.0};
    const auto rshift = SplitClosedMeshByPlane(shifted);
    Check(rshift.ok && std::fabs(rshift.first.volume - 0.7) < 1e-8 && std::fabs(rshift.second.volume - 0.3) < 1e-8, "translated_origin_volume_invariance");

    // Face IDs/props surface provenance passthrough.
    auto prop = UnitCube("prop");
    prop.num_props = 4;
    prop.face_ids.resize(12);
    for (int i = 0; i < 12; ++i) prop.face_ids[static_cast<std::size_t>(i)] = static_cast<std::uint64_t>(i);
    for (int i = 0; i < 8; ++i) prop.vertex_properties.push_back(static_cast<double>(i % 2));
    const auto rp = SplitClosedMeshByPlane(prop);
    Check(rp.ok && rp.first.mesh.num_prop == 4 && !rp.first.mesh.vertex_properties.empty(), "surface_props_output_present");
    Check(!rp.first.mesh.face_ids.empty(), "face_provenance_present");

    // Multi-component disjoint cubes.
    auto two = UnitCube("two");
    const std::size_t nv = two.vertices.size() / 3;
    const std::size_t nt = two.faces.size() / 3;
    for (std::size_t i = 0; i < nv; ++i) two.vertices[i * 3 + 1] += 4.0; // second cube copy below
    const std::size_t old_v = two.vertices.size() / 3;
    for (std::size_t i = 0; i < nv; ++i) { two.vertices.push_back(two.vertices[i*3]); two.vertices.push_back(two.vertices[i*3+1] - 4.0); two.vertices.push_back(two.vertices[i*3+2]); }
    for (std::size_t i = 0; i < nt; ++i) { two.faces.push_back(two.faces[i*3] + old_v); two.faces.push_back(two.faces[i*3+1] + old_v); two.faces.push_back(two.faces[i*3+2] + old_v); }
    // Plane x=0.3 cuts each cube; both sides each have 2 components.
    two.plane_point = {0.3, 0.0, 0.0}; two.plane_normal = {1.0, 0.0, 0.0};
    const auto rtwo = SplitClosedMeshByPlane(two);
    Check(rtwo.ok && rtwo.input_components == 2 && rtwo.first.decompose_count == 2 && rtwo.second.decompose_count == 2, "multi_component_split_components");

    // Refusals: open/non-manifold, budget, nonfinite, heterogeneous.
    auto open = UnitCube("open"); open.faces.resize(open.faces.size() - 3);
    const auto ropen = SplitClosedMeshByPlane(open);
    Check(!ropen.ok && ropen.refusal_code == "REFUSED_INVALID_INPUT", "open_mesh_refused");

    auto budget = UnitCube("budget"); BackendBudgets b; b.max_vertices = 4;
    const auto rbud = SplitClosedMeshByPlane(budget, b);
    Check(!rbud.ok && rbud.refusal_code == "REFUSED_INPUT_BUDGET_EXCEEDED", "vertex_budget_refused");

    auto nonfinite = UnitCube("nan"); nonfinite.vertices[0] = std::nan("");
    const auto rnan = SplitClosedMeshByPlane(nonfinite);
    Check(!rnan.ok && rnan.refusal_code == "REFUSED_NONFINITE_INPUT", "nonfinite_refused");

    auto hetero = UnitCube("hetero"); hetero.scope = RequestedScope::HeterogeneousNonConvexPhysical;
    const auto rhet = SplitClosedMeshByPlane(hetero);
    Check(!rhet.ok && rhet.refusal_code == "REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN", "heterogeneous_physical_refused");

    auto unavailable = UnitCube("empty"); unavailable.vertices.clear(); unavailable.faces.clear();
    const auto rempty = SplitClosedMeshByPlane(unavailable);
    Check(!rempty.ok && rempty.refusal_code == "REFUSED_EMPTY_MESH", "empty_mesh_refused");

    std::cout << "TOTAL pass=" << g_pass << " fail=" << g_fail << "\n";
    if (g_fail == 0) std::cout << "ALL TESTS PASSED\n";
    return g_fail == 0 ? 0 : 1;
}
