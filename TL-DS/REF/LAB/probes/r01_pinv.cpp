// POST-OPUS HAIKU · PROBES/r01_pinv.cpp
// R01 (HD-6): uct::pseudo_inverse_sym must write out / residual / rank on success.
// Independent of any model: expected values are textbook inverses.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <conv> PROBES/r01_pinv.cpp -o r01
// Exit: 0 = contract holds (GREEN), 1 = defect reproduced (RED).
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>

static int g_pass = 0, g_fail = 0;
static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static uct::Mat3 diag3(double a, double b, double c) {
    uct::Mat3 m; m.m[0][0] = a; m.m[1][1] = b; m.m[2][2] = c; return m;
}
static uct::Mat3 sentinel() {
    uct::Mat3 m;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) m.m[i][j] = 42.0;
    return m;
}
static double maxdiff(const uct::Mat3& a, const uct::Mat3& b) {
    double d = 0.0;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) d = std::max(d, std::abs(a.m[i][j] - b.m[i][j]));
    return d;
}
int main() {
    {
        uct::Mat3 A = diag3(2, 4, 8);
        uct::Mat3 out = sentinel(); uct::Vec3 res(7, 7, 7); int rank = -1;
        const bool ok = uct::pseudo_inverse_sym(A, 1e-12, out, res, rank);
        const uct::Mat3 want = diag3(0.5, 0.25, 0.125);
        const double d = maxdiff(out, want);
        const double rn = std::sqrt(res.x * res.x + res.y * res.y + res.z * res.z);
        rec("R01a", "diag(2,4,8): ok=1, rank=3, out=diag(0.5,0.25,0.125), residual=0",
            ok && rank == 3 && d < 1e-12 && rn < 1e-12,
            "ok=" + std::to_string(ok) + " rank=" + std::to_string(rank) + " maxdiff=" +
                std::to_string(d) + " |res|=" + std::to_string(rn) +
                " out00=" + std::to_string(out.m[0][0]) + " res.x=" + std::to_string(res.x));
    }
    {
        uct::Mat3 A = diag3(2, 0, 8);
        uct::Mat3 out = sentinel(); uct::Vec3 res(7, 7, 7); int rank = -1;
        const bool ok = uct::pseudo_inverse_sym(A, 1e-12, out, res, rank);
        const uct::Mat3 want = diag3(0.5, 0.0, 0.125);
        rec("R01b", "diag(2,0,8): ok=1, rank=2, out=diag(0.5,0,0.125)",
            ok && rank == 2 && maxdiff(out, want) < 1e-12,
            "ok=" + std::to_string(ok) + " rank=" + std::to_string(rank) +
                " maxdiff=" + std::to_string(maxdiff(out, want)) + " out11=" + std::to_string(out.m[1][1]));
    }
    {
        uct::Mat3 A; A.m[0][0] = 2; A.m[0][1] = 1; A.m[1][0] = 1; A.m[1][1] = 2; A.m[2][2] = 5;
        uct::Mat3 out = sentinel(); uct::Vec3 res(7, 7, 7); int rank = -1;
        const bool ok = uct::pseudo_inverse_sym(A, 1e-12, out, res, rank);
        uct::Mat3 want; want.m[0][0] = 2.0 / 3.0; want.m[0][1] = -1.0 / 3.0; want.m[1][0] = -1.0 / 3.0;
        want.m[1][1] = 2.0 / 3.0; want.m[2][2] = 0.2;
        rec("R01c", "SPD [[2,1,0],[1,2,0],[0,0,5]]: ok=1, rank=3, inverse entries",
            ok && rank == 3 && maxdiff(out, want) < 1e-12,
            "ok=" + std::to_string(ok) + " rank=" + std::to_string(rank) +
                " maxdiff=" + std::to_string(maxdiff(out, want)) + " out01=" + std::to_string(out.m[0][1]));
    }
    {
        uct::Mat3 A = diag3(0, 0, 0);
        uct::Mat3 out = sentinel(); uct::Vec3 res(7, 7, 7); int rank = -1;
        const bool ok = uct::pseudo_inverse_sym(A, 1e-12, out, res, rank);
        rec("R01d", "zero matrix: ok=1, rank=0, out=0 (early branch, control)",
            ok && rank == 0 && maxdiff(out, uct::Mat3::zero()) == 0.0,
            "ok=" + std::to_string(ok) + " rank=" + std::to_string(rank) + " out00=" + std::to_string(out.m[0][0]));
    }
    {
        uct::Mat3 A = diag3(1, -4, 1);
        uct::Mat3 out = sentinel(); uct::Vec3 res(7, 7, 7); int rank = -1;
        const bool ok = uct::pseudo_inverse_sym(A, 1e-12, out, res, rank);
        rec("R01e", "indefinite diag(1,-4,1): refused (ok=0), out untouched", !ok && maxdiff(out, sentinel()) == 0.0,
            "ok=" + std::to_string(ok) + " out00=" + std::to_string(out.m[0][0]));
    }
    std::printf("TOTAL %d: PASS %d FAIL %d -> %s\n", g_pass + g_fail, g_pass, g_fail,
                g_fail == 0 ? "CONTRACT_OK" : "DEFECT_REPRODUCED");
    return g_fail == 0 ? 0 : 1;
}
