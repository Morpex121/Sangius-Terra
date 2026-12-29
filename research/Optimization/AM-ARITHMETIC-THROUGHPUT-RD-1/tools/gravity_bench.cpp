// AM-ARITHMETIC-THROUGHPUT-RD-1: mandatory gravity gate CPU harness (spec section 6A).
// Offline transcription of pinned runtime formulas:
//  - uniform: PhysicalUnits::StandardGravity 9.81 m/s^2 (PhysicalUnits.h:31)
//  - GravityWellActor.cpp:308-310 accel = max(Mu/max(r^2,0.25), 12) m/s^2, unit vector to center
//  - GravityWellActor.cpp:336-337 tidal sigma = 4*rho*Mu*R^2/dist^3, min dist 0.5 m
//  - RuneFieldSI.h:56-75 softened radial Mu/D with C2 quintic window/cutoff
//  - mutual N-body with PhysicalUnits.h:32 G=6.67430e-11 m^3 kg^-1 s^-2
//  - StellarPhysics.h Thriem: game horizon 0.001 m * Mkg; physical r_s = 2*G*M/c^2
// CPU-only; not UE runtime. GPU NOT_RUN.
#include "bench_common.hpp"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace aatrd;

static constexpr double PI = 3.14159265358979323846;
static constexpr int kSamples = 30;
static constexpr int kWarmup = 3;
static uint64_t hash_bits(const void* p, size_t n) {
    const unsigned char* b = (const unsigned char*)p;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}

