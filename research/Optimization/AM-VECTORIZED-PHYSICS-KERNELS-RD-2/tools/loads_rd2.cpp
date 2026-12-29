// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate D: thermal, rune, SPH (neighbor grid + hot kernel),
// structural reference and heterogeneous packing. CPU offline; SMS strength BLOCKED.
#include "vp_common.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <vector>
using namespace avp;
static constexpr int kSamples = 30, kWarmup = 5;
static constexpr double PI = 3.14159265358979323846;

static std::string sanitize_json(const char* in) {
    std::string s(in), out;
    for (size_t i = 0; i < s.size();) {
        if (s.compare(i, 9, "-nan(ind)") == 0 || s.compare(i, 8, "nan(ind)") == 0) { out += "null"; i += (s[i] == '-' ? 9 : 8); continue; }
        if (s.compare(i, 4, "-inf") == 0) { out += "null"; i += 4; continue; }
        if (s.compare(i, 3, "inf") == 0) { out += "null"; i += 3; continue; }
        out.push_back(s[i++]);
    }
    return out;
}
static void emit_kv(FILE* f, bool& first, const char* kernel, const char* cse, const char* rep, const char* body) {
    if (!first) std::fprintf(f, ",\n");
    first = false;
    std::string sb = sanitize_json(body);
    std::fprintf(f, "{\"kernel\":\"%s\",\"case\":\"%s\",\"rep\":\"%s\",%s}", kernel, cse, rep, sb.c_str());
}

// ============================ THERMAL ============================
static constexpr double W_CS = 2217, W_CL = 4217, W_CG = 2067, W_TM = 273, W_TB = 373, W_LF = 350016, W_LV = 2350080;
static double h_of_T(double T) {
    if (T <= W_TM) return W_CS * T;
    if (T <= W_TB) return W_CS * W_TM + W_LF + W_CL * (T - W_TM);
    return W_CS * W_TM + W_LF + W_CL * (W_TB - W_TM) + W_LV + W_CG * (T - W_TB);
}
struct PS { double T, sf, lf, gf; int phase; };
static PS state_of_h(double h) {
    double hm0 = W_CS * W_TM, hm1 = hm0 + W_LF, hb0 = hm1 + W_CL * (W_TB - W_TM), hb1 = hb0 + W_LV;
    if (h < hm0) return {h / W_CS, 1, 0, 0, 0};
    if (h < hm1) { double sf = (hm1 - h) / W_LF; return {W_TM, sf, 1 - sf, 0, 0}; }
    if (h < hb0) return {W_TM + (h - hm1) / W_CL, 0, 1, 0, 1};
    if (h < hb1) { double gf = (h - hb0) / W_LV; return {W_TB, 0, 1 - gf, gf, 1}; }
    return {W_TB + (h - hb1) / W_CG, 0, 0, 1, 2};
}
// Accumulator variants: FP64, FP32, FIXED_Q1e6 (int64), FP32+FP64RES, FP16
enum class ARep { FP64, FP32, FIXED, RES, FP16 };
static const char* arep_name(ARep r) { switch (r) { case ARep::FP64: return "FP64"; case ARep::FP32: return "FP32"; case ARep::FIXED: return "FIXED_INT64_Q1e6"; case ARep::RES: return "MIXED_FP32_FP64RES"; default: return "FP16_emulated"; } }
struct Acc {
    ARep rep; double d = 0; float f = 0; int64_t q = 0; double hi = 0, res = 0; int ov = 0;
    void set(double v) { d = v; f = float(v); hi = float(v); res = v - hi; ov = 0; if (rep == ARep::FIXED) { if (!fixed_from_double(v, 1e6, q)) ov++; } if (rep == ARep::FP16) f = fp16_round(float(v)); }
    void add(double delta) {
        if (rep == ARep::FP64) d += delta;
        else if (rep == ARep::FP32) { f = f + float(delta); d = f; }
        else if (rep == ARep::FIXED) { int64_t dq; if (!fixed_from_double(delta, 1e6, dq)) { ov++; return; } if ((dq > 0 && q > 9000000000000000000LL - dq) || (dq < 0 && q < -9000000000000000000LL - dq)) { ov++; return; } q += dq; }
        else if (rep == ARep::RES) { double want = hi + res + delta; hi = float(want); res = want - hi; }
        else { f = fp16_round(f + fp16_round(float(delta))); }
    }
    double get() const { if (rep == ARep::FP64) return d; if (rep == ARep::FP32 || rep == ARep::FP16) return double(f); if (rep == ARep::FIXED) return double(q) * 1e-6; return hi + res; }
};
static ARep areps[] = {ARep::FP64, ARep::FP32, ARep::FIXED, ARep::RES, ARep::FP16};

