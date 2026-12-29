// Optional integrated driver for SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1.
// Text line protocol compatible with the verified boundary probe protocol; no FS/UE/SAR access.
#include "spf/MatterSeparationBackend.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string JStr(const std::string& s)
{
    std::string out = "\"";
    for (unsigned char c : s)
    {
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
            else out.push_back(static_cast<char>(c));
        }
    }
    return out + "\"";
}

std::string JNum(double v)
{
    if (!std::isfinite(v)) return "null";
    char b[64];
    auto r = std::to_chars(b, b + sizeof(b), v, std::chars_format::general, 17);
    return std::string(b, r.ptr);
}

std::string MeshJson(const spf::matter_backend::BackendMesh& m)
{
    std::ostringstream o;
    const int np = m.num_prop;
    const std::size_t nv = m.vertices.size() / 3;
    o << "{\"numProp\":" << np << ",\"vertices\":[";
    for (std::size_t i = 0; i < nv; ++i)
    {
        if (i) o << ",";
        o << "[" << JNum(m.vertices[i * 3]) << "," << JNum(m.vertices[i * 3 + 1]) << "," << JNum(m.vertices[i * 3 + 2]) << "]";
    }
    o << "],\"faces\":[";
    const std::size_t nt = m.faces.size() / 3;
    for (std::size_t i = 0; i < nt; ++i)
    {
        if (i) o << ",";
        o << "[" << m.faces[i * 3] << "," << m.faces[i * 3 + 1] << "," << m.faces[i * 3 + 2] << "]";
    }
    o << "],\"faceIDs\":["; for (std::size_t i = 0; i < m.face_ids.size(); ++i) { if (i) o << ","; o << m.face_ids[i]; }
    o << "],\"runOriginalIDs\":["; for (std::size_t i = 0; i < m.run_original_ids.size(); ++i) { if (i) o << ","; o << m.run_original_ids[i]; }
    o << "],\"runIndex\":["; for (std::size_t i = 0; i < m.run_index.size(); ++i) { if (i) o << ","; o << m.run_index[i]; }
    o << "],\"numPropOut\":" << np;
    if (np > 3)
    {
        o << ",\"vertexProperties\":[";
        for (std::size_t i = 0; i < nv; ++i)
        {
            if (i) o << ",";
            o << "[";
            for (int c = 0; c < np; ++c)
            {
                if (c) o << ",";
                const std::size_t idx = i * static_cast<std::size_t>(np) + static_cast<std::size_t>(c);
                const double val = idx < m.vertex_properties.size() ? m.vertex_properties[idx] : 0.0;
                o << JNum(val);
            }
            o << "]";
        }
        o << "]";
    }
    o << "}";
    return o.str();
}

std::string SideJson(const spf::matter_backend::BackendSide& s)
{
    std::ostringstream o;
    o << "{\"status\":" << JStr(s.status) << ",\"error_code\":" << s.error_code;
    if (!s.ok)
    {
        o << ",\"volume\":0,\"surface_area\":0,\"genus\":0,\"num_vert\":0,\"num_tri\":0,\"decompose_count\":0,\"mesh\":null}";
        return o.str();
    }
    o << ",\"volume\":" << JNum(s.volume) << ",\"surface_area\":" << JNum(s.surface_area)
      << ",\"genus\":" << s.genus << ",\"num_vert\":" << s.num_vert << ",\"num_tri\":" << s.num_tri
      << ",\"decompose_count\":" << s.decompose_count << ",\"mesh\":" << MeshJson(s.mesh) << "}";
    return o.str();
}

std::string ErrorOutput(const std::string& id, const std::string& status, const std::string& message)
{
    std::ostringstream o;
    o << "{\"id\":" << JStr(id) << ",\"probe\":\"SPF_MATTER_BACKEND_OPTIONAL\""
      << ",\"status\":" << JStr(status) << ",\"input_status\":" << JStr(status)
      << ",\"reason\":" << JStr(message) << ",\"first\":null,\"second\":null}";
    return o.str();
}
} // namespace