struct V3 { double x = 0, y = 0, z = 0; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double norm(V3 a) { return std::sqrt(dot(a, a)); }

// ---------------- representation helpers ----------------
struct Ctx { int overflow = 0; };

static void fnum(FILE* f, double x) {
    if (!std::isfinite(x)) std::fprintf(f, "null");
    else std::fprintf(f, "%.17g", x);
}

// FP32 arithmetic wrapped as double API.
static V3 accel_central_f32(V3 r, double mu, Ctx&) {
    float x = float(r.x), y = float(r.y), z = float(r.z);
    float r2 = x * x + y * y + z * z;
    float invr = 1.0f / std::sqrt(r2);
    float f = float(-mu) * invr * invr * invr;
    return {double(x * f), double(y * f), double(z * f)};
}
static double rsqrt_f32(double x) { float v = float(x); float r = 1.0f / std::sqrt(v); return double(r); }
static double rsqrt_newton_f32(double x) {
    // reciprocal sqrt estimate by bit hack + 2 Newton iterations in FP32
    float v = float(x);
    uint32_t i; std::memcpy(&i, &v, 4);
    i = 0x5f3759dfu - (i >> 1);
    float y; std::memcpy(&y, &i, 4);
    y = y * (1.5f - 0.5f * v * y * y);
    y = y * (1.5f - 0.5f * v * y * y);
    return double(y);
}

// FP16 emulated: round to binary16 after every scalar op (F16C convert).
static double h16(double x) { return double(fp16_round(float(x))); }
static V3 accel_central_f16(V3 r, double mu, Ctx& c) {
    double x = h16(r.x), y = h16(r.y), z = h16(r.z);
    double r2 = h16(h16(h16(x * x) + h16(y * y)) + h16(z * z));
    double invr = h16(1.0 / h16(std::sqrt(h16(r2))));
    double invr3 = h16(h16(h16(invr * invr)) * invr);
    double f = h16(h16(-mu) * invr3);
    V3 out{h16(x * f), h16(y * f), h16(z * f)};
    if (!std::isfinite(out.x) || !std::isfinite(out.y) || !std::isfinite(out.z) || r2 == 0.0) c.overflow++;
    return out;
}

// Fixed Q32.32 (int64): multiply via __int128 >>32 (checked range), sqrt/recip via long double
// (mixed transcendental; disclosed FIXED_Q32_MIXED).
static constexpr double QS = 4294967296.0;
static int64_t qfrom(double x, Ctx& c) {
    long double q = (long double)x * (long double)QS;
    if (!(q > -9.1e18L && q < 9.1e18L)) { c.overflow++; return 0; }
    long double fl = q >= 0 ? std::floor(q + 0.5L) : std::ceil(q - 0.5L);
    if (fl > 9.1e18L || fl < -9.1e18L) { c.overflow++; return 0; }
    return (int64_t)fl;
}
static double qto(int64_t q) { return double(q) / QS; }
static int64_t qmul(int64_t a, int64_t b, Ctx& c) {
    __int128 p = (__int128)a * (__int128)b;
    __int128 r = p >= 0 ? ((p + ((__int128)1 << 31)) >> 32) : -(((-p) + ((__int128)1 << 31)) >> 32);
    if (r > (__int128)9000000000000000000LL || r < -(__int128)9000000000000000000LL) { c.overflow++; return 0; }
    return (int64_t)r;
}
static int64_t qadd(int64_t a, int64_t b, Ctx& c) {
    __int128 s = (__int128)a + (__int128)b;
    if (s > (__int128)9000000000000000000LL || s < -(__int128)9000000000000000000LL) { c.overflow++; return 0; }
    return (int64_t)s;
}
static V3 accel_central_q(V3 r, double mu, Ctx& c) {
    int64_t x = qfrom(r.x, c), y = qfrom(r.y, c), z = qfrom(r.z, c);
    int64_t r2 = qadd(qadd(qmul(x, x, c), qmul(y, y, c), c), qmul(z, z, c), c);
    double r2d = qto(r2);
    if (!(r2d > 0)) { c.overflow++; return {}; }
    double invr = 1.0 / std::sqrt(r2d);
    int64_t qi = qfrom(invr, c);
    int64_t qi2 = qmul(qi, qi, c), qi3 = qmul(qi2, qi, c);
    int64_t mq = qfrom(-mu, c);
    int64_t f = qmul(mq, qi3, c);
    return {qto(qmul(x, f, c)), qto(qmul(y, f, c)), qto(qmul(z, f, c))};
}

// Mixed: force computed in FP32, state/integration held in FP64.
static V3 accel_central_mixed(V3 r, double mu, Ctx&) {
    Ctx dummy;
    return accel_central_f32(r, mu, dummy);
}

enum class Rep { FP64, FP32, FP16, FIXED_Q32, MIXED_F32F64 };
static const char* rep_name(Rep r) {
    switch (r) {
        case Rep::FP64: return "FP64";
        case Rep::FP32: return "FP32";
        case Rep::FP16: return "FP16_emulated";
        case Rep::FIXED_Q32: return "FIXED_Q32_MIXED";
        default: return "MIXED_FP32FORCE_FP64STATE";
    }
}
static V3 central_accel(Rep r, V3 p, double mu, Ctx& c) {
    switch (r) {
        case Rep::FP64: { double r2 = p.x*p.x + p.y*p.y + p.z*p.z; double invr = 1.0/std::sqrt(r2); double f = -mu*invr*invr*invr; return {p.x*f, p.y*f, p.z*f}; }
        case Rep::FP32: return accel_central_f32(p, mu, c);
        case Rep::FP16: return accel_central_f16(p, mu, c);
        case Rep::FIXED_Q32: return accel_central_q(p, mu, c);
        default: return accel_central_mixed(p, mu, c);
    }
}

// scalar arithmetic helpers for state integration
static V3 vadd(Rep r, V3 a, V3 b, Ctx& c) {
    if (r == Rep::FP32) return {double(float(a.x)+float(b.x)), double(float(a.y)+float(b.y)), double(float(a.z)+float(b.z))};
    if (r == Rep::FP16) return {h16(h16(a.x)+h16(b.x)), h16(h16(a.y)+h16(b.y)), h16(h16(a.z)+h16(b.z))};
    if (r == Rep::FIXED_Q32) return {qto(qadd(qfrom(a.x,c),qfrom(b.x,c),c)), qto(qadd(qfrom(a.y,c),qfrom(b.y,c),c)), qto(qadd(qfrom(a.z,c),qfrom(b.z,c),c))};
    return a + b;
}
static V3 vsub(Rep r, V3 a, V3 b, Ctx& c) { return vadd(r, a, b * -1.0, c); }
static V3 vscale(Rep r, V3 a, double s, Ctx& c) {
    if (r == Rep::FP32) { float sf = float(s); return {double(float(a.x)*sf), double(float(a.y)*sf), double(float(a.z)*sf)}; }
    if (r == Rep::FP16) { double hs = h16(s); return {h16(h16(a.x)*hs), h16(h16(a.y)*hs), h16(h16(a.z)*hs)}; }
    if (r == Rep::FIXED_Q32) { int64_t qs = qfrom(s, c); return {qto(qmul(qfrom(a.x,c),qs,c)), qto(qmul(qfrom(a.y,c),qs,c)), qto(qmul(qfrom(a.z,c),qs,c))}; }
    return a * s;
}

struct IntegResult { V3 p, v; int overflow = 0; };

// Velocity Verlet around a fixed central source, or constant uniform field.
static IntegResult integrate_central(Rep r, V3 p, V3 v, double mu, double dt, int steps) {
    Ctx c;
    V3 a = central_accel(r, p, mu, c);
    const double halfdt2 = 0.5 * dt * dt;
    for (int i = 0; i < steps; ++i) {
        // p += v*dt + 0.5*a*dt^2
        V3 dp = vscale(r, v, dt, c);
        V3 da = vscale(r, a, halfdt2, c);
        p = vadd(r, p, vadd(r, dp, da, c), c);
        V3 an = central_accel(r, p, mu, c);
        V3 dv = vscale(r, vadd(r, a, an, c), 0.5 * dt, c);
        v = vadd(r, v, dv, c);
        a = an;
    }
    return {p, v, c.overflow};
}
static IntegResult integrate_uniform(Rep r, V3 p, V3 v, V3 a0, double dt, int steps) {
    Ctx c;
    V3 a = (r == Rep::FP32) ? V3{double(float(a0.x)), double(float(a0.y)), double(float(a0.z))} :
          (r == Rep::MIXED_F32F64 ? V3{double(float(a0.x)), double(float(a0.y)), double(float(a0.z))} :
          (r == Rep::FP16 ? V3{h16(a0.x), h16(a0.y), h16(a0.z)} :
          (r == Rep::FIXED_Q32 ? V3{qto(qfrom(a0.x,c)), qto(qfrom(a0.y,c)), qto(qfrom(a0.z,c))} : a0)));
    const double halfdt2 = 0.5 * dt * dt;
    for (int i = 0; i < steps; ++i) {
        V3 dp = vscale(r, v, dt, c), da = vscale(r, a, halfdt2, c);
        p = vadd(r, p, vadd(r, dp, da, c), c);
        v = vadd(r, v, vscale(r, a, dt, c), c);
    }
    return {p, v, c.overflow};
}

// GravityWellActor.cpp:308-310 radial pull (Mu/r^2 with floor 12 m/s^2, r^2 min 0.25).
static V3 accel_well_pull(Rep r, V3 toCenter, double Mu, Ctx& c) {
    // toCenter in metres
    double r2;
    if (r == Rep::FP64) r2 = dot(toCenter, toCenter);
    else if (r == Rep::FP32) { float x=float(toCenter.x),y=float(toCenter.y),z=float(toCenter.z); r2=double(x*x+y*y+z*z); }
    else if (r == Rep::FP16) { double x=h16(toCenter.x),y=h16(toCenter.y),z=h16(toCenter.z); r2=h16(h16(h16(x*x)+h16(y*y))+h16(z*z)); }
    else if (r == Rep::FIXED_Q32) { int64_t x=qfrom(toCenter.x,c),y=qfrom(toCenter.y,c),z=qfrom(toCenter.z,c); r2=qto(qadd(qadd(qmul(x,x,c),qmul(y,y,c),c),qmul(z,z,c),c)); }
    else { float x=float(toCenter.x),y=float(toCenter.y),z=float(toCenter.z); r2=double(x*x+y*y+z*z); }
    double dist2 = std::max(r2, 0.25);
    double a = std::max(Mu / dist2, 12.0);
    double rlen = std::sqrt(std::max(r2, 0.0));
    V3 dir = rlen > 0 ? toCenter * (1.0 / rlen) : V3{0, 0, 0};
    return dir * a;
}
static double tidal_stress(Rep r, double rho, double Mu, double Rb, double dist, Ctx& c) {
    double d3;
    if (r == Rep::FP64) d3 = dist * dist * dist;
    else if (r == Rep::FP32) { float d=float(dist); d3=double(d*d*d); }
    else if (r == Rep::FP16) { double d=h16(dist); d3=h16(h16(h16(d*d))*d); }
    else if (r == Rep::FIXED_Q32) { int64_t qd=qfrom(dist,c); d3=qto(qmul(qmul(qd,qd,c),qd,c)); }
    else { float d=float(dist); d3=double(d*d*d); }
    double num = 4.0 * rho * Mu * Rb * Rb;
    if (r == Rep::FP32 || r == Rep::MIXED_F32F64) return double(float(4.0f) * float(rho) * float(Mu) * float(Rb) * float(Rb) / float(d3));
    if (r == Rep::FP16) { double x=h16(4.0*rho), y=h16(x*Mu); y=h16(y*h16(Rb)); y=h16(y*h16(Rb)); return h16(y / h16(d3)); }
    if (r == Rep::FIXED_Q32) {
        int64_t k=qfrom(4.0*rho*Mu*Rb*Rb,c); int64_t den=qfrom(d3,c);
        return qto(qfrom(qto(k)/qto(den), c)); // mixed divide
    }
    return num / d3;
}

// RuneFieldSI.h:56-75 softened radial field.
static void runefield_eval(Rep r, double Mu, double eps, double w0, double cut, V3 off, double& pot, V3& acc, Ctx& c) {
    double R = std::sqrt(off.x*off.x + off.y*off.y + off.z*off.z);
    if (R >= cut) { pot = 0; acc = {0,0,0}; return; }
    double D = std::sqrt(R*R + eps*eps);
    double W = 1, DW = 0;
    if (R > w0) {
        double width = cut - w0, T = (R - w0) / width, Q = 1 - T;
        W = Q*Q*Q*(1 + 3*T + 6*T*T);
        DW = -30*T*T*Q*Q/width;
    }
    double Base = Mu / D;
    pot = -Base * W;
    double radial = -Base * (W * (R / D) / D - DW);
    if (R > 0) acc = off * (radial / R); else acc = {0,0,0};
    if (r == Rep::FP32) {
        float rx=float(off.x), ry=float(off.y), rz=float(off.z);
        float Rf=std::sqrt(rx*rx+ry*ry+rz*rz);
        float Df=std::sqrt(Rf*Rf+float(eps)*float(eps));
        float Wf=1, DWf=0;
        if (Rf > float(w0)) { float wd=float(cut-w0), T=(Rf-float(w0))/wd, Q=1-T; Wf=Q*Q*Q*(1+3*T+6*T*T); DWf=-30*T*T*Q*Q/wd; }
        float Bf=float(Mu)/Df; pot=double(-Bf*Wf);
        float rad=-Bf*(Wf*(Rf/Df)/Df-DWf);
        acc={double(rad*(rx/Rf)),double(rad*(ry/Rf)),double(rad*(rz/Rf))};
    } else if (r == Rep::FP16) {
        double rx=h16(off.x), ry=h16(off.y), rz=h16(off.z);
        double Rf=h16(std::sqrt(h16(h16(h16(rx*rx)+h16(ry*ry))+h16(rz*rz))));
        double Df=h16(std::sqrt(h16(h16(Rf*Rf)+h16(h16(eps)*h16(eps)))));
        double Wf=1, DWf=0;
        if (Rf > h16(w0)) { double wd=h16(cut-w0), T=h16((Rf-h16(w0))/wd), Q=h16(1-T); Wf=h16(h16(h16(Q*Q)*Q)*h16(1+h16(3*T)+h16(6*h16(T*T)))); DWf=-30.0*T*T*Q*Q/wd; }
        double Bf=h16(h16(Mu)/Df); pot=-Bf*Wf;
        double rad=-Bf*(Wf*(Rf/Df)/Df-DWf);
        acc={rad*(rx/Rf),rad*(ry/Rf),rad*(rz/Rf)};
    } else if (r == Rep::FIXED_Q32) {
        // store R/off in Q32, use long double for transcendental (mixed)
        long double rx=qto(qfrom(off.x,c)), ry=qto(qfrom(off.y,c)), rz=qto(qfrom(off.z,c));
        long double Rf=std::sqrt(rx*rx+ry*ry+rz*rz);
        long double Df=std::sqrt(Rf*Rf+(long double)eps*eps);
        long double Wf=1, DWf=0;
        if (Rf > w0) { long double wd=cut-w0, T=(Rf-w0)/wd, Q=1-T; Wf=Q*Q*Q*(1+3*T+6*T*T); DWf=-30*T*T*Q*Q/wd; }
        long double Bf=Mu/Df; pot=qto(qfrom(-Bf*Wf,c)); long double rad=-Bf*(Wf*(Rf/Df)/Df-DWf);
        acc={qto(qfrom(rad*(rx/Rf),c)), qto(qfrom(rad*(ry/Rf),c)), qto(qfrom(rad*(rz/Rf),c))};
    }
    if (!std::isfinite(pot) || !std::isfinite(acc.x) || !std::isfinite(acc.y) || !std::isfinite(acc.z)) c.overflow++;
}

// ---------------- benchmark drivers ----------------
static Stats bench_central_bodies(Rep rep, int N, int reps) {
    std::vector<V3> pos(N), vel(N);
    for (int i = 0; i < N; ++i) {
        double ang = 2.0 * PI * double(i) / double(N);
        double rr = 20.0 + 0.5 * (i % 11);
        pos[i] = {rr * std::cos(ang), rr * std::sin(ang), 0.1 * (i % 7)};
        double vv = std::sqrt(500.0 / rr);
        vel[i] = {-vv * std::sin(ang), vv * std::cos(ang), 0.0};
    }
    const double mu = 500.0, dt = 0.01;
    return measure_impl([&](uint64_t) {
        Ctx c;
        for (int r = 0; r < reps; ++r) {
            for (int i = 0; i < N; ++i) {
                V3 a = central_accel(rep, pos[i], mu, c);
                V3 dp = vscale(rep, vel[i], dt, c);
                pos[i] = vadd(rep, pos[i], dp, c);
                vel[i] = vadd(rep, vel[i], vscale(rep, a, dt, c), c);
            }
        }
        double s = pos[0].x + vel[0].y;
        return hash_bits(&s, sizeof s);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}

struct Source { V3 p; double mu; };

static std::vector<Source> make_sources(int n) {
    std::vector<Source> src(n);
    for (int i = 0; i < n; ++i) {
        double a = 2.0 * PI * double(i) / double(n);
        double rr = 100.0 + 40.0 * double(i % 17);
        double z = 30.0 * std::sin(double(i) * 1.7);
        double m = 1.0e20 * (1.0 + 0.1 * double(i % 5));
        src[i] = {{rr * std::cos(a), rr * std::sin(a), z}, 6.67430e-11 * m};
    }
    return src;
}
static std::vector<V3> make_bodies(int n) {
    std::vector<V3> b(n);
    for (int i = 0; i < n; ++i) {
        int den = std::max(1, n);
        double a = 2.0 * PI * double((i * 37) % den) / double(den);
        double rr = 50.0 + 5.0 * double(i % 23);
        b[i] = {rr * std::cos(a), rr * std::sin(a), 20.0 * std::cos(double(i) * 0.7)};
    }
    return b;
}
static V3 accel_sources(Rep rep, V3 p, const std::vector<Source>& src, Ctx& c) {
    V3 acc{0, 0, 0};
    for (const auto& s : src) {
        V3 d = s.p - p;
        // softened-free 1/r^3 vector acceleration (declared no softening in direct field)
        V3 a;
        if (rep == Rep::FP64) {
            double r2 = dot(d, d); double invr = 1.0 / std::sqrt(r2); double f = s.mu * invr * invr * invr;
            a = {d.x * f, d.y * f, d.z * f};
        } else if (rep == Rep::FP32) {
            float x=float(d.x), y=float(d.y), z=float(d.z); float r2=x*x+y*y+z*z; float inv=1.0f/std::sqrt(r2); float f=float(s.mu)*inv*inv*inv;
            a={double(x*f), double(y*f), double(z*f)};
        } else if (rep == Rep::FP16) {
            double x=h16(d.x), y=h16(d.y), z=h16(d.z); double r2=h16(h16(h16(x*x)+h16(y*y))+h16(z*z)); double inv=h16(1.0/h16(std::sqrt(h16(r2))));
            double inv3=h16(h16(h16(inv*inv))*inv); double f=h16(s.mu*inv3); a={h16(x*f),h16(y*f),h16(z*f)};
        } else if (rep == Rep::FIXED_Q32) {
            double r2 = dot(d, d); double inv = 1.0/std::sqrt(r2); int64_t qi=qfrom(s.mu*inv*inv*inv,c);
            a={qto(qmul(qfrom(d.x,c),qi,c)), qto(qmul(qfrom(d.y,c),qi,c)), qto(qmul(qfrom(d.z,c),qi,c))};
        } else {
            float x=float(d.x), y=float(d.y), z=float(d.z); float r2=x*x+y*y+z*z; float inv=1.0f/std::sqrt(r2); float f=float(s.mu)*inv*inv*inv;
            a={double(x*f), double(y*f), double(z*f)};
        }
        acc = vadd(rep, acc, a, c);
    }
    return acc;
}
static Stats bench_source_sum(Rep rep, int nSrc, int nBody, int reps) {
    auto src = make_sources(nSrc);
    auto bodies = make_bodies(nBody);
    return measure_impl([&](uint64_t) {
        Ctx c; double checksum = 0;
        for (int r = 0; r < reps; ++r)
            for (int i = 0; i < nBody; ++i) {
                V3 a = accel_sources(rep, bodies[i], src, c);
                checksum += a.x + a.y + a.z;
            }
        return hash_bits(&checksum, sizeof checksum);
    }, (uint64_t)nBody * (uint64_t)reps, kSamples, kWarmup);
}

#if defined(__AVX2__)
// Explicit AVX2 central-field integration step: 8 bodies at once, rsqrt+1 Newton.
static Stats bench_central_simd(int N, int reps) {
    std::vector<float> px(N), py(N), pz(N), vx(N), vy(N), vz(N);
    for (int i = 0; i < N; ++i) {
        double ang = 2.0 * PI * double(i) / double(N), rr = 20.0 + 0.5 * (i % 11), vv = std::sqrt(500.0 / rr);
        px[i] = float(rr * std::cos(ang)); py[i] = float(rr * std::sin(ang)); pz[i] = 0.1f * float(i % 7);
        vx[i] = float(-vv * std::sin(ang)); vy[i] = float(vv * std::cos(ang)); vz[i] = 0.0f;
    }
    return measure_impl([&](uint64_t) {
        const float mu = 500.0f, dt = 0.01f;
        __m256 vmu = _mm256_set1_ps(mu), vdt = _mm256_set1_ps(dt);
        for (int r = 0; r < reps; ++r) {
            for (int i = 0; i + 8 <= N; i += 8) {
                __m256 x = _mm256_loadu_ps(&px[i]), y = _mm256_loadu_ps(&py[i]), z = _mm256_loadu_ps(&pz[i]);
                __m256 r2 = _mm256_fmadd_ps(x, x, _mm256_fmadd_ps(y, y, _mm256_mul_ps(z, z)));
                __m256 inv = _mm256_rsqrt_ps(r2);
                // one Newton refinement: inv = inv*(1.5 - 0.5*r2*inv*inv)
                inv = _mm256_mul_ps(inv, _mm256_fnmadd_ps(_mm256_mul_ps(_mm256_set1_ps(0.5f), r2),
                                                          _mm256_mul_ps(inv, inv), _mm256_set1_ps(1.5f)));
                __m256 inv3 = _mm256_mul_ps(_mm256_mul_ps(inv, inv), inv);
                __m256 f = _mm256_mul_ps(_mm256_set1_ps(-mu), inv3);
                __m256 ax = _mm256_mul_ps(x, f), ay = _mm256_mul_ps(y, f), az = _mm256_mul_ps(z, f);
                __m256 vxv = _mm256_loadu_ps(&vx[i]), vyv = _mm256_loadu_ps(&vy[i]), vzv = _mm256_loadu_ps(&vz[i]);
                x = _mm256_fmadd_ps(vxv, vdt, x); y = _mm256_fmadd_ps(vyv, vdt, y); z = _mm256_fmadd_ps(vzv, vdt, z);
                vxv = _mm256_fmadd_ps(ax, vdt, vxv); vyv = _mm256_fmadd_ps(ay, vdt, vyv); vzv = _mm256_fmadd_ps(az, vdt, vzv);
                _mm256_storeu_ps(&px[i], x); _mm256_storeu_ps(&py[i], y); _mm256_storeu_ps(&pz[i], z);
                _mm256_storeu_ps(&vx[i], vxv); _mm256_storeu_ps(&vy[i], vyv); _mm256_storeu_ps(&vz[i], vzv);
            }
        }
        float chk = px[0] + vy[0];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#endif

// Direct N-body pair force throughput (symmetric pairs; not integrated here).
static Stats bench_nbody_pairs(Rep rep, int N) {
    auto b = make_bodies(N);
    std::vector<double> mass(N, 1.0e18);
    int reps = N <= 64 ? 20 : (N <= 256 ? 4 : 1);
    return measure_impl([&](uint64_t) {
        std::vector<V3> acc(N, V3{0, 0, 0});
        for (int r = 0; r < reps; ++r) {
            for (int i = 0; i < N; ++i)
                for (int j = i + 1; j < N; ++j) {
                    V3 d = b[j] - b[i];
                    double dist2 = dot(d, d) + 1e-6; // softening 1 mm documented
                    double invr = 1.0 / std::sqrt(dist2);
                    double coef = 6.67430e-11 * invr * invr * invr;
                    if (rep == Rep::FP32) { coef = double(float(coef)); }
                    else if (rep == Rep::FP16) { coef = h16(coef); }
                    else if (rep == Rep::FIXED_Q32) { Ctx c; coef = qto(qfrom(coef, c)); }
                    V3 fi = d * (coef * mass[j]);
                    V3 fj = d * (coef * mass[i]);
                    acc[i] = acc[i] + fi; acc[j] = acc[j] - fj;
                }
        }
        double chk = acc[0].x + acc[N - 1].z;
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)(N - 1) / 2 * (uint64_t)reps, kSamples, kWarmup);
}

// ---------------- accuracy scenario emitters ----------------
static void emit_state(FILE* f, const char* name, Rep r, int steps, double dt, V3 p, V3 v, int overflow, double extra_energy = NAN) {
    std::fprintf(f, "{\"case\":\"%s\",\"rep\":\"%s\",\"steps\":%d,\"dt\":", name, rep_name(r), steps);
    fnum(f, dt);
    std::fprintf(f, ",\"px\":"); fnum(f, p.x); std::fprintf(f, ",\"py\":"); fnum(f, p.y); std::fprintf(f, ",\"pz\":"); fnum(f, p.z);
    std::fprintf(f, ",\"vx\":"); fnum(f, v.x); std::fprintf(f, ",\"vy\":"); fnum(f, v.y); std::fprintf(f, ",\"vz\":"); fnum(f, v.z);
    std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":", overflow); fnum(f, extra_energy);
    std::fprintf(f, "}");
}

static void run_two_body_accuracy(FILE* f, Rep rep, int steps, double dt, bool& firstAcc) {
    // equal masses m=1e18 kg, G true, circular separation r=100 m
    const double G = 6.67430e-11, m = 1.0e18, r0 = 100.0;
    const double v0 = std::sqrt(G * (2.0 * m) / r0) * 0.5; // each body half relative speed -> relative v circular
    // Actually relative speed for circular two-body = sqrt(G*(m1+m2)/r); each body v = rel/2
    V3 p1{-r0 / 2, 0, 0}, p2{r0 / 2, 0, 0};
    V3 v1{0, -v0, 0}, v2{0, v0, 0};
    Ctx c;
    auto force = [&](V3& a1, V3& a2) {
        V3 d = p2 - p1; double r2 = dot(d, d); double invr = 1.0 / std::sqrt(r2);
        double coef = G * m * invr * invr * invr;
        if (rep == Rep::FP32 || rep == Rep::MIXED_F32F64) coef = double(float(G) * float(m) * float(invr) * float(invr) * float(invr));
        if (rep == Rep::FP16) coef = h16(h16(h16(G)*h16(m))*h16(h16(h16(invr)*invr))*invr);
        if (rep == Rep::FIXED_Q32) coef = qto(qfrom(G * m * invr * invr * invr, c));
        a1 = d * coef; a2 = d * (-coef);
    };
    V3 a1, a2; force(a1, a2);
    double E0 = -G * m * m / r0 + 0.5 * m * dot(v1, v1) + 0.5 * m * dot(v2, v2);
    V3 L0{p1.y * m * v1.z - p1.z * m * v1.y + p2.y * m * v2.z - p2.z * m * v2.y,
           p1.z * m * v1.x - p1.x * m * v1.z + p2.z * m * v2.x - p2.x * m * v2.z,
           p1.x * m * v1.y - p1.y * m * v1.x + p2.x * m * v2.y - p2.y * m * v2.x};
    for (int i = 0; i < steps; ++i) {
        V3 dp1 = vscale(rep, v1, dt, c), dp2 = vscale(rep, v2, dt, c);
        V3 da1 = vscale(rep, a1, 0.5*dt*dt, c), da2 = vscale(rep, a2, 0.5*dt*dt, c);
        p1 = vadd(rep, p1, vadd(rep, dp1, da1, c), c); p2 = vadd(rep, p2, vadd(rep, dp2, da2, c), c);
        V3 na1, na2; force(na1, na2);
        v1 = vadd(rep, v1, vscale(rep, vadd(rep, a1, na1, c), 0.5*dt, c), c);
        v2 = vadd(rep, v2, vscale(rep, vadd(rep, a2, na2, c), 0.5*dt, c), c);
        a1 = na1; a2 = na2;
    }
    double r = norm(p2 - p1);
    double E = -G * m * m / r + 0.5 * m * (dot(v1, v1) + dot(v2, v2));
    V3 L{p1.y * m * v1.z - p1.z * m * v1.y + p2.y * m * v2.z - p2.z * m * v2.y,
         p1.z * m * v1.x - p1.x * m * v1.z + p2.z * m * v2.x - p2.x * m * v2.z,
         p1.x * m * v1.y - p1.y * m * v1.x + p2.x * m * v2.y - p2.y * m * v2.x};
    V3 P = v1 * m + v2 * m;
    V3 com = (p1 + p2) * 0.5;
    double phase = std::atan2(p2.y, p2.x);
    if (!firstAcc) std::fprintf(f, ",\n"); firstAcc = false;
    std::fprintf(f, "{\"case\":\"two_body_circular\",\"rep\":\"%s\",\"steps\":%d,\"dt\":", rep_name(rep), steps);
    fnum(f, dt);
    std::fprintf(f, ",\"r\":"); fnum(f, r);
    std::fprintf(f, ",\"energy_drift_rel\":"); fnum(f, (E - E0) / std::abs(E0));
    std::fprintf(f, ",\"px\":"); fnum(f, P.x); std::fprintf(f, ",\"py\":"); fnum(f, P.y); std::fprintf(f, ",\"pz\":"); fnum(f, P.z);
    std::fprintf(f, ",\"Lx\":"); fnum(f, L.x - L0.x); std::fprintf(f, ",\"Ly\":"); fnum(f, L.y - L0.y); std::fprintf(f, ",\"Lz\":"); fnum(f, L.z - L0.z);
    std::fprintf(f, ",\"com_x\":"); fnum(f, com.x); std::fprintf(f, ",\"com_y\":"); fnum(f, com.y); std::fprintf(f, ",\"com_z\":"); fnum(f, com.z);
    std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":", c.overflow); fnum(f, E0); std::fprintf(f, "}");
}

int main() {
    FILE* f = stdout;
    const char* metaVer =
#if defined(__clang__)
        __VERSION__;
#else
        "unknown";
#endif
    int metaFast =
#if defined(__FAST_MATH__)
        1;
#else
        0;
#endif
    int metaAvx =
#if defined(__AVX2__)
        1;
#else
        0;
#endif
    int metaFma =
#if defined(__FMA__)
        1;
#else
        0;
#endif
    std::fprintf(f, "{\n\"metadata\":{\"compiler\":\"%s\",\"fast_math\":%d,\"avx2\":%d,\"fma\":%d,\"samples\":30},\n",
        metaVer, metaFast, metaAvx, metaFma);

    // ---- accuracy results ----
    std::fprintf(f, "\"accuracy\":[\n");
    bool firstA = true;
    Rep reps[] = {Rep::FP64, Rep::FP32, Rep::FP16, Rep::FIXED_Q32, Rep::MIXED_F32F64};
    // uniform free fall / ballistic: y0=100, x0=0, v0=(3,2,0), a=(0,0,-9.81)
    struct Case { const char* name; double dt; int steps; };
    Case fallCases[] = {{"uniform_free_fall_dt60_2s", 1.0/60.0, 120}, {"uniform_free_fall_dt120_2s", 1.0/120.0, 240},
                        {"uniform_free_fall_dt240_2s", 1.0/240.0, 480}, {"uniform_free_fall_50steps", 1.0/60.0, 50},
                        {"uniform_free_fall_1000steps", 1.0/60.0, 1000}, {"uniform_free_fall_10000steps", 1.0/60.0, 10000}};
    for (Rep r : reps) {
        for (const auto& fc : fallCases) {
            if (!firstA) std::fprintf(f, ",\n"); firstA = false;
            IntegResult res = integrate_uniform(r, {0, 0, 100}, {3, 2, 0}, {0, 0, -9.81}, fc.dt, fc.steps);
            emit_state(f, fc.name, r, fc.steps, fc.dt, res.p, res.v, res.overflow);
        }
        // fall-time event oracle: from rest z0=100 m, a=-9.81, contact z<=0; interpolate crossing time
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            const double dt = 1.0 / 60.0, a = -9.81;
            V3 p{0, 0, 100}, v{0, 0, 0};
            Ctx c;
            double zprev = p.z, tHit = -1.0;
            V3 acc = (r == Rep::FP32 || r == Rep::MIXED_F32F64) ? V3{0,0,double(float(a))} :
                     (r == Rep::FP16 ? V3{0,0,h16(a)} :
                     (r == Rep::FIXED_Q32 ? V3{0,0,qto(qfrom(a,c))} : V3{0,0,a}));
            for (int i = 0; i < 400; ++i) {
                V3 dp = vscale(r, v, dt, c), da = vscale(r, acc, 0.5*dt*dt, c);
                p = vadd(r, p, vadd(r, dp, da, c), c);
                v = vadd(r, v, vscale(r, acc, dt, c), c);
                if (p.z <= 0.0) {
                    double frac = zprev / (zprev - p.z);
                    tHit = (double(i) + frac) * dt;
                    break;
                }
                zprev = p.z;
            }
            std::fprintf(f, "{\"case\":\"free_fall_event_time_from_rest_100m\",\"rep\":\"%s\",\"steps\":400,\"dt\":", rep_name(r));
            fnum(f, dt);
            std::fprintf(f, ",\"t_hit\":"); fnum(f, tHit);
            std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":null}", c.overflow);
        }
        // large-scale world coordinate FP32 vs local frame: start at world x=2e6 m with local offset 0
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            // simulate world coordinate directly in FP32/FP64; local frame starts at 0 and adds origin separately
            V3 pWorld{r == Rep::FP64 ? 2.0e6 : double(float(2.0e6)), 0, 100};
            IntegResult res = integrate_uniform(r, pWorld, {3, 2, 0}, {0, 0, -9.81}, 1.0/60.0, 1000);
            emit_state(f, "large_scale_world_x2e6m_1000steps", r, 1000, 1.0/60.0, res.p, res.v, res.overflow);
        }
    }
    // local frame: FP32 local offset with FP64 origin stored separately (translation invariant)
    if (!firstA) std::fprintf(f, ",\n"); firstA = false;
    {
        IntegResult res = integrate_uniform(Rep::FP32, {0, 0, 100}, {3, 2, 0}, {0, 0, -9.81}, 1.0/60.0, 1000);
        std::fprintf(f, "{\"case\":\"local_frame_x0_origin2e6m_1000steps\",\"rep\":\"LOCAL_FRAME_FP32\",\"origin_x\":2000000,\"steps\":1000,\"dt\":");
        fnum(f, 1.0/60.0);
        std::fprintf(f, ",\"px\":"); fnum(f, res.p.x); std::fprintf(f, ",\"py\":"); fnum(f, res.p.y); std::fprintf(f, ",\"pz\":"); fnum(f, res.p.z);
        std::fprintf(f, ",\"vx\":"); fnum(f, res.v.x); std::fprintf(f, ",\"vy\":"); fnum(f, res.v.y); std::fprintf(f, ",\"vz\":"); fnum(f, res.v.z);
        std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":null}", res.overflow);
    }
    // central circular orbit: mu=500, r0=20, v0=5, T=8*pi? T=2*pi*r/v = 2*pi*20/5 = 25.1327 s
    const double muC = 500.0, r0C = 20.0, v0C = std::sqrt(muC / r0C);
    const double TC = 2.0 * PI * r0C / v0C;
    struct OrbitCase { const char* name; int steps; double dt; };
    OrbitCase circCases[] = {{"circular_50steps", 50, TC/200.0}, {"circular_1000steps", 1000, TC/200.0},
                             {"circular_100periods_10k", 10000, TC/100.0}, {"circular_100periods_20k", 20000, TC/200.0},
                             {"circular_100periods_40k", 40000, TC/400.0}, {"circular_100periods_160k", 160000, TC/1600.0}};
    for (Rep r : reps) {
        for (const auto& oc : circCases) {
            if (!firstA) std::fprintf(f, ",\n"); firstA = false;
            IntegResult res = integrate_central(r, {r0C, 0, 0}, {0, v0C, 0}, muC, oc.dt, oc.steps);
            emit_state(f, oc.name, r, oc.steps, oc.dt, res.p, res.v, res.overflow);
        }
        // Kepler ellipse rp=10 ra=60 a=35 vp=sqrt(mu*(2/rp-1/a)), 100 periods 20000 steps
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            double rp = 10.0, ra = 60.0, a = 0.5 * (rp + ra), vp = std::sqrt(muC * (2.0 / rp - 1.0 / a));
            double T = 2.0 * PI * std::sqrt(a * a * a / muC);
            IntegResult res = integrate_central(r, {rp, 0, 0}, {0, vp, 0}, muC, T / 200.0, 20000);
            double E0 = 0.5 * vp * vp - muC / rp;
            double E1 = 0.5 * (res.v.x*res.v.x + res.v.y*res.v.y + res.v.z*res.v.z) - muC / norm(res.p);
            emit_state(f, "kepler_ellipse_100periods_20k", r, 20000, T / 200.0, res.p, res.v, res.overflow, (E1 - E0) / std::abs(E0));
            // high-resolution convergence companion (dt/10, 10x steps, still 100 periods)
            IntegResult res2 = integrate_central(r, {rp, 0, 0}, {0, vp, 0}, muC, T / 2000.0, 200000);
            double E2 = 0.5 * (res2.v.x*res2.v.x + res2.v.y*res2.v.y + res2.v.z*res2.v.z) - muC / norm(res2.p);
            if (!firstA) std::fprintf(f, ",\n"); firstA = true; // emit_state handles separator; reset below
            firstA = false;
            emit_state(f, "kepler_ellipse_100periods_200k", r, 200000, T / 2000.0, res2.p, res2.v, res2.overflow, (E2 - E0) / std::abs(E0));
            // restore separator state for subsequent emitters (next emitter writes ",\n" because firstA is now false)
        }
        // well pull formula at fixed points: emit accel magnitude at r=1,3,10,100 m (mu=800)
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            Ctx c; double vals[4] = {0,0,0,0}; double rs[4] = {1.0, 3.0, 10.0, 100.0};
            for (int i = 0; i < 4; ++i) { V3 a = accel_well_pull(r, {rs[i], 0, 0}, 800.0, c); vals[i] = a.x; }
            std::fprintf(f, "{\"case\":\"well_pull_mu800_accel\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,", rep_name(r), c.overflow);
            std::fprintf(f, "\"a_at_1\":"); fnum(f, vals[0]); std::fprintf(f, ",\"a_at_3\":"); fnum(f, vals[1]);
            std::fprintf(f, ",\"a_at_10\":"); fnum(f, vals[2]); std::fprintf(f, ",\"a_at_100\":"); fnum(f, vals[3]);
            std::fprintf(f, ",\"extra_energy\":null}");
        }
        // tidal stress at r=3 m (rho 2700, Mu 800, R=0.5) and min dist 0.5
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            Ctx c; double s3 = tidal_stress(r, 2700.0, 800.0, 0.5, 3.0, c), s05 = tidal_stress(r, 2700.0, 800.0, 0.5, 0.5, c);
            std::fprintf(f, "{\"case\":\"tidal_stress_rho2700_mu800_R0.5\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,", rep_name(r), c.overflow);
            std::fprintf(f, "\"sigma_dist3_pa\":"); fnum(f, s3); std::fprintf(f, ",\"sigma_dist0.5_pa\":"); fnum(f, s05);
            std::fprintf(f, ",\"extra_energy\":null}");
        }
        // RuneFieldSI radial softened field: Mu=1e6, eps=2, w0=5, cut=50, offset (10,0,0) and (40,0,0)
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            Ctx c; double pot1, pot2; V3 a1, a2;
            runefield_eval(r, 1e6, 2.0, 5.0, 50.0, {10, 0, 0}, pot1, a1, c);
            runefield_eval(r, 1e6, 2.0, 5.0, 50.0, {40, 0, 0}, pot2, a2, c);
            std::fprintf(f, "{\"case\":\"runefield_radial_mu1e6_eps2_w0_5_cut50\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,", rep_name(r), c.overflow);
            std::fprintf(f, "\"pot_r10\":"); fnum(f, pot1); std::fprintf(f, ",\"ax_r10\":"); fnum(f, a1.x);
            std::fprintf(f, ",\"pot_r40\":"); fnum(f, pot2); std::fprintf(f, ",\"ax_r40\":"); fnum(f, a2.x);
            std::fprintf(f, ",\"extra_energy\":null}");
        }
        // stellar horizon / Schwarzschild formula: M=1000 kg game 1.0 m, physical 2GM/c^2 ~1.48e-24 m
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            const double G = 6.67430e-11, c = 299792458.0; double M = 1000.0;
            double game = M * 0.001, phys = 2.0 * G * M / (c * c);
            double gameOut, physOut;
            if (r == Rep::FP32 || r == Rep::MIXED_F32F64) { gameOut = double(float(M) * 0.001f); physOut = double(2.0f * float(G) * float(M) / (float(c) * float(c))); }
            else if (r == Rep::FP16) { gameOut = h16(h16(M) * h16(0.001)); physOut = h16(h16(h16(2.0 * G) * h16(M)) / h16(h16(c) * h16(c))); }
            else if (r == Rep::FIXED_Q32) { Ctx c2; gameOut = qto(qmul(qfrom(M, c2), qfrom(0.001, c2), c2)); Ctx c3; physOut = qto(qfrom(phys, c3)); }
            else { gameOut = game; physOut = phys; }
            std::fprintf(f, "{\"case\":\"stellar_horizon_M1000kg\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":0,", rep_name(r));
            std::fprintf(f, "\"game_horizon_m\":"); fnum(f, gameOut); std::fprintf(f, ",\"physical_rs_m\":"); fnum(f, physOut);
            std::fprintf(f, ",\"extra_energy\":null}");
        }
    }
    // superposition accuracy: body0 vs 16 and 256 sources (emit FP64 baseline and all reps)
    {
        auto bodies = make_bodies(64);
        for (int nSrc : {16, 256}) {
            auto src = make_sources(nSrc);
            for (Rep r : reps) {
                if (!firstA) std::fprintf(f, ",\n"); firstA = false;
                Ctx c; V3 a0 = accel_sources(r, bodies[0], src, c);
                std::fprintf(f, "{\"case\":\"superposition_%d_sources_body0\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,", nSrc, rep_name(r), c.overflow);
                std::fprintf(f, "\"ax\":"); fnum(f, a0.x); std::fprintf(f, ",\"ay\":"); fnum(f, a0.y); std::fprintf(f, ",\"az\":"); fnum(f, a0.z);
                std::fprintf(f, ",\"extra_energy\":null}");
            }
            // cancellation: two equal sources at +/-d, body offset eps along x; expected residual small
            for (Rep r : reps) {
                std::vector<Source> s2 = {{{-100.0, 0, 0}, 6.67430e-11 * 1e18}, {{100.0, 0, 0}, 6.67430e-11 * 1e18}};
                if (!firstA) std::fprintf(f, ",\n"); firstA = false;
                Ctx c; V3 a = accel_sources(r, {0.001, 0, 0}, s2, c);
                std::fprintf(f, "{\"case\":\"superposition_cancellation_d100_eps0.001_%dstr\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,", nSrc, rep_name(r), c.overflow);
                std::fprintf(f, "\"ax\":"); fnum(f, a.x); std::fprintf(f, ",\"ay\":"); fnum(f, a.y); std::fprintf(f, ",\"az\":"); fnum(f, a.z);
                std::fprintf(f, ",\"extra_energy\":null}");
            }
        }
    }
    // rsqrt Newton refinement accuracy probe (FP32 bit-hack + 2 Newton) vs exact FP64
    {
        double maxRel = 0; double worst = 1;
        for (int k = 0; k < 200; ++k) {
            double x = std::pow(10.0, -3.0 + 9.0 * double(k) / 199.0);
            double exact = 1.0 / std::sqrt(x);
            double got = rsqrt_newton_f32(x);
            double rel = std::abs(got - exact) / exact;
            if (rel > maxRel) { maxRel = rel; worst = x; }
        }
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        std::fprintf(f, "{\"case\":\"rsqrt_newton_f32_max_rel_1e-3_to_1e6\",\"rep\":\"FP32_NEWTON2\",\"steps\":0,\"dt\":1,\"overflow\":0,\"max_rel_err\":"); fnum(f, maxRel);
        std::fprintf(f, ",\"worst_x\":"); fnum(f, worst); std::fprintf(f, ",\"extra_energy\":null}");
    }
    // mutual N-body two-body accuracy + small 8-body cluster
    for (Rep r : reps) run_two_body_accuracy(f, r, 20000, 0.5 * 2.0 * PI * 100.0 / (std::sqrt(6.67430e-11 * 2e18 / 100.0)) / 200.0, firstA);
    // 8-body direct cluster energy/momentum drift (softening 0.5 m documented), 1000 steps dt=1/60
    for (Rep r : reps) {
        const int N = 8; std::vector<V3> p(N), v(N); std::vector<double> m(N, 1.0e14);
        for (int i = 0; i < N; ++i) {
            double a = 2 * PI * i / N; double rr = 200.0 + 20.0 * (i % 3);
            p[i] = {rr * std::cos(a), rr * std::sin(a), 10.0 * std::sin(1.3 * i)};
            v[i] = {-std::sin(a) * 1.5, std::cos(a) * 1.5, 0.2 * std::cos(i)};
        }
        auto accAll = [&](std::vector<V3>& acc, Ctx& c) {
            acc.assign(N, V3{0, 0, 0});
            for (int i = 0; i < N; ++i) for (int j = i + 1; j < N; ++j) {
                V3 d = p[j] - p[i]; double r2 = dot(d, d) + 0.25; double invr = 1.0 / std::sqrt(r2);
                double coef = 6.67430e-11 * invr * invr * invr;
                if (r == Rep::FP32 || r == Rep::MIXED_F32F64) coef = double(float(6.67430e-11f) * float(invr) * float(invr) * float(invr));
                if (r == Rep::FP16) coef = h16(h16(6.67430e-11) * h16(h16(h16(invr)*invr)*invr));
                if (r == Rep::FIXED_Q32) coef = qto(qfrom(coef, c));
                V3 fi = d * (coef * m[j]); V3 fj = d * (coef * m[i]);
                acc[i] = vadd(r, acc[i], fi, c); acc[j] = vadd(r, acc[j], vsub(r, V3{0,0,0}, fj, c), c);
            }
        };
        auto energy = [&]() {
            double E = 0;
            for (int i = 0; i < N; ++i) E += 0.5 * m[i] * dot(v[i], v[i]);
            for (int i = 0; i < N; ++i) for (int j = i + 1; j < N; ++j) E -= 6.67430e-11 * m[i] * m[j] / std::sqrt(dot(p[j] - p[i], p[j] - p[i]) + 0.25);
            return E;
        };
        Ctx c; std::vector<V3> acc; accAll(acc, c); double E0 = energy();
        const double dt = 1.0 / 60.0;
        for (int step = 0; step < 1000; ++step) {
            for (int i = 0; i < N; ++i) {
                V3 dp = vscale(r, v[i], dt, c), da = vscale(r, acc[i], 0.5*dt*dt, c);
                p[i] = vadd(r, p[i], vadd(r, dp, da, c), c);
            }
            std::vector<V3> an; accAll(an, c);
            for (int i = 0; i < N; ++i) v[i] = vadd(r, v[i], vscale(r, vadd(r, acc[i], an[i], c), 0.5*dt, c), c);
            acc = an;
        }
        V3 P{0,0,0}, com{0,0,0}; double mtot = 0;
        for (int i = 0; i < N; ++i) { P = vadd(r, P, vscale(r, v[i], m[i], c), c); com = vadd(r, com, vscale(r, p[i], m[i], c), c); mtot += m[i]; }
        com = com * (1.0 / mtot);
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        std::fprintf(f, "{\"case\":\"nbody8_cluster_1000steps\",\"rep\":\"%s\",\"steps\":1000,\"dt\":", rep_name(r)); fnum(f, dt);
        std::fprintf(f, ",\"energy_drift_rel\":"); fnum(f, (energy() - E0) / std::abs(E0));
        std::fprintf(f, ",\"px\":"); fnum(f, P.x); std::fprintf(f, ",\"py\":"); fnum(f, P.y); std::fprintf(f, ",\"pz\":"); fnum(f, P.z);
        std::fprintf(f, ",\"com_x\":"); fnum(f, com.x); std::fprintf(f, ",\"com_y\":"); fnum(f, com.y); std::fprintf(f, ",\"com_z\":"); fnum(f, com.z);
        std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":", c.overflow); fnum(f, E0); std::fprintf(f, "}");
    }
    std::fprintf(f, "\n],\n");

    // ---- benchmark rows ----
    std::fprintf(f, "\"rows\":[\n");
    bool firstR = true;
    auto emitRow = [&](const std::string& bench, const char* rep, const std::string& mode, const char* isa, const char* note, const Stats& st) {
        Row rw{bench, rep, mode, isa, note, st};
        if (!firstR) std::fprintf(f, ",\n");
        firstR = false;
        print_row_json(f, rw);
    };
    // micro latency: r2, rsqrt+newton, central accel, integrate step, tidal
    for (Rep r : reps) {
        const char* rn = rep_name(r);
        // dependent latency chain for r2 computation (r2 = x*x+y*y+z*z fed back)
        double it = 1000000;
        auto latStats = [&](auto fn) {
            return measure_impl([&](uint64_t n) {
                V3 p{1.0 + 0.001, 2.0 + 0.002, 3.0 + 0.003};
                double acc = 0;
                for (uint64_t i = 0; i < n; ++i) {
                    V3 a = fn(p);
                    p = {p.x + a.x * 1e-6, p.y + a.y * 1e-6, p.z + 0.001};
                    acc += a.x + a.y + a.z;
                }
                return hash_bits(&acc, sizeof acc);
            }, (uint64_t)it, 30, 3);
        };
        emitRow("gravity_r2_rsqrt_accel_latency", rn, "latency", "scalar", "full 1/r^2 vector acceleration dependent chain", latStats([&](V3 p) { Ctx c; return central_accel(r, p, 500.0, c); }));
        emitRow("gravity_well_pull_latency", rn, "latency", "scalar", "GravityWellActor Mu/r^2 + floor 12 + normalize", latStats([&](V3 p) { Ctx c; return accel_well_pull(r, p, 800.0, c); }));
        // tidal latency
        {
            Stats s = measure_impl([&](uint64_t n) {
                Ctx c; double v = 3.0;
                for (uint64_t i = 0; i < n; ++i) { double sig = tidal_stress(r, 2700.0, 800.0, 0.5, v, c); v += sig * 1e-30; }
                return hash_bits(&v, sizeof v);
            }, 500000, 30, 3);
            emitRow("gravity_tidal_stress_latency", rn, "latency", "scalar", "sigma=4*rho*Mu*R^2/dist^3", s);
        }
        // rune radial field latency
        {
            Stats s = measure_impl([&](uint64_t n) {
                Ctx c; double pot, acc = 0; V3 a;
                for (uint64_t i = 0; i < n; ++i) { runefield_eval(r, 1e6, 2.0, 5.0, 50.0, {10.0 + double(i & 7), 0, 0}, pot, a, c); acc += a.x + pot; }
                return hash_bits(&acc, sizeof acc);
            }, 200000, 30, 3);
            emitRow("gravity_runefield_radial_latency", rn, "latency", "scalar", "softened radial + C2 quintic window", s);
        }
    }
    // throughput: central bodies N=64/512/2048 (integration step per body)
    for (Rep r : reps) {
        for (int N : {64, 512, 2048}) {
            int reps = N <= 64 ? 400 : (N <= 512 ? 100 : 30);
            emitRow("gravity_central_bodies_step", rep_name(r), "throughput", "scalar",
                    ("N=" + std::to_string(N) + " bodies, Verlet kick+accel").c_str(), bench_central_bodies(r, N, reps));
        }
    }