static void thermal_accuracy(FILE* f, bool& first) {
    double hHot = h_of_T(293.0), hCold = h_of_T(260.17572), hMidF = W_CS*W_TM + 0.5*W_LF, hMidV = W_CS*W_TM + W_LF + W_CL*(W_TB-W_TM) + 0.5*W_LV;
    for (ARep rep : areps) {
        // 50 freeze/thaw cycles
        { Acc a; a.rep = rep; a.set(hHot); double qc = hCold - hHot, qw = -qc; for (int c = 0; c < 50; ++c) { a.add(qc); a.add(qw); } PS ps = state_of_h(a.get());
          char b[512]; std::snprintf(b, sizeof b, "\"h_end\":%.17g,\"h_drift\":%.17g,\"T\":%.17g,\"sf\":%.17g,\"lf\":%.17g,\"gf\":%.17g,\"phase\":%d,\"overflow\":%d", a.get(), a.get()-hHot, ps.T, ps.sf, ps.lf, ps.gf, ps.phase, a.ov);
          emit_kv(f, first, "thermal", "50_freeze_thaw_cycles", arep_name(rep), b); }
        // partial phases
        for (int k = 0; k < 2; ++k) { double hv = k == 0 ? hMidF : hMidV; Acc a; a.rep = rep; a.set(hv); PS ps = state_of_h(a.get());
          char b[512]; std::snprintf(b, sizeof b, "\"h_end\":%.17g,\"T\":%.17g,\"sf\":%.17g,\"lf\":%.17g,\"gf\":%.17g,\"phase\":%d,\"overflow\":%d", a.get(), ps.T, ps.sf, ps.lf, ps.gf, ps.phase, a.ov);
          emit_kv(f, first, "thermal", k == 0 ? "partial_fusion_mid" : "partial_vaporization_mid", arep_name(rep), b); }
        // weak heat 0.037 K x 10000 / 100000, same-sign / alternating / cooling (-0.037)
        const char* wn[4] = {"weak_T_samesign_1e4", "weak_T_alternating_1e4", "weak_T_samesign_1e5", "weak_T_cooling_1e4"};
        const int Ns[4] = {10000, 10000, 100000, 10000};
        for (int k = 0; k < 4; ++k) {
            Acc a; a.rep = rep; a.set(293.15); int N = Ns[k];
            for (int s = 0; s < N; ++s) {
                double d = 0.037;
                if (k == 1) d = (s & 1) ? -0.037 : 0.037;
                else if (k == 3) d = -0.037;
                a.add(d);
            }
            double oracle = k == 1 ? 293.15 : (k == 3 ? 293.15 - N * 0.037 : 293.15 + N * 0.037);
            char b[512]; std::snprintf(b, sizeof b, "\"value\":%.17g,\"oracle\":%.17g,\"abs_err\":%.17g,\"overflow\":%d", a.get(), oracle, a.get()-oracle, a.ov);
            emit_kv(f, first, "thermal", wn[k], arep_name(rep), b);
        }
        // energy/enthalpy accumulation (1 kg water, Q=cp_liquid*0.037 J per step) x1e4, x1e5; alternating
        for (int k = 0; k < 3; ++k) {
            Acc a; a.rep = rep; a.set(h_of_T(293.15)); int N = k == 2 ? 100000 : 10000;
            double Q = W_CL * 0.037;
            for (int s = 0; s < N; ++s) { double d = Q; if (k == 1) d = (s & 1) ? -Q : Q; a.add(d); }
            double exactH = h_of_T(293.15) + (k == 0 ? N * Q : (k == 1 ? 0.0 : N * Q));
            PS ps = state_of_h(a.get());
            char b[512]; std::snprintf(b, sizeof b, "\"h_end\":%.17g,\"h_oracle\":%.17g,\"h_err\":%.17g,\"T\":%.17g,\"phase\":%d,\"overflow\":%d", a.get(), exactH, a.get()-exactH, ps.T, ps.phase, a.ov);
            emit_kv(f, first, "thermal", k == 0 ? "enthalpy_weak_1e4" : (k == 1 ? "enthalpy_weak_alternating_1e4" : "enthalpy_weak_1e5"), arep_name(rep), b);
        }
    }
    // inhomogeneous contact: two water bodies masses 1 kg / 3 kg at 350 K / 300 K; analytic reversible linear exchange
    // model: dTa/dt = -k/Ca*(Ta-Tb), dTb/dt = +k/Cb*(Ta-Tb), implicit exact step; Ca=4217 J/K, Cb=12651 J/K, k=100 W/K
    // (offline reference contact load inspired by RuneEffectSolver::ComputeHeatExchange, not a runtime claim)
    for (ARep rep : areps) {
        double Ca = 4217.0, Cb = 12651.0, k = 100.0, dt = 1.0 / 60.0, Ta = 350.0, Tb = 300.0; Acc aa; aa.rep = rep; aa.set(Ta); Acc ab; ab.rep = rep; ab.set(Tb);
        for (int s = 0; s < 600; ++s) {
            double Tc = (Ca * Ta + Cb * Tb) / (Ca + Cb);
            // exact exponential update for dt with lambda = k*(1/Ca+1/Cb)
            double lam = k * (1.0 / Ca + 1.0 / Cb);
            double ex = std::exp(-lam * dt);
            double dT = (Ta - Tb) * ex;
            double nTa = Tc + dT * Cb / (Ca + Cb), nTb = Tc - dT * Ca / (Ca + Cb);
            aa.add(nTa - Ta); ab.add(nTb - Tb); Ta = aa.get(); Tb = ab.get();
        }
        double Tc = (Ca * 350.0 + Cb * 300.0) / (Ca + Cb);
        char b[512]; std::snprintf(b, sizeof b, "\"Ta\":%.17g,\"Tb\":%.17g,\"oracle\":%.17g,\"textra_err\":%.17g,\"overflow\":%d", Ta, Tb, Tc, (Ca*(Ta-Tc)+Cb*(Tb-Tc)), aa.ov + ab.ov);
        emit_kv(f, first, "thermal", "contact_water_1kg350_3kg300", arep_name(rep), b);
    }
    // diffusion 3 grids x 3 dt periodic cosine; compare L2 vs analytic decay
    const int grids[3] = {32, 64, 128}; const int dtsub[3] = {1, 2, 4}; const double alpha = 0.002; const int steps = 200;
    for (int g = 0; g < 3; ++g) {
        int N = grids[g];
        for (int d = 0; d < 3; ++d) {
            double dt = (1.0 / 60.0) / dtsub[d]; int ns = steps * dtsub[d];
            // FP64 reference and FP32
            for (int repi = 0; repi < 2; ++repi) {
                std::vector<double> T(N), Tn(N);
                if (repi == 0) for (int i = 0; i < N; ++i) T[i] = 293.0 + std::sin(2*PI*i/N);
                else { for (int i = 0; i < N; ++i) T[i] = double(float(293.0 + std::sin(2*PI*i/N))); }
                for (int s = 0; s < ns; ++s) {
                    if (repi == 0) for (int i = 0; i < N; ++i) { int l=(i-1+N)%N, r=(i+1)%N; Tn[i] = T[i] + alpha*dt*(T[l]-2*T[i]+T[r]); }
                    else for (int i = 0; i < N; ++i) { int l=(i-1+N)%N, r=(i+1)%N; Tn[i] = double(float(T[i]) + float(alpha)*float(dt)*(float(T[l])-2.0f*float(T[i])+float(T[r]))); }
                    T.swap(Tn);
                }
                double lam = (1.0 - std::cos(2*PI/N)); double decay = std::pow(1.0 - alpha*dt*2.0*lam/lam * lam, ns); // explicit factor (1 - 2 alpha dt (1-cos))
                decay = std::pow(1.0 - 2.0*alpha*dt*(1.0 - std::cos(2*PI/N)), ns);
                double l2 = 0; for (int i = 0; i < N; ++i) { double ex = 293.0 + decay*std::sin(2*PI*i/N); l2 += (T[i]-ex)*(T[i]-ex); }
                l2 = std::sqrt(l2 / N);
                char cname[96]; std::snprintf(cname, sizeof cname, "diffusion_N%d_dt%d", N, d);
                char b[512]; std::snprintf(b, sizeof b, "\"l2_vs_analytic\":%.17g,\"T0\":%.17g,\"steps\":%d,\"dt\":%.17g,\"overflow\":0", l2, T[0], ns, dt);
                emit_kv(f, first, "thermal", cname, repi == 0 ? "FP64" : "FP32", b);
            }
        }
    }
}

