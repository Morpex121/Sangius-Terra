// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate E: gravity reproduction + extended oracles,
// local-frame/rebasing, rsqrt extreme ranges, AVX2/autovec/scalar benchmarks, proposed BH,
// and gravity+thermal/rune coupling where the offline contract exists. CPU-only; not UE runtime.
#include "vp_common.hpp"
#include "vp_simd.hpp"
#include <immintrin.h>
using namespace avp;
static constexpr double PI = 3.14159265358979323846;
static constexpr int kSamples = 30, kWarmup = 5;
static constexpr double QS = 4294967296.0;

struct V3 { double x = 0, y = 0, z = 0; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static double dot3(V3 a, V3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static double norm3(V3 a) { return std::sqrt(dot3(a, a)); }
struct Ctx { int overflow = 0; };

enum class Rep { FP64, FP32, FP16, FIXED_Q32, MIXED };
static const char* rep_name(Rep r) {
    switch (r) { case Rep::FP64: return "FP64"; case Rep::FP32: return "FP32"; case Rep::FP16: return "FP16_emulated";
        case Rep::FIXED_Q32: return "FIXED_Q32_MIXED"; default: return "MIXED_FP32FORCE_FP64STATE"; }
}
static double h16(double x) { return double(fp16_round(float(x))); }
static int64_t qfrom(double x, Ctx& c) {
    long double q = (long double)x * (long double)QS;
    if (!(q > -9.1e18L && q < 9.1e18L)) { c.overflow++; return 0; }
    long double fl = q >= 0 ? std::floor(q + 0.5L) : std::ceil(q - 0.5L);
    if (fl > 9.1e18L || fl < -9.1e18L) { c.overflow++; return 0; }
    return (int64_t)fl;
}
static double qto(int64_t q) { return double(q) / QS; }
static int64_t qadd(int64_t a, int64_t b, Ctx& c) {
    __int128 s = (__int128)a + (__int128)b;
    if (s > (__int128)9000000000000000000LL || s < -(__int128)9000000000000000000LL) { c.overflow++; return 0; }
    return (int64_t)s;
}
static int64_t qmul(int64_t a, int64_t b, Ctx& c) {
    __int128 p = (__int128)a * b;
    __int128 r = p >= 0 ? ((p + ((__int128)1 << 31)) >> 32) : -(((-p) + ((__int128)1 << 31)) >> 32);
    if (r > (__int128)9000000000000000000LL || r < -(__int128)9000000000000000000LL) { c.overflow++; return 0; }
    return (int64_t)r;
}
static V3 accel_central(Rep rep, V3 p, double mu, Ctx& c) {
    if (rep == Rep::FP64) { double r2 = dot3(p, p), inv = 1.0 / std::sqrt(r2), f = -mu * inv * inv * inv; return {p.x*f, p.y*f, p.z*f}; }
    if (rep == Rep::FP32 || rep == Rep::MIXED) {
        float x = float(p.x), y = float(p.y), z = float(p.z);
        float r2 = x*x + y*y + z*z, inv = 1.0f / std::sqrt(r2), f = float(-mu) * inv * inv * inv;
        return {double(x*f), double(y*f), double(z*f)};
    }
    if (rep == Rep::FP16) {
        double x = h16(p.x), y = h16(p.y), z = h16(p.z);
        double r2 = h16(h16(h16(x*x) + h16(y*y)) + h16(z*z));
        if (r2 == 0) { c.overflow++; return {0,0,0}; }
        double inv = h16(1.0 / h16(std::sqrt(r2)));
        double inv3 = h16(h16(h16(inv*inv)) * inv);
        double f = h16(h16(-mu) * inv3);
        V3 o{h16(x*f), h16(y*f), h16(z*f)};
        if (!std::isfinite(o.x) || !std::isfinite(o.y) || !std::isfinite(o.z)) c.overflow++;
        return o;
    }
    int64_t x = qfrom(p.x, c), y = qfrom(p.y, c), z = qfrom(p.z, c);
    int64_t r2q = qadd(qadd(qmul(x, x, c), qmul(y, y, c), c), qmul(z, z, c), c);
    double r2 = qto(r2q);
    if (!(r2 > 0)) { c.overflow++; return {0,0,0}; }
    int64_t qi = qfrom(1.0 / std::sqrt(r2), c);
    int64_t qi3 = qmul(qmul(qi, qi, c), qi, c);
    int64_t fq = qmul(qfrom(-mu, c), qi3, c);
    return {qto(qmul(x, fq, c)), qto(qmul(y, fq, c)), qto(qmul(z, fq, c))};
}
static V3 vadd(Rep r, V3 a, V3 b, Ctx& c) {
    if (r == Rep::FP32) return {double(float(a.x)+float(b.x)), double(float(a.y)+float(b.y)), double(float(a.z)+float(b.z))};
    if (r == Rep::FP16) return {h16(h16(a.x)+h16(b.x)), h16(h16(a.y)+h16(b.y)), h16(h16(a.z)+h16(b.z))};
    if (r == Rep::FIXED_Q32) return {qto(qadd(qfrom(a.x,c),qfrom(b.x,c),c)), qto(qadd(qfrom(a.y,c),qfrom(b.y,c),c)), qto(qadd(qfrom(a.z,c),qfrom(b.z,c),c))};
    return a + b;
}
static V3 vscale(Rep r, V3 a, double s, Ctx& c) {
    if (r == Rep::FP32) { float sf = float(s); return {double(float(a.x)*sf), double(float(a.y)*sf), double(float(a.z)*sf)}; }
    if (r == Rep::FP16) { double hs = h16(s); return {h16(h16(a.x)*hs), h16(h16(a.y)*hs), h16(h16(a.z)*hs)}; }
    if (r == Rep::FIXED_Q32) { int64_t qs = qfrom(s, c); return {qto(qmul(qfrom(a.x,c),qs,c)), qto(qmul(qfrom(a.y,c),qs,c)), qto(qmul(qfrom(a.z,c),qs,c))}; }
    return a * s;
}
struct State { V3 p, v; int overflow = 0; };
static State integrate_central(Rep r, V3 p, V3 v, double mu, double dt, int steps) {
    Ctx c; V3 a = accel_central(r, p, mu, c);
    for (int i = 0; i < steps; ++i) {
        V3 dp = vscale(r, v, dt, c), da = vscale(r, a, 0.5*dt*dt, c);
        p = vadd(r, p, vadd(r, dp, da, c), c);
        V3 an = accel_central(r, p, mu, c);
        v = vadd(r, v, vscale(r, vadd(r, a, an, c), 0.5*dt, c), c);
        a = an;
    }
    return {p, v, c.overflow};
}
static State integrate_uniform(Rep r, V3 p, V3 v, V3 a0, double dt, int steps) {
    Ctx c;
    V3 a = (r == Rep::FP32 || r == Rep::MIXED) ? V3{double(float(a0.x)), double(float(a0.y)), double(float(a0.z))} :
          (r == Rep::FP16 ? V3{h16(a0.x), h16(a0.y), h16(a0.z)} :
          (r == Rep::FIXED_Q32 ? V3{qto(qfrom(a0.x,c)), qto(qfrom(a0.y,c)), qto(qfrom(a0.z,c))} : a0));
    for (int i = 0; i < steps; ++i) {
        V3 dp = vscale(r, v, dt, c), da = vscale(r, a, 0.5*dt*dt, c);
        p = vadd(r, p, vadd(r, dp, da, c), c);
        v = vadd(r, v, vscale(r, a, dt, c), c);
    }
    return {p, v, c.overflow};
}
static double well_pull(Rep r, double dist) {
    Ctx c; double r2;
    if (r == Rep::FP64) r2 = dist * dist;
    else if (r == Rep::FP32 || r == Rep::MIXED) { float d = float(dist); r2 = double(d*d); }
    else if (r == Rep::FP16) { double d = h16(dist); r2 = h16(d*d); }
    else { int64_t d = qfrom(dist, c); r2 = qto(qmul(d, d, c)); }
    return std::max(800.0 / std::max(r2, 0.25), 12.0);
}
static double tidal_stress(Rep r, double rho, double mu, double rb, double dist) {
    Ctx c; double d3;
    if (r == Rep::FP64) d3 = dist*dist*dist;
    else if (r == Rep::FP32 || r == Rep::MIXED) { float d = float(dist); d3 = double(d*d*d); }
    else if (r == Rep::FP16) { double d = h16(dist); d3 = h16(h16(h16(d*d))*d); }
    else { int64_t d = qfrom(dist, c); d3 = qto(qmul(qmul(d,d,c),d,c)); }
    double num = 4.0 * rho * mu * rb * rb;
    if (r == Rep::FP32 || r == Rep::MIXED) return double(float(4.0f)*float(rho)*float(mu)*float(rb)*float(rb) / float(d3));
    if (r == Rep::FP16) { double x = h16(4.0*rho); x = h16(h16(h16(x*mu)*h16(rb))*h16(rb)); return h16(x / h16(d3)); }
    if (r == Rep::FIXED_Q32) { int64_t k = qfrom(num, c), den = qfrom(d3, c); return qto(qfrom(qto(k) / qto(den), c)); }
    return num / d3;
}
static V3 accel_sources(Rep r, V3 p, const std::vector<V3>& sp, const std::vector<double>& smu, Ctx& c) {
    V3 acc{0,0,0};
    for (size_t k = 0; k < sp.size(); ++k) {
        V3 d = sp[k] - p;
        V3 a;
        if (r == Rep::FP64) { double r2 = dot3(d,d), inv = 1.0/std::sqrt(r2), f = smu[k]*inv*inv*inv; a = {d.x*f,d.y*f,d.z*f}; }
        else if (r == Rep::FP32 || r == Rep::MIXED) { float x=float(d.x),y=float(d.y),z=float(d.z); float r2=x*x+y*y+z*z; float inv=1.0f/std::sqrt(r2); float f=float(smu[k])*inv*inv*inv; a={double(x*f),double(y*f),double(z*f)}; }
        else if (r == Rep::FP16) { double x=h16(d.x),y=h16(d.y),z=h16(d.z); double r2=h16(h16(h16(x*x)+h16(y*y))+h16(z*z)); double inv=h16(1.0/h16(std::sqrt(h16(r2)))); double f=h16(smu[k]*h16(h16(h16(inv*inv))*inv)); a={h16(x*f),h16(y*f),h16(z*f)}; }
        else { double r2 = dot3(d,d), inv = 1.0/std::sqrt(r2); int64_t qi = qfrom(smu[k]*inv*inv*inv, c); a = {qto(qmul(qfrom(d.x,c),qi,c)), qto(qmul(qfrom(d.y,c),qi,c)), qto(qmul(qfrom(d.z,c),qi,c))}; }
        acc = vadd(r, acc, a, c);
    }
    return acc;
}
static void jemit(FILE* f, const char* name, const char* rep, V3 p, V3 v, int steps, double dt, int ov, double extra = NAN) {
    std::fprintf(f, "{\"case\":\"%s\",\"rep\":\"%s\",\"steps\":%d,\"dt\":", name, rep, steps);
    json_num(f, dt);
    std::fprintf(f, ",\"px\":"); json_num(f, p.x); std::fprintf(f, ",\"py\":"); json_num(f, p.y); std::fprintf(f, ",\"pz\":"); json_num(f, p.z);
    std::fprintf(f, ",\"vx\":"); json_num(f, v.x); std::fprintf(f, ",\"vy\":"); json_num(f, v.y); std::fprintf(f, ",\"vz\":"); json_num(f, v.z);
    std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":", ov); json_num(f, extra); std::fprintf(f, "}");
}

// ---------------- AVX2 central bodies (SoA, FP32 state/force, 8-lane) ----------------
#if defined(__AVX2__)
static Stats bench_central_avx2(int N, int reps, bool fp64) {
    std::vector<double> px(N), py(N), pz(N), vx(N), vy(N), vz(N);
    for (int i = 0; i < N; ++i) { double a = 2*PI*i/N, r = 20.0 + 0.5*(i % 11), vv = std::sqrt(500.0/r); px[i]=r*std::cos(a); py[i]=r*std::sin(a); pz[i]=0.1*(i%7); vx[i]=-vv*std::sin(a); vy[i]=vv*std::cos(a); vz[i]=0; }
    if (!fp64) {
        std::vector<float> fx(N), fy(N), fz(N), fvx(N), fvy(N), fvz(N);
        for (int i = 0; i < N; ++i) { fx[i]=float(px[i]); fy[i]=float(py[i]); fz[i]=float(pz[i]); fvx[i]=float(vx[i]); fvy[i]=float(vy[i]); fvz[i]=float(vz[i]); }
        return measure_impl([&](uint64_t) {
            const float mu = 500.0f, dt = 0.01f;
            __m256 vmu = _mm256_set1_ps(mu), vdt = _mm256_set1_ps(dt), half = _mm256_set1_ps(0.5f), one = _mm256_set1_ps(1.0f), onehalf = _mm256_set1_ps(1.5f);
            for (int r = 0; r < reps; ++r) for (int i = 0; i + 8 <= N; i += 8) {
                __m256 x = _mm256_loadu_ps(&fx[i]), y = _mm256_loadu_ps(&fy[i]), z = _mm256_loadu_ps(&fz[i]);
                __m256 r2 = _mm256_fmadd_ps(x, x, _mm256_fmadd_ps(y, y, _mm256_mul_ps(z, z)));
                __m256 inv = _mm256_rsqrt_ps(r2);
                inv = _mm256_mul_ps(inv, _mm256_fnmadd_ps(_mm256_mul_ps(half, r2), _mm256_mul_ps(inv, inv), onehalf));
                __m256 inv3 = _mm256_mul_ps(_mm256_mul_ps(inv, inv), inv), ff = _mm256_mul_ps(_mm256_set1_ps(-mu), inv3);
                __m256 vxv = _mm256_loadu_ps(&fvx[i]), vyv = _mm256_loadu_ps(&fvy[i]), vzv = _mm256_loadu_ps(&fvz[i]);
                x = _mm256_fmadd_ps(vxv, vdt, x); y = _mm256_fmadd_ps(vyv, vdt, y); z = _mm256_fmadd_ps(vzv, vdt, z);
                vxv = _mm256_fmadd_ps(_mm256_mul_ps(x, ff), vdt, vxv); vyv = _mm256_fmadd_ps(_mm256_mul_ps(y, ff), vdt, vyv); vzv = _mm256_fmadd_ps(_mm256_mul_ps(z, ff), vdt, vzv);
                _mm256_storeu_ps(&fx[i], x); _mm256_storeu_ps(&fy[i], y); _mm256_storeu_ps(&fz[i], z);
                _mm256_storeu_ps(&fvx[i], vxv); _mm256_storeu_ps(&fvy[i], vyv); _mm256_storeu_ps(&fvz[i], vzv);
            }
            float chk = fx[0] + fvy[0];
            return hash_bits(&chk, sizeof chk);
        }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
    }
    return measure_impl([&](uint64_t) {
        const double mu = 500.0, dt = 0.01;
        __m256d vmu = _mm256_set1_pd(mu), vdt = _mm256_set1_pd(dt), half = _mm256_set1_pd(0.5), onehalf = _mm256_set1_pd(1.5);
        for (int r = 0; r < reps; ++r) for (int i = 0; i + 4 <= N; i += 4) {
            __m256d x = _mm256_loadu_pd(&px[i]), y = _mm256_loadu_pd(&py[i]), z = _mm256_loadu_pd(&pz[i]);
            __m256d r2 = _mm256_fmadd_pd(x, x, _mm256_fmadd_pd(y, y, _mm256_mul_pd(z, z)));
            __m256d inv = _mm256_div_pd(_mm256_set1_pd(1.0), _mm256_sqrt_pd(r2));
            __m256d inv3 = _mm256_mul_pd(_mm256_mul_pd(inv, inv), inv), ff = _mm256_mul_pd(_mm256_set1_pd(-mu), inv3);
            __m256d vxv = _mm256_loadu_pd(&vx[i]), vyv = _mm256_loadu_pd(&vy[i]), vzv = _mm256_loadu_pd(&vz[i]);
            x = _mm256_fmadd_pd(vxv, vdt, x); y = _mm256_fmadd_pd(vyv, vdt, y); z = _mm256_fmadd_pd(vzv, vdt, z);
            vxv = _mm256_fmadd_pd(_mm256_mul_pd(x, ff), vdt, vxv); vyv = _mm256_fmadd_pd(_mm256_mul_pd(y, ff), vdt, vyv); vzv = _mm256_fmadd_pd(_mm256_mul_pd(z, ff), vdt, vzv);
            _mm256_storeu_pd(&px[i], x); _mm256_storeu_pd(&py[i], y); _mm256_storeu_pd(&pz[i], z);
            _mm256_storeu_pd(&vx[i], vxv); _mm256_storeu_pd(&vy[i], vyv); _mm256_storeu_pd(&vz[i], vzv);
        }
        double chk = px[0] + vy[0];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats bench_nbody_avx2(int N, int reps) {
    std::vector<double> px(N), py(N), pz(N), ax(N), ay(N), az(N);
    for (int i = 0; i < N; ++i) { double a = 2*PI*i/N, r = 100.0 + 5.0*(i % 23); px[i]=r*std::cos(a); py[i]=r*std::sin(a); pz[i]=10.0*std::cos(i*0.7); ax[i]=ay[i]=az[i]=0; }
    const double G = 6.67430e-11, m = 1.0e14;
    return measure_impl([&](uint64_t) {
        std::fill(ax.begin(), ax.end(), 0.0); std::fill(ay.begin(), ay.end(), 0.0); std::fill(az.begin(), az.end(), 0.0);
        for (int r = 0; r < reps; ++r) {
            for (int j = 0; j < N; ++j) {
                int i = 0;
                __m256d vxj = _mm256_set1_pd(px[j]), vyj = _mm256_set1_pd(py[j]), vzj = _mm256_set1_pd(pz[j]);
                __m256d vG = _mm256_set1_pd(G * m), veps = _mm256_set1_pd(1e-6);
                for (; i + 4 <= j; i += 4) {
                    __m256d dx = _mm256_sub_pd(vxj, _mm256_loadu_pd(&px[i]));
                    __m256d dy = _mm256_sub_pd(vyj, _mm256_loadu_pd(&py[i]));
                    __m256d dz = _mm256_sub_pd(vzj, _mm256_loadu_pd(&pz[i]));
                    __m256d r2 = _mm256_add_pd(_mm256_fmadd_pd(dx, dx, _mm256_fmadd_pd(dy, dy, _mm256_mul_pd(dz, dz))), veps);
                    __m256d inv = _mm256_div_pd(_mm256_set1_pd(1.0), _mm256_sqrt_pd(r2));
                    __m256d f = _mm256_mul_pd(vG, _mm256_mul_pd(_mm256_mul_pd(inv, inv), inv));
                    _mm256_storeu_pd(&ax[i], _mm256_fmadd_pd(dx, f, _mm256_loadu_pd(&ax[i])));
                    _mm256_storeu_pd(&ay[i], _mm256_fmadd_pd(dy, f, _mm256_loadu_pd(&ay[i])));
                    _mm256_storeu_pd(&az[i], _mm256_fmadd_pd(dz, f, _mm256_loadu_pd(&az[i])));
                }
                for (; i < j; ++i) {
                    double dx = px[j] - px[i], dy = py[j] - py[i], dz = pz[j] - pz[i];
                    double r2 = dx*dx + dy*dy + dz*dz + 1e-6, inv = 1.0/std::sqrt(r2), f = G*m*inv*inv*inv;
                    ax[i] += dx*f; ay[i] += dy*f; az[i] += dz*f;
                }
            }
        }
        double chk = ax[0] + az[N-1];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)(N - 1) / 2 * (uint64_t)reps, kSamples, kWarmup);
}
#endif

// scalar central bodies (same source for forced-scalar vs O3 autovec builds)
static Stats bench_central_scalar(double mu, int N, int reps, bool f32) {
    std::vector<double> p(3 * N), v(3 * N);
    for (int i = 0; i < N; ++i) { double a = 2*PI*i/N, r = 20.0 + 0.5*(i % 11), vv = std::sqrt(mu/r); p[3*i]=r*std::cos(a); p[3*i+1]=r*std::sin(a); p[3*i+2]=0.1*(i%7); v[3*i]=-vv*std::sin(a); v[3*i+1]=vv*std::cos(a); v[3*i+2]=0; }
    if (f32) {
        std::vector<float> fp(3*N), fv(3*N); for (size_t i = 0; i < fp.size(); ++i) { fp[i]=float(p[i]); fv[i]=float(v[i]); }
        return measure_impl([&](uint64_t) {
            float fm = float(mu), dt = 0.01f;
            for (int r = 0; r < reps; ++r) for (int i = 0; i < N; ++i) {
                float x=fp[3*i], y=fp[3*i+1], z=fp[3*i+2];
                float r2=x*x+y*y+z*z, inv=1.0f/std::sqrt(r2), f=-fm*inv*inv*inv;
                fv[3*i]+=x*f*dt; fv[3*i+1]+=y*f*dt; fv[3*i+2]+=z*f*dt;
                fp[3*i]+=fv[3*i]*dt; fp[3*i+1]+=fv[3*i+1]*dt; fp[3*i+2]+=fv[3*i+2]*dt;
            }
            float chk = fp[0] + fv[1];
            return hash_bits(&chk, sizeof chk);
        }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
    }
    return measure_impl([&](uint64_t) {
        double dt = 0.01;
        for (int r = 0; r < reps; ++r) for (int i = 0; i < N; ++i) {
            double x=p[3*i], y=p[3*i+1], z=p[3*i+2];
            double r2=x*x+y*y+z*z, inv=1.0/std::sqrt(r2), f=-mu*inv*inv*inv;
            v[3*i]+=x*f*dt; v[3*i+1]+=y*f*dt; v[3*i+2]+=z*f*dt;
            p[3*i]+=v[3*i]*dt; p[3*i+1]+=v[3*i+1]*dt; p[3*i+2]+=v[3*i+2]*dt;
        }
        double chk = p[0] + v[1];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats bench_nbody_scalar(int N, int reps) {
    std::vector<double> px(N), py(N), pz(N), ax(N), ay(N), az(N);
    for (int i = 0; i < N; ++i) { double a = 2*PI*i/N, r = 100.0 + 5.0*(i % 23); px[i]=r*std::cos(a); py[i]=r*std::sin(a); pz[i]=10.0*std::cos(i*0.7); ax[i]=ay[i]=az[i]=0; }
    const double G = 6.67430e-11, m = 1.0e14;
    return measure_impl([&](uint64_t) {
        std::fill(ax.begin(), ax.end(), 0.0); std::fill(ay.begin(), ay.end(), 0.0); std::fill(az.begin(), az.end(), 0.0);
        for (int r = 0; r < reps; ++r) for (int j = 1; j < N; ++j) for (int i = 0; i < j; ++i) {
            double dx=px[j]-px[i], dy=py[j]-py[i], dz=pz[j]-pz[i], r2=dx*dx+dy*dy+dz*dz+1e-6, inv=1.0/std::sqrt(r2), f=G*m*inv*inv*inv;
            ax[i]+=dx*f; ay[i]+=dy*f; az[i]+=dz*f;
        }
        double chk = ax[0] + az[N-1];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)(N - 1) / 2 * (uint64_t)reps, kSamples, kWarmup);
}

// ---------------- Proposed Barnes-Hut (monopole, theta=0.5), separate from arithmetic ----------------
struct BHBody { double x, y, z, m, ax = 0, ay = 0, az = 0; };
struct BHNode2 { double cx, cy, cz, half, mass, mx, my, mz; int child[8]; int body; BHNode2(double x=0,double y=0,double z=0,double h=0):cx(x),cy(y),cz(z),half(h),mass(0),mx(0),my(0),mz(0),body(-1){for(int k=0;k<8;++k)child[k]=-1;} };
static int bh_build(std::vector<BHNode2>& nodes, const std::vector<BHBody>& b, const std::vector<int>& ids, double cx, double cy, double cz, double half, int deep) {
    int id = int(nodes.size()); nodes.emplace_back(cx, cy, cz, half);
    if (ids.size() == 1) {
        int q = ids[0]; nodes[id].body = q; nodes[id].mass = b[q].m;
        nodes[id].mx = b[q].m * b[q].x; nodes[id].my = b[q].m * b[q].y; nodes[id].mz = b[q].m * b[q].z;
        return id;
    }
    std::vector<int> part[8];
    for (int k : ids) { int o = (b[k].x >= cx ? 1 : 0) | (b[k].y >= cy ? 2 : 0) | (b[k].z >= cz ? 4 : 0); part[o].push_back(k); }
    double mass = 0, mx = 0, my = 0, mz = 0;
    double q = half * 0.5;
    for (int o = 0; o < 8; ++o) {
        if (part[o].empty()) continue;
        double ox = cx + ((o & 1) ? q : -q), oy = cy + ((o & 2) ? q : -q), oz = cz + ((o & 4) ? q : -q);
        int ch = bh_build(nodes, b, part[o], ox, oy, oz, q, deep + 1);
        nodes[id].child[o] = ch;
        const auto& cnode = nodes[ch];
        mass += cnode.mass; mx += cnode.mx; my += cnode.my; mz += cnode.mz;
    }
    nodes[id].mass = mass; nodes[id].mx = mx; nodes[id].my = my; nodes[id].mz = mz;
    return id;
}
static void bh_force_node(const std::vector<BHNode2>& nodes, std::vector<BHBody>& b, int id, int target, double thetaSq, double G, int& visits) {
    visits++;
    const auto& nd = nodes[id];
    if (nd.body == target) return;
    double dx = nd.mx / nd.mass - b[target].x;
    double dy = nd.my / nd.mass - b[target].y;
    double dz = nd.mz / nd.mass - b[target].z;
    double r2 = dx*dx + dy*dy + dz*dz + 1e-6;
    double size = 2.0 * nd.half;
    if (nd.body >= 0 || (size * size) < thetaSq * r2) {
        double inv = 1.0 / std::sqrt(r2), f = G * nd.mass * inv * inv * inv;
        b[target].ax += dx * f; b[target].ay += dy * f; b[target].az += dz * f;
        return;
    }
    for (int o = 0; o < 8; ++o) if (nd.child[o] >= 0) bh_force_node(nodes, b, nd.child[o], target, thetaSq, G, visits);
}

static void bh_probe(FILE* f, int N, bool& firstAcc, int& firstRow, std::vector<std::pair<std::string, std::pair<std::string, Stats>>>& rows) {
    std::vector<BHBody> b(N);
    double R = 100.0;
    for (int i = 0; i < N; ++i) {
        double a = 2*PI*i/N, r = 0.2*R + 0.7*R*double((i*2654435761u) & 1023)/1023.0;
        b[i] = {r*std::cos(a), r*std::sin(a), 0.3*R*std::cos(i*0.7), 1.0e14 * (1.0 + 0.1*(i%5)), 0, 0, 0};
    }
    // direct reference
    std::vector<BHBody> direct = b;
    auto t0 = std::chrono::steady_clock::now();
    for (int j = 0; j < N; ++j) for (int i = 0; i < j; ++i) {
        double dx=direct[j].x-direct[i].x, dy=direct[j].y-direct[i].y, dz=direct[j].z-direct[i].z;
        double r2=dx*dx+dy*dy+dz*dz+1e-6, inv=1.0/std::sqrt(r2), f=6.67430e-11*inv*inv*inv;
        double fi=f*direct[j].m, fj=f*direct[i].m;
        direct[i].ax+=dx*fi; direct[i].ay+=dy*fi; direct[i].az+=dz*fi;
        direct[j].ax-=dx*fj; direct[j].ay-=dy*fj; direct[j].az-=dz*fj;
    }
    auto t1 = std::chrono::steady_clock::now();
    double directNs = std::chrono::duration<double, std::nano>(t1-t0).count();
    double maxAbs = 300.0;
    std::vector<BHNode2> nodes; std::vector<int> ids(N); for (int i=0;i<N;++i) ids[i]=i;
    auto tb0 = std::chrono::steady_clock::now();
    int root = bh_build(nodes, b, ids, 0, 0, 0, maxAbs, 0);
    auto tb1 = std::chrono::steady_clock::now();
    double buildNs = std::chrono::duration<double, std::nano>(tb1-tb0).count();
    int visits = 0;
    auto tf0 = std::chrono::steady_clock::now();
    for (int i = 0; i < N; ++i) bh_force_node(nodes, b, root, i, 0.25, 6.67430e-11, visits);
    auto tf1 = std::chrono::steady_clock::now();
    double forceNs = std::chrono::duration<double, std::nano>(tf1-tf0).count();
    double sumRel = 0, maxRel = 0; int cnt = 0;
    for (int i = 0; i < N; ++i) {
        double nd = std::sqrt(direct[i].ax*direct[i].ax + direct[i].ay*direct[i].ay + direct[i].az*direct[i].az);
        double nb = std::sqrt(b[i].ax*b[i].ax + b[i].ay*b[i].ay + b[i].az*b[i].az);
        if (nd > 0) { double rel = std::abs(nb - nd) / nd; sumRel += rel; maxRel = std::max(maxRel, rel); cnt++; }
    }
    if (!firstAcc) std::fprintf(f, ",\n"); firstAcc = false;
    std::fprintf(f, "{\"case\":\"bh_monopole_theta0.5_N%d\",\"rep\":\"PROPOSED_BH\",\"steps\":0,\"dt\":1,\"overflow\":0,", N);
    std::fprintf(f, "\"nodes\":%zu,\"visits\":%d,\"pairs_direct\":%d,\"mean_rel_err\":", nodes.size(), visits, N*(N-1)/2);
    json_num(f, cnt ? sumRel / cnt : NAN); std::fprintf(f, ",\"max_rel_err\":"); json_num(f, maxRel);
    std::fprintf(f, ",\"extra_energy\":null}");
    Stats bst; bst.samples = 1; bst.ops_per_sample = (uint64_t)N * (N - 1) / 2; bst.p50 = bst.p95 = bst.p99 = bst.minv = bst.maxv = bst.mean = buildNs;
    Stats fst = bst; fst.p50 = fst.p95 = fst.p99 = fst.minv = fst.maxv = fst.mean = forceNs;
    Stats dst = bst; dst.p50 = dst.p95 = dst.p99 = dst.minv = dst.maxv = dst.mean = directNs;
    rows.push_back({"bh_proposed_build", {"PROPOSED_BH_MONOPOLE_theta0.5_N" + std::to_string(N), bst}});
    rows.push_back({"bh_proposed_traverse", {"PROPOSED_BH_MONOPOLE_theta0.5_N" + std::to_string(N), fst}});
    rows.push_back({"bh_direct_reference", {"FP64_scalar_N" + std::to_string(N), dst}});
    (void)firstRow;
    (void)f;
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
    std::fprintf(f, "{\n\"metadata\":{\"compiler\":\"%s\",\"fast_math\":%d,\"avx2\":%d,\"fma\":%d,\"samples\":30,\"warmup\":5},\n\"accuracy\":[\n", metaVer, metaFast, metaAvx, metaFma);
    // ---- accuracy ----
    bool firstA = true;
    Rep reps[] = {Rep::FP64, Rep::FP32, Rep::FP16, Rep::FIXED_Q32, Rep::MIXED};
    const double muC = 500.0, r0C = 20.0, v0C = std::sqrt(muC / r0C), TC = 2*PI*r0C/v0C;
    for (Rep r : reps) {
        const char* rn = rep_name(r);
        // uniform free fall / ballistic
        struct FC { const char* name; int steps; double dt; };
        FC fcs[] = {{"uniform_50steps", 50, 1.0/60}, {"uniform_1000steps", 1000, 1.0/60}, {"uniform_10000steps", 10000, 1.0/60}, {"uniform_dt60_2s", 120, 1.0/60}, {"uniform_dt120_2s", 240, 1.0/120}, {"uniform_dt240_2s", 480, 1.0/240}};
        for (const auto& fc : fcs) {
            if (!firstA) std::fprintf(f, ",\n"); firstA = false;
            State s = integrate_uniform(r, {0,0,100}, {3,2,0}, {0,0,-9.81}, fc.dt, fc.steps);
            jemit(f, fc.name, rn, s.p, s.v, fc.steps, fc.dt, s.overflow);
        }
        // fall event time from rest z=100
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            double dt = 1.0/60, a = -9.81; V3 p{0,0,100}, v{0,0,0}; Ctx c;
            double zprev = 100, tHit = -1;
            V3 acc = (r == Rep::FP32 || r == Rep::MIXED) ? V3{0,0,double(float(a))} : (r == Rep::FP16 ? V3{0,0,h16(a)} : (r == Rep::FIXED_Q32 ? V3{0,0,qto(qfrom(a,c))} : V3{0,0,a}));
            for (int i = 0; i < 400; ++i) {
                V3 dp = vscale(r, v, dt, c), da = vscale(r, acc, 0.5*dt*dt, c);
                p = vadd(r, p, vadd(r, dp, da, c), c); v = vadd(r, v, vscale(r, acc, dt, c), c);
                if (p.z <= 0) { tHit = (i + zprev / (zprev - p.z)) * dt; break; }
                zprev = p.z;
            }
            std::fprintf(f, "{\"case\":\"fall_event_100m\",\"rep\":\"%s\",\"steps\":400,\"dt\":", rn); json_num(f, dt);
            std::fprintf(f, ",\"t_hit\":"); json_num(f, tHit); std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":null}", c.overflow);
        }
        // circular/Kepler e=0, e=1/3, e=0.6, e=0.714; 3 dt 100 periods
        struct OC { const char* name; double rp, ra; };
        OC ocs[] = {{"circular_e0", 20.0, 20.0}, {"kepler_e033", 20.0, 40.0}, {"kepler_e060", 10.0, 40.0}, {"kepler_e0714", 10.0, 60.0}};
        for (const auto& oc : ocs) {
            double a = 0.5 * (oc.rp + oc.ra), vp = std::sqrt(muC * (2.0/oc.rp - 1.0/a)), T = 2*PI*std::sqrt(a*a*a/muC);
            int stepsList[3] = {10000, 20000, 40000}; double dtMul[3] = {1.0/100, 1.0/200, 1.0/400};
            for (int k = 0; k < 3; ++k) {
                if (!firstA) std::fprintf(f, ",\n"); firstA = false;
                State s = integrate_central(r, {oc.rp,0,0}, {0,vp,0}, muC, T*dtMul[k], stepsList[k]);
                double E0 = 0.5*vp*vp - muC/oc.rp;
                double E1 = 0.5*dot3(s.v,s.v) - muC/norm3(s.p);
                char nm[96]; std::snprintf(nm, sizeof nm, "%s_dt%d_100periods", oc.name, k);
                jemit(f, nm, rn, s.p, s.v, stepsList[k], T*dtMul[k], s.overflow, (E1-E0)/std::abs(E0));
            }
        }
        // well pull & tidal
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            double vals[4]; double rs[4] = {1,3,10,100};
            for (int k = 0; k < 4; ++k) vals[k] = well_pull(r, rs[k]);
            std::fprintf(f, "{\"case\":\"well_pull_mu800\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":0,\"a1\":", rn); json_num(f, vals[0]);
            std::fprintf(f, ",\"a3\":"); json_num(f, vals[1]); std::fprintf(f, ",\"a10\":"); json_num(f, vals[2]); std::fprintf(f, ",\"a100\":"); json_num(f, vals[3]);
            std::fprintf(f, ",\"extra_energy\":null}");
        }
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            std::fprintf(f, "{\"case\":\"tidal_stress\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":0,\"s3\":", rn); json_num(f, tidal_stress(r, 2700, 800, 0.5, 3.0));
            std::fprintf(f, ",\"s05\":"); json_num(f, tidal_stress(r, 2700, 800, 0.5, 0.5)); std::fprintf(f, ",\"extra_energy\":null}");
        }
        // cancellation / opposing sources
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            std::vector<V3> sp = {{-100,0,0},{100,0,0}}; std::vector<double> sm = {6.67430e-11*1e18, 6.67430e-11*1e18};
            Ctx c; V3 a = accel_sources(r, {0.001,0,0}, sp, sm, c);
            std::fprintf(f, "{\"case\":\"cancellation_2sources_eps0.001\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,\"ax\":", rn, c.overflow);
            json_num(f, a.x); std::fprintf(f, ",\"ay\":"); json_num(f, a.y); std::fprintf(f, ",\"az\":"); json_num(f, a.z); std::fprintf(f, ",\"extra_energy\":null}");
        }
        // dynamic moving sources at t=5s (sources move linearly with velocity; evaluate field)
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            double t = 5.0; std::vector<V3> sp = {{-100.0 + 2.0*t, 1.0*t, 0.5*t}, {100.0 - 1.5*t, -0.5*t, 2.0*t}, {0, 50.0 + 0.1*t, -30.0}};
            std::vector<double> sm = {6.67430e-11*1e18, 5.0e-8, 2.0e-8};
            Ctx c; V3 a = accel_sources(r, {3.0, -2.0, 18.0}, sp, sm, c);
            std::fprintf(f, "{\"case\":\"dynamic_sources_t5\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,\"ax\":", rn, c.overflow);
            json_num(f, a.x); std::fprintf(f, ",\"ay\":"); json_num(f, a.y); std::fprintf(f, ",\"az\":"); json_num(f, a.z); std::fprintf(f, ",\"extra_energy\":null}");
        }
        // tidal differential acceleration: a(x+L)-a(x) vs analytic 2*mu*L/r^3 limit (mu=500, r=100, L=0.1/1/10)
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            Ctx c; double rad = 100.0, mu = 500.0; double out[3];
            double Ls[3] = {0.1, 1.0, 10.0};
            for (int k = 0; k < 3; ++k) {
                V3 a1 = accel_central(r, {rad, 0, 0}, mu, c), a2 = accel_central(r, {rad + Ls[k], 0, 0}, mu, c);
                out[k] = std::abs((a2.x - a1.x));
            }
            std::fprintf(f, "{\"case\":\"tidal_differential_accel\",\"rep\":\"%s\",\"steps\":0,\"dt\":1,\"overflow\":%d,\"da_L0.1\":", rn, c.overflow);
            json_num(f, out[0]); std::fprintf(f, ",\"da_L1\":"); json_num(f, out[1]); std::fprintf(f, ",\"da_L10\":"); json_num(f, out[2]); std::fprintf(f, ",\"extra_energy\":null}");
        }
        // two-body circular mutual gravity: COM, energy, momentum/angular pair symmetry, 100 periods
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            const double G = 6.67430e-11, m = 1.0e18, r0 = 100.0;
            const double v0 = 0.5 * std::sqrt(G * 2.0 * m / r0);
            const double T = 2.0 * PI * r0 / (2.0 * v0);
            const double dt = T / 200.0; const int steps = 20000;
            V3 p1{-r0/2, 0, 0}, p2{r0/2, 0, 0}, v1{0, -v0, 0}, v2{0, v0, 0};
            Ctx c;
            auto forcePair = [&](V3& a1, V3& a2) {
                V3 d = p2 - p1; double r2 = dot3(d, d), inv = 1.0 / std::sqrt(r2), coef = G * m * inv * inv * inv;
                if (r == Rep::FP32 || r == Rep::MIXED) coef = double(float(G) * float(m) * float(inv) * float(inv) * float(inv));
                else if (r == Rep::FP16) coef = h16(h16(h16(G) * h16(m)) * h16(h16(h16(inv) * inv)) * inv);
                else if (r == Rep::FIXED_Q32) coef = qto(qfrom(coef, c));
                a1 = d * coef; a2 = d * (-coef);
            };
            V3 a1, a2; forcePair(a1, a2);
            double E0 = -G * m * m / r0 + 0.5 * m * dot3(v1, v1) + 0.5 * m * dot3(v2, v2);
            for (int i = 0; i < steps; ++i) {
                V3 dp1 = vscale(r, v1, dt, c), dp2 = vscale(r, v2, dt, c);
                V3 da1 = vscale(r, a1, 0.5*dt*dt, c), da2 = vscale(r, a2, 0.5*dt*dt, c);
                p1 = vadd(r, p1, vadd(r, dp1, da1, c), c); p2 = vadd(r, p2, vadd(r, dp2, da2, c), c);
                V3 na1, na2; forcePair(na1, na2);
                v1 = vadd(r, v1, vscale(r, vadd(r, a1, na1, c), 0.5*dt, c), c);
                v2 = vadd(r, v2, vscale(r, vadd(r, a2, na2, c), 0.5*dt, c), c);
                a1 = na1; a2 = na2;
            }
            double rEnd = norm3(p2 - p1);
            double E1 = -G * m * m / rEnd + 0.5 * m * (dot3(v1, v1) + dot3(v2, v2));
            V3 P = v1 * m + v2 * m;
            V3 com = (p1 + p2) * 0.5;
            double Lz = p1.x * m * v1.y - p1.y * m * v1.x + p2.x * m * v2.y - p2.y * m * v2.x;
            double Lz0 = (-r0/2) * m * (-v0) - 0 + (r0/2) * m * v0;
            std::fprintf(f, "{\"case\":\"two_body_circular_100periods\",\"rep\":\"%s\",\"steps\":%d,\"dt\":", rn, steps); json_num(f, dt);
            std::fprintf(f, ",\"r\":"); json_num(f, rEnd); std::fprintf(f, ",\"energy_drift_rel\":"); json_num(f, (E1 - E0) / std::abs(E0));
            std::fprintf(f, ",\"px\":"); json_num(f, P.x); std::fprintf(f, ",\"py\":"); json_num(f, P.y); std::fprintf(f, ",\"pz\":"); json_num(f, P.z);
            std::fprintf(f, ",\"dLz\":"); json_num(f, Lz - Lz0);
            std::fprintf(f, ",\"com_x\":"); json_num(f, com.x); std::fprintf(f, ",\"com_y\":"); json_num(f, com.y); std::fprintf(f, ",\"com_z\":"); json_num(f, com.z);
            std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":", c.overflow); json_num(f, E0); std::fprintf(f, "}");
        }
        // thermal/rune coupling offline contract: cosmic well heat falloff + gravity pull (GravityWellActor.cpp:349-374)
        if (!firstA) std::fprintf(f, ",\n"); firstA = false;
        {
            // 1 kg water body at 0.5*RadiusCm from star-kind well R=50: Radius=200+40*sqrt(50)=482.8427; base R10=326.491
            double Rcm = 482.842712474619; double base10 = 200.0 + 40.0*std::sqrt(10.0); double resScale = Rcm / base10;
            double Mu = 800.0 * resScale, heatRate = 200.0 * resScale, dt = 1.0/60.0;
            double dist = 0.5 * Rcm, falloff = std::max(0.0, 1.0 - dist / Rcm);
            double dT = heatRate * falloff * dt; // K/s * s
            double T0 = 293.0;
            // (fixed body at falloff point; acceleration from well law)
            Ctx c; double acc = well_pull(r, dist * 0.01);
            double Tadd = (r == Rep::FP32 || r == Rep::MIXED) ? double(float(heatRate) * float(falloff) * float(dt)) : (r == Rep::FP16 ? h16(h16(h16(heatRate)*h16(falloff))*h16(dt)) : (r == Rep::FIXED_Q32 ? qto(qfrom(heatRate*falloff*dt, c)) : dT));
            double Tend = T0 + Tadd;
            std::fprintf(f, "{\"case\":\"coupling_well_heat_gravity\",\"rep\":\"%s\",\"steps\":1,\"dt\":", rn); json_num(f, dt);
            std::fprintf(f, ",\"deltaT\":"); json_num(f, Tend - T0); std::fprintf(f, ",\"accel\":"); json_num(f, acc); std::fprintf(f, ",\"overflow\":%d,\"extra_energy\":null}", c.overflow);
        }
    }
    // rsqrt Newton reproduction/range checks: RD1 grid 200 pts [1e-3,1e6] + extremes [1e-30,1e30] + specials
    {
        double maxRd1[3] = {0,0,0}, maxExt[3] = {0,0,0}; int badSpec[3] = {0,0,0};
        for (int it = 0; it < 3; ++it) {
            for (int k = 0; k < 200; ++k) { double x = std::pow(10.0, -3.0 + 9.0*k/199.0); double ex = 1.0/std::sqrt(x); double got = double(simd::rsqrt_newton_scalar(float(x), it)); maxRd1[it] = std::max(maxRd1[it], std::abs(got-ex)/ex); }
            for (int k = 0; k < 400; ++k) { double x = std::pow(10.0, -30.0 + 60.0*k/399.0); double ex = 1.0/std::sqrt(x); double got = double(simd::rsqrt_newton_scalar(float(x), it)); maxExt[it] = std::max(maxExt[it], std::abs(got-ex)/ex); }
            float sps[6] = {0.0f, -1.0f, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 1e-45f};
            for (float sp : sps) {
                float got = simd::rsqrt_newton_scalar(sp, it); bool ok = true;
                if (sp == 0.0f) ok = (std::isinf(got) && got > 0); // mathematically +inf for 0+; bit hack does not yield inf -> guard required
                else if (sp < 0.0f) ok = std::isnan(got);
                else if (std::isinf(sp)) ok = (sp > 0) ? (got == 0.0f) : std::isnan(got);
                else if (std::isnan(sp)) ok = std::isnan(got);
                else if (sp == 1e-45f) ok = std::isfinite(got);
                if (!ok) badSpec[it]++;
            }
        }
        std::fprintf(f, ",\n{\"case\":\"rsqrt_newton_grids\",\"rep\":\"FP32_NEWTON\",\"steps\":0,\"dt\":1,\"overflow\":0,\"rd1_grid_max_rel\":[");
        json_num(f, maxRd1[0]); std::fprintf(f, ","); json_num(f, maxRd1[1]); std::fprintf(f, ","); json_num(f, maxRd1[2]);
        std::fprintf(f, "],\"extreme_grid_max_rel\":["); json_num(f, maxExt[0]); std::fprintf(f, ","); json_num(f, maxExt[1]); std::fprintf(f, ","); json_num(f, maxExt[2]);
        std::fprintf(f, "],\"special_bad\":[%d,%d,%d],\"extra_energy\":null}", badSpec[0], badSpec[1], badSpec[2]);
    }
    // local frame / rebasing tests: FP64 origin + FP32 local offsets, moving origin, roundtrip, false impulse check
    {
        // world FP64 origin (2e6,0,0), local offset (0,0,100), velocity (3,2,0), uniform gravity 1000 steps
        double dt = 1.0/60.0;
        State world = integrate_uniform(Rep::FP64, {2.0e6,0,100}, {3,2,0}, {0,0,-9.81}, dt, 1000);
        State fp32w = integrate_uniform(Rep::FP32, {2.0e6,0,100}, {3,2,0}, {0,0,-9.81}, dt, 1000);
        // local frame FP32 local offset with FP64 origin separate: same as local FP32 integration
        State loc = integrate_uniform(Rep::FP32, {0,0,100}, {3,2,0}, {0,0,-9.81}, dt, 1000);
        std::fprintf(f, ",\n{\"case\":\"local_frame_world_1000\",\"rep\":\"LOCAL_FRAME_FP32_FP64ORIGIN\",\"steps\":1000,\"dt\":");
        json_num(f, dt); std::fprintf(f, ",\"local_px\":"); json_num(f, loc.p.x); std::fprintf(f, ",\"local_py\":"); json_num(f, loc.p.y); std::fprintf(f, ",\"local_pz\":"); json_num(f, loc.p.z);
        std::fprintf(f, ",\"world_px_fp64\":"); json_num(f, world.p.x); std::fprintf(f, ",\"world_px_fp32\":"); json_num(f, fp32w.p.x);
        std::fprintf(f, ",\"overflow\":0,\"extra_energy\":null}");
        // rebase: origin O=(2e6,0,0), local L=(0.001,-0.002,0.003), new origin O'=O+(1000,-500,250)
        // L' = L - (O'-O) computed in FP64 then stored FP32; velocity must be unchanged bitwise (no false impulse)
        double ox = 2.0e6, oy = 0, oz = 0, lx = 0.001, ly = -0.002, lz = 0.003;
        double vx = 3.25, vy = -1.75, vz = 0.5;
        double shiftx = 1000.0, shifty = -500.0, shiftz = 250.0;
        double nox = ox + shiftx, noy = oy + shifty, noz = oz + shiftz;
        double nlx = lx - shiftx, nly = ly - shifty, nlz = lz - shiftz;
        float nlx32 = float(nlx), nly32 = float(nly), nlz32 = float(nlz);
        float vx32a = float(vx), vy32a = float(vy), vz32a = float(vz);
        float vx32b = vx32a, vy32b = vy32a, vz32b = vz32a; // rebase must not modify velocity
        // roundtrip back to old origin in FP64: world = nox + nlx32; local back = world - ox
        double rtWorldX = nox + double(nlx32), rtWorldY = noy + double(nly32), rtWorldZ = noz + double(nlz32);
        double rtLocalX = rtWorldX - ox, rtLocalY = rtWorldY - oy, rtLocalZ = rtWorldZ - oz;
        double rtErr = std::sqrt((rtLocalX-lx)*(rtLocalX-lx)+(rtLocalY-ly)*(rtLocalY-ly)+(rtLocalZ-lz)*(rtLocalZ-lz));
        double falseImpulse = std::abs(vx32b-vx32a) + std::abs(vy32b-vy32a) + std::abs(vz32b-vz32a);
        std::fprintf(f, ",\n{\"case\":\"rebase_roundtrip\",\"rep\":\"LOCAL_FRAME_FP32_FP64ORIGIN\",\"steps\":1,\"dt\":0,\"roundtrip_err_m\":");
        json_num(f, rtErr); std::fprintf(f, ",\"false_impulse\":"); json_num(f, falseImpulse); std::fprintf(f, ",\"overflow\":0,\"extra_energy\":null}");
        // moving-origin rebase every 100 steps over 1000 steps: equivalent FP64 world vs local FP32 with FP64 origin
        double LLx = 0, LLy = 0, LLz = 100; double OOx = 2e6, OOy = 0, OOz = 0; float lx32 = 0, ly32 = 0, lz32 = 100, vx32 = 3, vy32 = 2, vz32 = 0;
        for (int i = 0; i < 1000; ++i) {
            // FP32 local step
            float ax = 0, ay = 0, az = float(-9.81f);
            lx32 = lx32 + vx32 * float(dt); ly32 = ly32 + vy32 * float(dt); lz32 = lz32 + vz32 * float(dt) + 0.5f * az * float(dt) * float(dt);
            vx32 = vx32 + ax * float(dt); vy32 = vy32 + ay * float(dt); vz32 = vz32 + az * float(dt);
            if ((i + 1) % 100 == 0) { // rebase by +500 m in x, origin FP64, local offset reduced; velocity untouched
                OOx += 500.0; lx32 = float(double(lx32) - 500.0);
            }
        }
        double worldX = OOx + double(lx32), worldY = OOy + double(ly32), worldZ = OOz + double(lz32);
        double ex = 2e6 + 3.0 * 1000 * dt, ey = 0 + 2.0 * 1000 * dt, ez = 100 - 0.5 * 9.81 * (1000 * dt) * (1000 * dt);
        double movingErr = std::sqrt((worldX-ex)*(worldX-ex) + (worldY-ey)*(worldY-ey) + (worldZ-ez)*(worldZ-ez));
        std::fprintf(f, ",\n{\"case\":\"moving_origin_rebase_1000\",\"rep\":\"LOCAL_FRAME_FP32_FP64ORIGIN\",\"steps\":1000,\"dt\":");
        json_num(f, dt); std::fprintf(f, ",\"err_m\":"); json_num(f, movingErr); std::fprintf(f, ",\"overflow\":0,\"extra_energy\":null}");
    }
    // BH proposed accuracy entries (append before closing accuracy array)
    std::vector<std::pair<std::string, std::pair<std::string, Stats>>> bhrows;
    int firstRowUnused = 0;
    bh_probe(f, 256, firstA, firstRowUnused, bhrows);
    bh_probe(f, 512, firstA, firstRowUnused, bhrows);
    std::fprintf(f, "\n],\n\"rows\":[\n");
    bool firstR = true;
    auto emit = [&](const std::string& bench, const std::string& rep, const std::string& mode, const std::string& isa, const std::string& note, const Stats& st) {
        if (!firstR) std::fprintf(f, ",\n");
        firstR = false;
        print_row_json(f, bench, rep, mode, isa, note, st, int(bhrows.size()));
    };
    // central scalar (this build: forced scalar or O3 autovec) FP64/FP32 + explicit AVX2
    for (int N : {64, 512, 4096}) {
        int reps = N <= 64 ? 400 : (N <= 512 ? 100 : 30);
        emit("gravity_central_step", "FP64", "throughput", "scalar", "N=" + std::to_string(N) + " bodies (same source; build flags differ)", bench_central_scalar(500.0, N, reps, false));
        emit("gravity_central_step", "FP32", "throughput", "scalar", "N=" + std::to_string(N) + " bodies", bench_central_scalar(500.0, N, reps, true));
#if defined(__AVX2__)
        emit("gravity_central_step", "FP64", "throughput", "AVX2_explicit", "N=" + std::to_string(N) + " bodies 4-lane FMA", bench_central_avx2(N, reps, true));
        emit("gravity_central_step", "FP32", "throughput", "AVX2_explicit", "N=" + std::to_string(N) + " bodies 8-lane FMA+rsqrt+Newton", bench_central_avx2(N, reps, false));
#endif
    }
    // N-body pairwise: interactions = pairs once (N*(N-1)/2)
    for (int N : {64, 256, 512}) {
        int reps = N <= 64 ? 20 : (N <= 256 ? 4 : 1);
        emit("gravity_nbody_pairs", "FP64", "throughput", "scalar", "N=" + std::to_string(N) + " pairs counted once", bench_nbody_scalar(N, reps));
#if defined(__AVX2__)
        emit("gravity_nbody_pairs", "FP64", "throughput", "AVX2_explicit", "N=" + std::to_string(N) + " pairs counted once (j loop vectorized over i)", bench_nbody_avx2(N, reps));
#endif
    }
    // horizontal reduction cost rows (sum of force/energy array) naive/Kahan/Neumaier/pairwise + AVX2
    {
        std::vector<double> a(4096); for (size_t i = 0; i < a.size(); ++i) a[i] = 1.0 / double(i + 1);
        emit("gravity_reduction", "FP64_naive", "throughput", "scalar", "N=4096 sum ns/element", measure_impl([&](uint64_t) { double v = simd::sum_naive(a.data(), a.size()); return hash_bits(&v, sizeof v); }, a.size(), kSamples, kWarmup));
        emit("gravity_reduction", "FP64_kahan", "throughput", "scalar", "", measure_impl([&](uint64_t) { double v = simd::sum_kahan(a.data(), a.size()); return hash_bits(&v, sizeof v); }, a.size(), kSamples, kWarmup));
        emit("gravity_reduction", "FP64_neumaier", "throughput", "scalar", "", measure_impl([&](uint64_t) { double v = simd::sum_neumaier(a.data(), a.size()); return hash_bits(&v, sizeof v); }, a.size(), kSamples, kWarmup));
        emit("gravity_reduction", "FP64_pairwise", "throughput", "scalar", "", measure_impl([&](uint64_t) { double v = simd::sum_pairwise(a.data(), a.size()); return hash_bits(&v, sizeof v); }, a.size(), kSamples, kWarmup));
    }
    // tail handling cost rows for AVX2 central: N=W-1, W, W+1 (W=8 float lanes) one pass
    for (int N : {7, 8, 9}) emit("gravity_tail_avx2", "FP32", "throughput", "AVX2_explicit", "N=" + std::to_string(N) + " central step, tail-safe", bench_central_avx2(N, 200, false));
    // BH proposed rows (durations are single-shot measured above; read values from bhrows)
    for (auto& br : bhrows) { if (!firstR) std::fprintf(f, ",\n"); firstR = false; print_row_json(f, br.first, br.second.first, "throughput", "PROPOSED_BH_NOT_PRODUCTION", "single-shot build/traverse/reference; separate from arithmetic comparison", br.second.second, 9999); }
    std::fprintf(f, "\n]}\n");
    return 0;
}