#if defined(__AVX2__)
    for (int N : {64, 512, 2048}) {
        int reps = N <= 64 ? 400 : (N <= 512 ? 100 : 30);
        emitRow("gravity_central_bodies_step", "FP32", "throughput", "AVX2_intrinsic_rsqrt_newton",
                ("N=" + std::to_string(N) + " bodies, 8-lane AVX2 FMA + rsqrt+Newton").c_str(), bench_central_simd(N, reps));
    }
#endif
    // throughput source sums 1/16/256 sources x bodies 64/512/2048
    for (Rep r : reps) {
        for (int ns : {1, 16, 256}) {
            for (int nb : {64, 512, 2048}) {
                int reps = 1;
                long long pairs = (long long)ns * nb;
                if (pairs <= 65536) reps = 16; else if (pairs <= 262144) reps = 4; else if (pairs <= 1048576) reps = 1; else reps = 1;
                // cap total pairs per sample
                while ((long long)ns * nb * reps > 1200000) --reps;
                if (reps < 1) reps = 1;
                emitRow("gravity_source_sum", rep_name(r), "throughput", "scalar",
                        ("sources=" + std::to_string(ns) + ";bodies=" + std::to_string(nb)).c_str(), bench_source_sum(r, ns, nb, reps));
            }
        }
    }
    // direct N-body pairs
    for (Rep r : reps) {
        for (int N : {64, 256, 512}) {
            emitRow("gravity_nbody_direct_pairs", rep_name(r), "throughput", "scalar",
                    ("N=" + std::to_string(N) + " symmetric pairs, softening 1mm").c_str(), bench_nbody_pairs(r, N));
        }
    }
    std::fprintf(f, "\n]}\n");
    return 0;
}