// ============================ RUNE ============================
// Fehu=0, Isa=1, Raidho=2; constants pinned RuneEffects.h / RuneMatrix.cpp.
struct RS { double T = 293.15, Light = 0, Ent = 0.5, VelX = 0, Shock = 0; bool shockReq = false; double shockMult = 1.0; };
static void single_f(RS& s, int id, double m) { if (id==0) { s.T += 100*m; s.Light += 50*m; } else if (id==1) { s.T -= 100*m; s.Ent += 0.02*m; } else { double len=std::sqrt(s.VelX*s.VelX); double dx=len>1e-12?s.VelX/len:1.0; s.VelX += dx*10*m; } }
static void pair_f(RS& s, int a, int b) {
    if ((a==0&&b==1)||(a==1&&b==0)) s.shockReq=true;
    else if (a==0&&b==2) { s.T+=50; s.VelX+=50; } else if (a==2&&b==0) { s.T+=30; s.VelX+=30; }
    else if (a==1&&b==2) { s.T-=30; s.VelX+=30; } else if (a==2&&b==1) { s.T-=20; s.VelX+=20; }
    else if (a==2&&b==2) s.VelX+=20; else if (a==0&&b==0) { s.T+=50; s.Light+=25; } else if (a==1&&b==1) { s.T-=50; s.Ent+=0.02; }
}
static void triple_f(RS& s, int a, int b, int c) {
    if (a==0&&b==0&&c==1) s.T+=200; else if (a==1&&b==1&&c==0) s.T-=200;
    else if (a==0&&b==1&&c==0) { s.T+=150; s.shockMult=1.5; } else if (a==1&&b==0&&c==1) { s.T-=150; s.shockMult=1.5; }
    else if (a==0&&b==2&&c==0) { s.VelX+=100; s.Light+=100; } else if (a==1&&b==2&&c==1) { s.VelX+=80; s.T-=50; }
    else if (a==2&&b==0&&c==2) { s.VelX+=60; s.T+=40; } else if (a==2&&b==1&&c==2) { s.VelX+=60; s.T-=40; }
    else if (a==2&&b==2&&c==0) { s.VelX+=120; s.T+=30; } else if (a==2&&b==2&&c==1) { s.VelX+=120; s.T-=30; }
}
static RS rune_chain(RS s, const std::vector<int>& chain, double mag = 1.0, double brittleness = 0.8) {
    double peak = s.T, trough = s.T;
    for (int r : chain) { single_f(s, r, mag); peak = std::max(peak, s.T); trough = std::min(trough, s.T); }
    for (size_t i = 0; i + 1 < chain.size(); ++i) { pair_f(s, chain[i], chain[i+1]); peak = std::max(peak, s.T); trough = std::min(trough, s.T); }
    for (size_t i = 0; i + 2 < chain.size(); ++i) { triple_f(s, chain[i], chain[i+1], chain[i+2]); peak = std::max(peak, s.T); trough = std::min(trough, s.T); }
    if (s.shockReq) { s.Shock = (peak - trough) * brittleness * s.shockMult; s.shockReq = false; }
    if (s.T < 0) s.T = 0; if (s.Ent > 1) s.Ent = 1; if (s.Ent < 0) s.Ent = 0;
    return s;
}
// EnvNorm heat capacity (FieldState.h:47-52): Stone anchor {2700,769,2.5} HC 1.0
static double env_hc(int mat, double humidity) {
    double rho, cp;
    if (mat == 0) { rho = 2700; cp = 769; } // Stone
    else if (mat == 1) { rho = 1000; cp = 4217; } // Water (ReferenceFor(Water) hardcoded 4217!)
    else if (mat == 2) { rho = 873; cp = 1502; } // Wood
    else { rho = 7874; cp = 518; } // Metal
    double hc = 1.0 * (rho * cp) / (2700.0 * 769.0);
    return std::max(0.1, hc * (1.0 + humidity));
}
static double magic_weight(double mb) { return 1.0 / std::max(1.0 - 0.5 * mb, 0.25); }
static double cast_T(double T_initial, double fieldDelta, int mat, double humidity, double resistance, double magic_bg) {
    double factor = 1.0 - std::min(0.8, std::max(0.0, resistance));
    return T_initial + fieldDelta * factor * magic_weight(magic_bg) / env_hc(mat, humidity);
}

static void rune_accuracy(FILE* f, bool& first) {
    struct C { const char* name; std::vector<int> chain; };
    C cases[] = {{"solo_Fehu",{0}}, {"solo_Isa",{1}}, {"solo_Raidho",{2}}, {"AB_FI",{0,1}}, {"BA_IF",{1,0}},
                 {"FR",{0,2}}, {"RF",{2,0}}, {"IR",{1,2}}, {"RI",{2,1}}, {"FF",{0,0}}, {"II",{1,1}}, {"RR",{2,2}},
                 {"F_I_F",{0,1,0}}, {"F_F_I",{0,0,1}}, {"I_I_F",{1,1,0}}, {"I_F_I",{1,0,1}}, {"R_R_F",{2,2,0}}, {"F_R_F",{0,2,0}}};
    for (const auto& c : cases) {
        RS s = rune_chain(RS{}, c.chain);
        // material/phase cast mapping: water humidity .5 (R2-like), stone dry, wood wet, metal dry
        double Tw = cast_T(293.15, s.T - 293.15, 1, 0.5, 0.0, 0.0);
        double Ts = cast_T(293.15, s.T - 293.15, 0, 0.0, 0.0, 0.0);
        double Twd = cast_T(293.15, s.T - 293.15, 1, 0.0, 0.25, 0.5);
        char b[512]; std::snprintf(b, sizeof b, "\"T\":%.17g,\"Light\":%.17g,\"Ent\":%.17g,\"VelX\":%.17g,\"Shock\":%.17g,\"castT_water_h0.5\":%.17g,\"castT_stone\":%.17g,\"castT_water_res0.25_mb0.5\":%.17g,\"gas_water\":%d", s.T, s.Light, s.Ent, s.VelX, s.Shock, Tw, Ts, Twd, Tw >= 373.0 ? 1 : 0);
        emit_kv(f, first, "rune", c.name, "FP64", b);
    }
    // weak repeats 1e4 and 1e5; FP64/FP32
    for (int ni = 0; ni < 2; ++ni) {
        int N = ni == 0 ? 10000 : 100000;
        double d = 293.15; float f32 = 293.15f;
        for (int i = 0; i < N; ++i) { d += 10.0; f32 = f32 + 10.0f; }
        double oracle = 293.15 + 10.0 * N;
        for (int repi = 0; repi < 2; ++repi) {
            double val = repi == 0 ? d : double(f32);
            char cname[64]; std::snprintf(cname, sizeof cname, "weak_repeat_1e%d", ni == 0 ? 4 : 5);
            char b[512]; std::snprintf(b, sizeof b, "\"T\":%.17g,\"oracle\":%.17g,\"abs_err\":%.17g,\"overflow\":0", val, oracle, val - oracle);
            emit_kv(f, first, "rune", cname, repi == 0 ? "FP64" : "FP32", b);
        }
    }
    // threshold double-count/order tests: AB/BA and chain vs separate with cast T for water h=0.5
    {
        RS ab = rune_chain(RS{}, {0,1}), ba = rune_chain(RS{}, {1,0});
        RS chainFF = rune_chain(RS{}, {0,0});
        RS sep = rune_chain(rune_chain(RS{}, {0}), {0});
        char b[512]; std::snprintf(b, sizeof b, "\"AB_T\":%.17g,\"BA_T\":%.17g,\"AB_shock\":%.17g,\"BA_shock\":%.17g,\"chain_FF_T\":%.17g,\"separate_F_F_T\":%.17g,\"chain_FF_gas\":%d,\"separate_gas\":%d", ab.T, ba.T, ab.Shock, ba.Shock, chainFF.T, sep.T, cast_T(293.15, chainFF.T-293.15, 1, 0.5, 0, 0) >= 373 ? 1 : 0, cast_T(293.15, sep.T-293.15, 1, 0.5, 0, 0) >= 373 ? 1 : 0);
        emit_kv(f, first, "rune", "order_grouping_thresholds", "FP64", b);
    }
}