int main()
{
    std::string line;
    bool in_case = false;
    std::string case_id;
    int num_prop = 3;
    int use_fid = 0;
    std::vector<double> verts;
    std::vector<double> props;
    std::vector<std::uint64_t> tris;
    std::vector<std::uint64_t> fids;
    std::vector<double> plane_n = {0.0, 0.0, 1.0};
    double plane_offset = 0.0;
    bool have_plane = false;
    while (std::getline(std::cin, line))
    {
        if (line.empty()) continue;
        std::istringstream s(line);
        std::string kw;
        s >> kw;
        if (kw == "BEGIN")
        {
            std::string id;
            int np = 3, fid = 0;
            if (!(s >> id >> np >> fid) || id.empty() || np < 3 || (fid != 0 && fid != 1))
            {
                std::cout << ErrorOutput("", "PROBE_BAD_HEADER", "expected BEGIN <id> <numProp>=3+ <useFid=0|1>") << "\n";
                in_case = false;
                continue;
            }
            case_id = id; num_prop = np; use_fid = fid;
            verts.clear(); props.clear(); tris.clear(); fids.clear();
            plane_n = {0.0, 0.0, 1.0}; plane_offset = 0.0; have_plane = false;
            in_case = true;
        }
        else if (kw == "OP" && in_case)
        {
            double nx = 0, ny = 0, nz = 0, off = 0;
            if (!(s >> nx >> ny >> nz >> off))
            {
                std::cout << ErrorOutput(case_id, "PROBE_BAD_OPERATION", "OP requires nx ny nz offset") << "\n";
                in_case = false;
                continue;
            }
            plane_n = {nx, ny, nz};
            plane_offset = off; // offset = dot(unit n, point) per protocol
            have_plane = true;
        }
        else if ((kw == "NV" || kw == "NT") && in_case)
        {
            // Declared counts are informational; actual V/T lines are authoritative.
            continue;
        }
        else if (kw == "V" && in_case)
        {
            double x = 0, y = 0, z = 0;
            if (!(s >> x >> y >> z))
            {
                std::cout << ErrorOutput(case_id, "PROBE_BAD_VERTEX", "V requires x y z") << "\n";
                in_case = false;
                continue;
            }
            verts.push_back(x); verts.push_back(y); verts.push_back(z);
            for (int c = 3; c < num_prop; ++c)
            {
                double p = 0;
                if (!(s >> p)) { p = 0; }
                props.push_back(p);
            }
        }
        else if (kw == "T" && in_case)
        {
            std::uint64_t a = 0, b = 0, c = 0, f = 0;
            if (!(s >> a >> b >> c))
            {
                std::cout << ErrorOutput(case_id, "PROBE_BAD_TRIANGLE", "T requires three vertex indices") << "\n";
                in_case = false;
                continue;
            }
            tris.push_back(a); tris.push_back(b); tris.push_back(c);
            if (use_fid)
            {
                if (!(s >> f)) f = 0;
                fids.push_back(f);
            }
        }
        else if (kw == "END" && in_case)
        {
            in_case = false;
            spf::matter_backend::BackendRequest req;
            req.operation_id = case_id;
            req.vertices = verts;
            req.faces = tris;
            req.num_props = num_prop;
            req.vertex_properties = props;
            if (use_fid) req.face_ids = fids;
            if (have_plane)
            {
                // OP line carries normal and offset=dot(unit normal, point); convert to a point on the plane.
                const double len = std::sqrt(plane_n[0] * plane_n[0] + plane_n[1] * plane_n[1] + plane_n[2] * plane_n[2]);
                if (len > 1e-12)
                {
                    req.plane_normal = plane_n;
                    req.plane_point = {plane_n[0] / len * plane_offset, plane_n[1] / len * plane_offset, plane_n[2] / len * plane_offset};
                }
                else
                {
                    req.plane_normal = plane_n;
                    req.plane_point = {0.0, 0.0, 0.0};
                }
            }
            const auto r = spf::matter_backend::SplitClosedMeshByPlane(req);
            std::ostringstream o;
            o << "{\"id\":" << JStr(case_id)
              << ",\"probe\":\"SPF_MATTER_BACKEND_OPTIONAL\",\"backend\":" << JStr(r.metadata.backend_id)
              << ",\"interface_version\":" << JStr(r.metadata.interface_version)
              << ",\"version\":[4,0,0]"
              << ",\"ok\":" << (r.ok ? "true" : "false")
              << ",\"refusal_code\":" << (r.refusal_code.empty() ? "null" : JStr(r.refusal_code))
              << ",\"reason\":" << JStr(r.reason)
              << ",\"input_status\":" << JStr(r.input_status)
              << ",\"input_error_code\":" << r.input_error_code;
            if (r.ok)
            {
                o << ",\"input_volume\":" << JNum(r.input_volume)
                  << ",\"input_surface_area\":" << JNum(r.input_surface_area)
                  << ",\"input_genus\":" << r.input_genus
                  << ",\"input_num_vert\":" << r.input_num_vert
                  << ",\"input_num_tri\":" << r.input_num_tri
                  << ",\"input_components\":" << r.input_components
                  << ",\"normal\":[" << JNum(r.normal[0]) << "," << JNum(r.normal[1]) << "," << JNum(r.normal[2]) << "]"
                  << ",\"origin_offset\":" << JNum(r.origin_offset)
                  << ",\"split_core_ms\":" << JNum(r.split_core_ms)
                  << ",\"first\":" << SideJson(r.first)
                  << ",\"second\":" << SideJson(r.second)
                  << ",\"trim_plus_volume\":" << JNum(r.trim_plus_volume)
                  << ",\"trim_minus_volume\":" << JNum(r.trim_minus_volume)
                  << ",\"input_mesh\":" << MeshJson(r.input_mesh);
            }
            else
            {
                o << ",\"first\":null,\"second\":null";
            }
            if (r.peak_working_set_bytes >= 0)
                o << ",\"probe_peak_working_set_bytes\":" << r.peak_working_set_bytes;
            o << "}\n";
            std::cout << o.str();
        }
        else if (in_case)
        {
            std::cout << ErrorOutput(case_id, "PROBE_UNKNOWN_DIRECTIVE", "unexpected directive") << "\n";
            in_case = false;
        }
        else
        {
            std::cout << ErrorOutput("", "PROBE_UNKNOWN_DIRECTIVE", "directive outside BEGIN/END") << "\n";
        }
    }
    return 0;
}