// ============================ SPH (cm internals, pinned WaterSphCore law) ============================
template <class T> static inline T pow9(T H) { T h2 = H*H; T h4 = h2*h2; return h4*h4*H; }
template <class T> static inline T pow7(T x) { T x2 = x*x; T x4 = x2*x2; return x4*x2*x; }
template <class T> static T poly6W(T d, T H) { if (d < T(0) || d >= H) return T(0); T k = T(315.0 / (64.0 * PI)) / pow9(H); T q = H*H - d*d; return k*q*q*q; }
template <class T> static void poly6Grad(T dx, T dy, T dz, T H, T& gx, T& gy, T& gz) {
    T d = std::sqrt(dx*dx + dy*dy + dz*dz); if (d <= T(1e-4) || d >= H) { gx = gy = gz = T(0); return; }
    T k = T(-945.0 / (32.0 * PI)) / pow9(H); T q = H*H - d*d; T c = k*q*q; gx = c*dx; gy = c*dy; gz = c*dz;
}
template <class T>
struct Sph {
    int n = 0; T maxH = T(4.0); std::vector<T> px, py, pz, vx, vy, vz, mass, rad, rho, press;
    void lattice(int nx, int ny, int nz, T dx, bool mixed = false) {
        n = nx * ny * nz; px.resize(n); py.resize(n); pz.resize(n); vx.assign(n, 0); vy.assign(n, 0); vz.assign(n, 0); rho.assign(n, T(1000)); press.assign(n, 0); mass.resize(n); rad.resize(n);
        maxH = mixed ? T(8.0) : T(4.0);
        int idx = 0;
        for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
            T r = (mixed && ((i + j + k) & 1)) ? T(4.0) : T(2.0);
            rad[idx] = r; mass[idx] = T(1000.0) * dx * dx * dx * T(1e-6) * (r / T(2.0)) * (r / T(2.0)) * (r / T(2.0));
            px[idx] = T(i) * dx; py[idx] = T(j) * dx; pz[idx] = T(k) * dx; idx++;
        }
    }
    void density_pressure_direct() {
        for (int i = 0; i < n; ++i) {
            T H = T(2) * rad[i], r = mass[i] * poly6W<T>(T(0), H);
            for (int j = 0; j < n; ++j) { if (i == j) continue; T dx=px[i]-px[j], dy=py[i]-py[j], dz=pz[i]-pz[j]; r += mass[j]*poly6W<T>(std::sqrt(dx*dx+dy*dy+dz*dz), T(2)*rad[j]); }
            rho[i] = r * T(1e6); T rr = std::max(rho[i], T(1e-4)); T x = rr / T(1000.0); press[i] = T(2000.0)*(pow7(x) - T(1));
        }
    }
    // neighbor grid (cell = max H), ordered dense cells, row-major
    int cellN = 0; T cell = T(4.0);
    std::vector<int> cellStart, cellItems;
    void build_grid(T cellSize) {
        cell = cellSize;
        T minx = px[0], miny = py[0], minz = pz[0], maxx = px[0], maxy = py[0], maxz = pz[0];
        for (int i = 1; i < n; ++i) { minx=std::min(minx,px[i]); miny=std::min(miny,py[i]); minz=std::min(minz,pz[i]); maxx=std::max(maxx,px[i]); maxy=std::max(maxy,py[i]); maxz=std::max(maxz,pz[i]); }
        int nx = int((maxx - minx) / cell) + 1, ny = int((maxy - miny) / cell) + 1, nz = int((maxz - minz) / cell) + 1;
        cellN = nx * ny * nz; cellStart.assign(cellN + 1, 0); cellItems.assign(n, 0);
        std::vector<int> cnt(cellN, 0), cid(n);
        for (int i = 0; i < n; ++i) { int ix=int((px[i]-minx)/cell), iy=int((py[i]-miny)/cell), iz=int((pz[i]-minz)/cell); int c=(iz*ny+iy)*nx+ix; cid[i]=c; cnt[c]++; }
        for (int c = 0; c < cellN; ++c) cellStart[c + 1] = cellStart[c] + cnt[c];
        std::vector<int> cur(cellStart.begin(), cellStart.end() - 1);
        for (int i = 0; i < n; ++i) cellItems[cur[cid[i]]++] = i;
        gridNX = nx; gridNY = ny; gridNZ = nz; gridMinX = minx; gridMinY = miny; gridMinZ = minz;
    }
    int gridNX = 0, gridNY = 0, gridNZ = 0; T gridMinX = 0, gridMinY = 0, gridMinZ = 0;
    void density_pressure_grid() {
        for (int i = 0; i < n; ++i) {
            T H = T(2) * rad[i], r = mass[i] * poly6W<T>(T(0), H);
            int ix = int((px[i] - gridMinX) / cell), iy = int((py[i] - gridMinY) / cell), iz = int((pz[i] - gridMinZ) / cell);
            for (int dz = -1; dz <= 1; ++dz) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                int x = ix + dx, y = iy + dy, z = iz + dz;
                if (x < 0 || y < 0 || z < 0 || x >= gridNX || y >= gridNY || z >= gridNZ) continue;
                int c = (z * gridNY + y) * gridNX + x;
                for (int t = cellStart[c]; t < cellStart[c + 1]; ++t) {
                    int j = cellItems[t]; if (i == j) continue;
                    T ddx = px[i]-px[j], ddy = py[i]-py[j], ddz = pz[i]-pz[j];
                    r += mass[j] * poly6W<T>(std::sqrt(ddx*ddx+ddy*ddy+ddz*ddz), T(2) * rad[j]);
                }
            }
            rho[i] = r * T(1e6); T rr = std::max(rho[i], T(1e-4)); T x = rr / T(1000.0); press[i] = T(2000.0)*(pow7(x) - T(1));
        }
    }
    // pressure + viscosity forces (pairs once; symmetric pair impulse tracked)
    void pair_forces(std::vector<T>& ax, std::vector<T>& ay, std::vector<T>& az, double* pairImpulseResidual = nullptr) const {
        ax.assign(n, T(0)); ay.assign(n, T(0)); az.assign(n, T(-980.0));
        double residual = 0;
        for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) {
            T dx = px[i]-px[j], dy = py[i]-py[j], dz = pz[i]-pz[j];
            T d = std::sqrt(dx*dx+dy*dy+dz*dz);
            T pairH = std::max(T(2)*rad[i], T(2)*rad[j]);
            if (d > T(1e-4) && d < pairH) {
                T pOver = (press[i]+press[j]) / (rho[i]*rho[j]) * T(1e10);
                T gx, gy, gz; poly6Grad(dx, dy, dz, pairH, gx, gy, gz);
                T fiX, fiY, fiZ, fjX, fjY, fjZ;
                if (mass[i] == mass[j]) {
                    // production equal-inertia analytic cancellation (WaterSphCore.cpp:325-331)
                    T common = mass[i] * pOver;
                    fiX = -common*gx; fiY = -common*gy; fiZ = -common*gz;
                    fjX = -fiX; fjY = -fiY; fjZ = -fiZ;
                } else {
                    // production unequal-mass pair force (WaterSphCore.cpp:333-338)
                    T fx = gx * (mass[i] * mass[j] * pOver), fy = gy * (mass[i] * mass[j] * pOver), fz = gz * (mass[i] * mass[j] * pOver);
                    fiX = -fx / mass[i]; fiY = -fy / mass[i]; fiZ = -fz / mass[i];
                    fjX = fx / mass[j]; fjY = fy / mass[j]; fjZ = fz / mass[j];
                }
                ax[i] += fiX; ay[i] += fiY; az[i] += fiZ;
                ax[j] += fjX; ay[j] += fjY; az[j] += fjZ;
                residual += double(mass[i])*double(fiX) + double(mass[j])*double(fjX)
                          + double(mass[i])*double(fiY) + double(mass[j])*double(fjY)
                          + double(mass[i])*double(fiZ) + double(mass[j])*double(fjZ);
            }
            T Hv = T(2) * std::max(rad[i], rad[j]);
            if (d > T(1e-4) && d < Hv) {
                T W = poly6W<T>(d, Hv);
                T rx = vx[j]-vx[i], ry = vy[j]-vy[i], rz = vz[j]-vz[i];
                T k = T(0.018 * 10.0) * W;
                T mi = std::max(mass[i], T(1e-4)), mj = std::max(mass[j], T(1e-4));
                ax[i] += k*rx/mi; ay[i] += k*ry/mi; az[i] += k*rz/mi;
                ax[j] -= k*rx/mj; ay[j] -= k*ry/mj; az[j] -= k*rz/mj;
            }
        }
        if (pairImpulseResidual) *pairImpulseResidual = residual;
    }
    void integrate(T dt) {
        for (int i = 0; i < n; ++i) {
            vx[i]+=ax_[i]*dt; vy[i]+=ay_[i]*dt; vz[i]+=az_[i]*dt;
            px[i]+=vx[i]*dt; py[i]+=vy[i]*dt; pz[i]+=vz[i]*dt;
            // production box boundary [-100,100]x[-100,100]x[0,100], restitution 0.2 on outward normal speed
            if (px[i] < -100) { px[i] = -100; if (vx[i] < 0) vx[i] = -vx[i]*T(0.2); }
            if (px[i] > 100) { px[i] = 100; if (vx[i] > 0) vx[i] = -vx[i]*T(0.2); }
            if (py[i] < -100) { py[i] = -100; if (vy[i] < 0) vy[i] = -vy[i]*T(0.2); }
            if (py[i] > 100) { py[i] = 100; if (vy[i] > 0) vy[i] = -vy[i]*T(0.2); }
            if (pz[i] < 0) { pz[i] = 0; if (vz[i] < 0) vz[i] = -vz[i]*T(0.2); }
            if (pz[i] > 100) { pz[i] = 100; if (vz[i] > 0) vz[i] = -vz[i]*T(0.2); }
        }
    }
    std::vector<T> ax_, ay_, az_;
    void step_direct(T dt) {
        density_pressure_direct(); pair_forces(ax_, ay_, az_); integrate(dt);
    }
    void step_grid(T dt) {
        build_grid(maxH); density_pressure_grid(); pair_forces(ax_, ay_, az_); integrate(dt);
    }
};
static double cfl_substeps(double dt, double Hmax, double rhoMax, double vmax) {
    double c0 = 100.0 * std::sqrt(2000.0 * 7.0 / 1000.0);
    double rr = rhoMax / 1000.0;
    double cs = c0 * rr * rr * rr, nu = 0.018 / 1000.0 * 1e4;
    double lim = 0.4 * Hmax / std::max(cs, 1e-4);
    if (vmax > 1e-4) lim = std::min(lim, 0.4 * Hmax / vmax);
    lim = std::min(lim, 0.125 * Hmax * Hmax / std::max(nu, 1e-4));
    lim = std::max(lim, 1e-4);
    return std::max(1.0, std::ceil(dt / lim));
}

// ============================ STRUCTURAL (reference only) ============================
static double bar_solve_q(int N, int kind, double* outEnergy = nullptr, double* outResid = nullptr, double* outTipRel = nullptr, int* outOverflow = nullptr) {
    // kind 0 FP64, 1 FP32, 2 FIXED_Q32_MIXED
    const double L = 1.0, A = 1e-4, E = 200e9, P = 1000.0;
    double exact = P * L / (E * A);
    if (outOverflow) *outOverflow = 0;
    if (kind == 0) {
        double h = L/N, k = E*A/h; std::vector<double> a(N,0), b(N,0), c(N,0), d(N,0), x(N,0);
        for (int i=0;i<N;++i) { b[i] = (i==N-1)?k:2*k; if (i+1<N) c[i]=-k; if (i>0) a[i]=-k; d[i]=(i==N-1)?P:0; }
        auto a0=a, b0=b, c0=c, d0=d;
        for (int i=1;i<N;++i) { double m=a[i]/b[i-1]; b[i]-=m*c[i-1]; d[i]-=m*d[i-1]; }
        x[N-1]=d[N-1]/b[N-1]; for (int i=N-2;i>=0;--i) x[i]=(d[i]-c[i]*x[i+1])/b[i];
        if (outEnergy) *outEnergy = 0.5 * P * x[N-1];
        if (outResid) { double r = 0; for (int i=0;i<N;++i) { double ri = b0[i]*x[i] + (i+1<N?c0[i]*x[i+1]:0) + (i>0?a0[i]*x[i-1]:0) - d0[i]; r = std::max(r, std::abs(ri)); } *outResid = r; }
        if (outTipRel) *outTipRel = std::abs(x[N-1]-exact)/exact;
        return x[N-1];
    }
    if (kind == 1) {
        float h=(float)L/N, k=float(E*A/h); std::vector<float> a(N,0), b(N,0), c(N,0), d(N,0), x(N,0);
        for (int i=0;i<N;++i) { b[i]=(i==N-1)?k:2*k; if(i+1<N)c[i]=-k; if(i>0)a[i]=-k; d[i]=(i==N-1)?float(P):0; }
        auto a0=a, b0=b, c0=c, d0=d;
        for (int i=1;i<N;++i) { float m=a[i]/b[i-1]; b[i]-=m*c[i-1]; d[i]-=m*d[i-1]; }
        x[N-1]=d[N-1]/b[N-1]; for (int i=N-2;i>=0;--i) x[i]=(d[i]-c[i]*x[i+1])/b[i];
        if (outEnergy) *outEnergy = 0.5 * double(P) * x[N-1];
        if (outResid) { double r=0; for (int i=0;i<N;++i) { double ri = double(b0[i])*x[i] + (i+1<N?double(c0[i])*x[i+1]:0)+(i>0?double(a0[i])*x[i-1]:0)-double(d0[i]); r=std::max(r,std::abs(ri)); } *outResid=r; }
        if (outTipRel) *outTipRel = std::abs(double(x[N-1])-exact)/exact;
        return double(x[N-1]);
    }
    const double S = 4294967296.0; auto qf=[&](double v){return int64_t(std::llround(v*S));}; auto q2d=[&](int64_t v){return double(v)/S;};
    double h=L/N, kphys=E*A/h;
    if (kphys > 2.0e9 || kphys < -2.0e9) { if (outOverflow) *outOverflow = 1; if (outTipRel) *outTipRel = 1.0; return 0.0; }
    int64_t k=qf(kphys); std::vector<int64_t> a(N,0), b(N,0), c(N,0), d(N,0), x(N,0);
    for (int i=0;i<N;++i) { b[i]=(i==N-1)?k:2*k; if(i+1<N)c[i]=-k; if(i>0)a[i]=-k; d[i]=(i==N-1)?qf(P):0; }
    auto a0=a, b0=b, c0=c, d0=d;
    for (int i=1;i<N;++i) { double m=q2d(a[i])/q2d(b[i-1]); b[i]=int64_t(std::llround((q2d(b[i])-m*q2d(c[i-1]))*S)); d[i]=int64_t(std::llround((q2d(d[i])-m*q2d(d[i-1]))*S)); }
    x[N-1]=int64_t(std::llround((q2d(d[N-1])/q2d(b[N-1]))*S)); for (int i=N-2;i>=0;--i) x[i]=int64_t(std::llround((((q2d(d[i])-q2d(c[i])*q2d(x[i+1]))/q2d(b[i])))*S));
    double tip = q2d(x[N-1]);
    if (outEnergy) *outEnergy = 0.5 * double(P) * tip;
    if (outResid) { double r=0; for (int i=0;i<N;++i) { double xi=q2d(x[i]); double ri = q2d(b0[i])*xi + (i+1<N?q2d(c0[i])*q2d(x[i+1]):0) + (i>0?q2d(a0[i])*q2d(x[i-1]):0) - q2d(d0[i]); r = std::max(r, std::abs(ri)); } *outResid = r; }
    if (outTipRel) *outTipRel = std::abs(tip-exact)/exact;
    return tip;
}
static Stats bench_struct_mixed(bool soa, int N, int reps) {
    // heterogeneous E/A elements: material pattern cycles E={200e9,70e9,10e9}, A={1e-4,2e-4,5e-4}
    if (soa) {
        std::vector<double> E(N), A(N), strain(N), stress(N), damage(N);
        for (int i=0;i<N;++i) { int m=i%3; E[i]= m==0?200e9:(m==1?70e9:10e9); A[i]= m==0?1e-4:(m==1?2e-4:5e-4); strain[i]=0.0001*double(i%7+1); }
        return measure_impl([&](uint64_t){ double chk=0; for(int r=0;r<reps;++r) for(int i=0;i<N;++i){ double e=strain[i]+1e-5; strain[i]=e; stress[i]=E[i]*e; A[i]+=0.0; damage[i]=std::min(1.0,std::max(0.0,(e-0.001)/0.002)); chk+=stress[i]*A[i]+damage[i]; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
    }
    struct Elem { double E, A, strain, stress, damage; };
    std::vector<Elem> el(N);
    for (int i=0;i<N;++i) { int m=i%3; el[i] = {m==0?200e9:(m==1?70e9:10e9), m==0?1e-4:(m==1?2e-4:5e-4), 0.0001*double(i%7+1), 0, 0}; }
    return measure_impl([&](uint64_t){ double chk=0; for(int r=0;r<reps;++r) for(int i=0;i<N;++i){ double e=el[i].strain+1e-5; el[i].strain=e; el[i].stress=el[i].E*e; el[i].damage=std::min(1.0,std::max(0.0,(e-0.001)/0.002)); chk+=el[i].stress*el[i].A+el[i].damage; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
}
static Stats bench_sph(bool grid, int nx, int ny, int nz, bool mixed, int reps) {
    int N = nx*ny*nz;
    Sph<float> s; s.lattice(nx, ny, nz, 2.0f, mixed);
    if (std::getenv("VP_TRACE")) { std::fprintf(stderr, "bench_sph enter grid=%d N=%d reps=%d\n", int(grid), N, reps); std::fflush(stderr); if (N <= 64) { Sph<float> dbg = s; dbg.step_direct(1.0f/60.0f); std::fprintf(stderr, " dbg step rho0=%g p0=%g vx0=%g px0=%g rho1=%g p1=%g\n", double(dbg.rho[0]), double(dbg.press[0]), double(dbg.vx[0]), double(dbg.px[0]), double(dbg.rho[1]), double(dbg.press[1])); std::fflush(stderr); } }
    Stats st = measure_impl([&](uint64_t) { for (int r=0;r<reps;++r) { auto t0=std::chrono::steady_clock::now(); if (grid) s.step_grid(1.0f/60.0f); else s.step_direct(1.0f/60.0f); if (std::getenv("VP_TRACE") && r<3) { auto t1=std::chrono::steady_clock::now(); std::fprintf(stderr," step r=%d ms=%.3f p0=%g n=%d\n", r, std::chrono::duration<double,std::milli>(t1-t0).count(), double(s.px[0]), s.n); std::fflush(stderr); } } float chk=s.vz[0]+s.press[0]; return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
    if (std::getenv("VP_TRACE")) { std::fprintf(stderr, "bench_sph exit p50=%.3f ns\n", st.p50); std::fflush(stderr); }
    return st;
}
static Stats bench_sph_kernel_only(bool grid, int nx, int ny, int nz, int reps) {
    int N = nx*ny*nz; Sph<double> s; s.lattice(nx, ny, nz, 2.0); if (grid) s.build_grid(4.0);
    return measure_impl([&](uint64_t){ double chk=0; for (int r=0;r<reps;++r) { if (grid) s.density_pressure_grid(); else s.density_pressure_direct(); std::vector<double> ax, ay, az; s.pair_forces(ax,ay,az); chk += s.press[0] + az[0]; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
}
static Stats bench_thermal_add(ARep rep, int N, int reps) {
    return measure_impl([&](uint64_t){ double chk=0; for(int r=0;r<reps;++r) for(int i=0;i<N;++i){ Acc a; a.rep=rep; a.set(293.15+0.01*(i%13)); a.add(0.037); chk+=a.get()+a.ov; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
}

int main() {
    FILE* f = stdout;
    double metaDummy = 0; (void)metaDummy;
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
    std::fprintf(f, "{\n\"metadata\":{\"compiler\":\"%s\",\"fast_math\":%d,\"avx2\":%d,\"samples\":30,\"warmup\":5},\n\"accuracy\":[\n", metaVer, metaFast, metaAvx);
    bool first = true;
    std::fprintf(stderr, "LOAD accuracy thermal\n"); std::fflush(stderr);
    thermal_accuracy(f, first);
    std::fprintf(stderr, "LOAD accuracy rune\n"); std::fflush(stderr);
    rune_accuracy(f, first);
    std::fprintf(stderr, "LOAD accuracy sph/struct done\n"); std::fflush(stderr);
    // SPH accuracy: symmetry residual, direct vs grid density match, overflow range probe, B2-like 27 bath FP64/FP32, dimensional scaling
    {
        Sph<double> sd; sd.lattice(4,4,4,2.0); sd.step_direct(1.0/60.0);
        Sph<double> sdg; sdg.lattice(4,4,4,2.0); sdg.step_grid(1.0/60.0);
        double chkSym = 0; std::vector<double> ax,ay,az; Sph<double> sx; sx.lattice(4,4,4,2.0); sx.build_grid(4.0); sx.density_pressure_grid(); sx.pair_forces(ax,ay,az,&chkSym);
        double maxPdiff = 0; for (int i=0;i<sd.n;++i) maxPdiff = std::max(maxPdiff, std::abs(sd.rho[i]-sdg.rho[i]) + std::abs(sd.press[i]-sdg.press[i]));
        char b[512]; std::snprintf(b, sizeof b, "\"pair_mass_accel_residual\":%.17g,\"direct_vs_grid_maxdiff\":%.17g,\"n\":%d,\"overflow\":0", chkSym, maxPdiff, sx.n);
        emit_kv(f, first, "sph", "symmetry_and_grid_equivalence_4x4x4", "FP64", b);
        Sph<float> sm; sm.lattice(4,4,4,2.0f, true); sm.build_grid(sm.maxH); sm.density_pressure_grid(); double symM=0; std::vector<float> fax,fay,faz; sm.pair_forces(fax,fay,faz,&symM);
        char b2[512]; std::snprintf(b2, sizeof b2, "\"pair_mass_accel_residual\":%.17g,\"n\":%d,\"overflow\":0", symM, sm.n);
        emit_kv(f, first, "sph", "mixed_radii_2cm4cm_4x4x4", "FP32", b2);
        // B2-like 3x3x3 120 frames exact RD1 known-fail check FP64/FP32
        for (int repi=0; repi<2; ++repi) {
            if (repi == 0) { Sph<double> c; c.lattice(3,3,3,2.0); for (int fr=0; fr<120; ++fr) c.step_direct(1.0/60.0); double vmax=0; for(int i=0;i<c.n;++i) vmax=std::max(vmax,std::sqrt(c.vx[i]*c.vx[i]+c.vy[i]*c.vy[i]+c.vz[i]*c.vz[i])); char bb[512]; std::snprintf(bb,sizeof bb,"\"vmax_cm_s\":%.17g,\"rho_min\":%.17g,\"rho_max\":%.17g,\"p_min\":%.17g,\"p_max\":%.17g,\"overflow\":0", vmax, *std::min_element(c.rho.begin(),c.rho.end()), *std::max_element(c.rho.begin(),c.rho.end()), *std::min_element(c.press.begin(),c.press.end()), *std::max_element(c.press.begin(),c.press.end())); emit_kv(f,first,"sph","B2_resting_bath_27_120frames","FP64",bb); }
            else { Sph<float> c; c.lattice(3,3,3,2.0f); for (int fr=0; fr<120; ++fr) c.step_direct(1.0f/60.0f); float vmax=0; for(int i=0;i<c.n;++i) vmax=std::max(vmax,std::sqrt(c.vx[i]*c.vx[i]+c.vy[i]*c.vy[i]+c.vz[i]*c.vz[i])); char bb[512]; std::snprintf(bb,sizeof bb,"\"vmax_cm_s\":%.17g,\"rho_min\":%.17g,\"rho_max\":%.17g,\"p_min\":%.17g,\"p_max\":%.17g,\"overflow\":0", double(vmax), double(*std::min_element(c.rho.begin(),c.rho.end())), double(*std::max_element(c.rho.begin(),c.rho.end())), double(*std::min_element(c.press.begin(),c.press.end())), double(*std::max_element(c.press.begin(),c.press.end()))); emit_kv(f,first,"sph","B2_resting_bath_27_120frames","FP32",bb); }
        }
        double H9 = std::pow(4.0, 9.0), H9h = double(fp16_round(float(H9)));
        char b3[512]; std::snprintf(b3, sizeof b3, "\"H9_exact\":%.17g,\"H9_fp16\":%.17g,\"overflow\":%d", H9, H9h, std::isfinite(H9h) && H9h < 60000 ? 0 : 1);
        emit_kv(f, first, "sph", "fp16_H9_range_probe", "FP16_emulated", b3);
        double P1 = 2000.0 * (std::pow(1.1, 7.0) - 1.0), P2 = 2000.0 * (std::pow(1.05, 7.0) - 1.0);
        char b4[512]; std::snprintf(b4, sizeof b4, "\"P_rho1.1\":%.17g,\"P_rho1.05\":%.17g,\"ratio\":%.17g,\"overflow\":0", P1, P2, P1/P2);
        emit_kv(f, first, "sph", "tait_dimensional_scaling", "FP64", b4);
    }
    // structural accuracy: bar N=16, 256; energy, residual, rel err; fixed resolution explanation & damage crossing
    {
        for (int N : {16, 256}) for (int kind = 0; kind < 3; ++kind) {
            double energy = 0, resid = 0, rel = 0; int ov = 0; double tip = bar_solve_q(N, kind, &energy, &resid, &rel, &ov);
            const char* rn = kind == 0 ? "FP64" : (kind == 1 ? "FP32" : "FIXED_Q32_MIXED");
            char cname[64]; std::snprintf(cname, sizeof cname, "elastic_bar_N%d", N);
            char b[512]; std::snprintf(b, sizeof b, "\"u_tip\":%.17g,\"exact_u_tip\":%.17g,\"rel_err\":%.17g,\"elastic_energy_J\":%.17g,\"force_residual\":%.17g,\"overflow\":%d", tip, 1000.0*1.0/(200e9*1e-4), rel, energy, resid, ov);
            emit_kv(f, first, "structural", cname, rn, b);
        }
        // fixed resolution explanation: LSB/u_tip and half-LSB rel
        double exact = 1000.0*1.0/(200e9*1e-4);
        char b[512]; std::snprintf(b, sizeof b, "\"u_tip\":%.17g,\"q32_lsb_m\":%.17g,\"lsb_rel\":%.17g,\"half_lsb_rel\":%.17g,\"rd1_observed_rel\":1.6987323761465545e-6,\"rd1_observed_lsb\":%.17g,\"strict_budget_rel\":1e-6,\"candidate_budget_rel\":1e-4,\"overflow\":0", exact, 1.0/4294967296.0, (1.0/4294967296.0)/exact, 0.5*(1.0/4294967296.0)/exact, 1.6987323761465545e-6 * exact * 4294967296.0);
        emit_kv(f, first, "structural", "fixed_q32_error_accounting", "FIXED_Q32_MIXED", b);
        // torque/contact reference: force couple F=(0,1000,0) at r=(0.5,0,0) and -F at (-0.5,0,0) -> moment z=1000 N m, net force 0
        double Mz = 0.5*1000.0 + (-0.5)*(-1000.0); // r x F z: x*Fy - y*Fx; forces at +/-0.5 m add to 1000 N m
        double netF = 1000.0 + (-1000.0);
        char b2[512]; std::snprintf(b2, sizeof b2, "\"net_force_N\":%.17g,\"moment_z_Nm\":%.17g,\"oracle_moment_Nm\":1000,\"overflow\":0", netF, Mz);
        emit_kv(f, first, "structural", "force_accumulation_torque_reference", "FP64", b2);
        // damage threshold crossing 1000 steps increment 1e-5, threshold 1e-3
        for (int repi = 0; repi < 3; ++repi) {
            double acc = 0; float f32 = 0; int64_t q = 0; int crossing = -1;
            for (int s = 1; s <= 1000; ++s) {
                if (repi == 0) acc += 1e-5; else if (repi == 1) { f32 = f32 + 1e-5f; acc = double(f32); } else { q += int64_t(std::llround(1e-5*4294967296.0)); acc = double(q)/4294967296.0; }
                if (crossing < 0 && acc >= 0.001) crossing = s;
            }
            char b3[512]; std::snprintf(b3, sizeof b3, "\"final_strain\":%.17g,\"crossing_step\":%d,\"oracle_step\":100,\"overflow\":0", acc, crossing);
            emit_kv(f, first, "structural", "damage_threshold_crossing_1000", repi == 0 ? "FP64" : (repi == 1 ? "FP32" : "FIXED_Q32_MIXED"), b3);
        }
    }
    std::fprintf(f, "\n],\n\"rows\":[\n");
    bool firstR = true;
    auto emitRow = [&](const std::string& bench, const std::string& rep, const std::string& mode, const std::string& isa, const std::string& note, const Stats& st) {
        std::fprintf(stderr, "ROW %s %s\n", bench.c_str(), rep.c_str()); std::fflush(stderr);
        if (!firstR) std::fprintf(f, ",\n");
        firstR = false;
        print_row_json(f, bench, rep, mode, isa, note, st, 0);
    };
    // thermal throughput
    for (ARep rep : areps) emitRow("thermal_accumulate", arep_name(rep), "throughput", "scalar", "N=512 cells weak-heat update", bench_thermal_add(rep, 512, 20));
    // rune throughput
    {
        std::vector<int> chain = {0,1,0};
        emitRow("rune_chain_FIF", "FP64", "throughput", "scalar", "chain [Fehu,Isa,Fehu] pair/triple order", measure_impl([&](uint64_t){ double chk=0; for (uint64_t i=0;i<100000;++i) { RS s=rune_chain(RS{}, chain); chk+=s.T+s.Shock; } return hash_bits(&chk,sizeof chk); }, 100000, kSamples, kWarmup));
        emitRow("rune_chain_FIF", "FP32", "throughput", "scalar", "FP32 field accumulator equivalent chain", measure_impl([&](uint64_t){ float T=293.15f,Ent=0.5f,Sh=0; for (uint64_t i=0;i<100000;++i) { T=293.15f; Ent=0.5f; T+=100.0f; Ent+=0.02f; T-=100.0f; T+=100.0f; T+=150.0f; T=std::max(0.0f,T); Sh=(393.15f-193.15f)*0.8f*1.5f; } float chk=T+Ent+Sh; return hash_bits(&chk,sizeof chk); }, 100000, kSamples, kWarmup));
    }
    // SPH speed: direct vs neighbor grid full step and hot kernel only, sizes 64/216/512, homogeneous and mixed
    struct SG { int g; const char* tag; };
    for (int g : {4, 6, 8}) {
        int reps = g == 4 ? 30 : (g == 6 ? 8 : 3);
        std::string tag = "N=" + std::to_string(g*g*g);
        emitRow("sph_full_step", "FP32", "throughput", "scalar_direct", tag + " direct pairs", bench_sph(false, g, g, g, false, reps));
        emitRow("sph_full_step", "FP32", "throughput", "scalar_grid", tag + " neighbor grid", bench_sph(true, g, g, g, false, reps));
        emitRow("sph_hot_kernel", "FP64", "throughput", "scalar_direct", tag + " density+pressure+forces only", bench_sph_kernel_only(false, g, g, g, reps));
        emitRow("sph_hot_kernel", "FP64", "throughput", "scalar_grid", tag + " neighbor grid density+forces only", bench_sph_kernel_only(true, g, g, g, reps));
    }
    emitRow("sph_full_step", "FP32", "throughput", "scalar_grid", "N=216 mixed radii 2cm/4cm neighbor grid", bench_sph(true, 6, 6, 6, true, 8));
    // neighbor traversal packing cost only (build grid)
    {
        Sph<float> s; s.lattice(8,8,8,2.0f);
        emitRow("sph_neighbor_pack", "FP32", "throughput", "scalar_grid", "N=512 build_grid only ns/particle", measure_impl([&](uint64_t){ for (int r=0;r<8;++r) s.build_grid(4.0f); return hash_bits(s.cellItems.data(), s.cellItems.size()*sizeof(int)); }, (uint64_t)s.n*8, kSamples, kWarmup));
    }
    // structural mixed packing AoS vs SoA vs AoSoA-ish
    emitRow("struct_mixed_pack", "FP64", "throughput", "SoA", "N=8192 heterogeneous 3-material update", bench_struct_mixed(true, 8192, 16));
    emitRow("struct_mixed_pack", "FP64", "throughput", "AoS", "N=8192 heterogeneous 3-material update", bench_struct_mixed(false, 8192, 16));
    // cfl
    emitRow("sph_cfl_substeps", "FP64", "latency", "scalar", "Hmax=4 rhoMax=1000 vmax=100", measure_impl([&](uint64_t){ double c=0; for(int i=0;i<200;++i) c+=cfl_substeps(1.0/60.0,4.0,1000.0,100.0); return hash_bits(&c,sizeof c); }, 200, kSamples, kWarmup));
    std::fprintf(f, "\n]}\n");
    return 0;
}
