// AM-ARITHMETIC-THROUGHPUT-RD-1: offline physical-kernel benchmarks (spec section 4).
// Transcribed offline from pinned baseline sources:
//  - thermal: approved Water properties (materials.csv logical row 3400) enthalpy method
//  - rune: RuneEffects.h constants + RuneMatrix.cpp chain/pair/triple order (Fehu/Isa/Raidho)
//  - SPH: WaterSphCore.cpp Poly6/Tait/pair pressure/viscosity/gravity/CFL (cm internals)
//  - structural: reference 1D elastic bar/damage only; SMS strength NOT_MODELED / BLOCKED.
#include "bench_common.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>
using namespace aatrd;
static constexpr int kSamples = 30;
static constexpr int kWarmup = 3;
static constexpr double PI = 3.14159265358979323846;

static uint64_t hash_bits(const void* p, size_t n) {
    const unsigned char* b = (const unsigned char*)p;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}
static void fnum(FILE* f, double x) {
    if (!std::isfinite(x)) std::fprintf(f, "null"); else std::fprintf(f, "%.17g", x);
}

// ============================ THERMAL ============================
static constexpr double W_RHO = 1000.0, W_CS = 2217.0, W_CL = 4217.0, W_CG = 2067.0;
static constexpr double W_TM = 273.0, W_TB = 373.0, W_LF = 350016.0, W_LV = 2350080.0;
static double h_of_T(double T) {
    if (T <= W_TM) return W_CS * T;
    if (T <= W_TB) return W_CS * W_TM + W_LF + W_CL * (T - W_TM);
    return W_CS * W_TM + W_LF + W_CL * (W_TB - W_TM) + W_LV + W_CG * (T - W_TB);
}
struct PhaseState { double T; double sf; double lf; double gf; int phase; }; // phase 0 Solid,1 Liquid,2 Gas
static PhaseState state_of_h(double h) {
    double hm0 = W_CS * W_TM, hm1 = hm0 + W_LF;
    double hb0 = hm1 + W_CL * (W_TB - W_TM), hb1 = hb0 + W_LV;
    if (h < hm0) return {h / W_CS, 1.0, 0.0, 0.0, 0};
    if (h < hm1) { double sf = (hm1 - h) / W_LF; return {W_TM, sf, 1.0 - sf, 0.0, 0}; }
    if (h < hb0) return {W_TM + (h - hm1) / W_CL, 0.0, 1.0, 0.0, 1};
    if (h < hb1) { double gf = (h - hb0) / W_LV; return {W_TB, 0.0, 1.0 - gf, gf, 1}; }
    return {W_TB + (h - hb1) / W_CG, 0.0, 0.0, 1.0, 2};
}

enum class TRep { FP64, FP32, FIXED_UJ, FP32_RES, FP16_KJ, INT32_MJ };
static const char* trep_name(TRep r) {
    switch (r) {
        case TRep::FP64: return "FP64";
        case TRep::FP32: return "FP32";
        case TRep::FIXED_UJ: return "FIXED_INT64_uJ";
        case TRep::FP32_RES: return "MIXED_FP32_FP64RES";
        case TRep::FP16_KJ: return "FP16_kJ_emulated";
        default: return "INT32_mJ";
    }
}
struct TAcc {
    TRep rep; double h = 0; float fh = 0; int64_t q = 0; double res = 0; int overflow = 0;
    // FP32_RES: hi float + residual double
    float hi = 0; double r = 0;
    void set(double hv) {
        h = hv; fh = float(hv); res = 0; overflow = 0;
        if (rep == TRep::FIXED_UJ) { int64_t x; if (!fixed_from_double(hv, 1e6, x)) overflow++; q = x; }
        else if (rep == TRep::INT32_MJ) { double s = hv * 1000.0; if (s > 2147483647.0 || s < -2147483648.0) { overflow++; q = 0; } else q = int64_t(std::llround(s)); }
        else if (rep == TRep::FP16_KJ) { fh = std::isfinite(hv) ? fp16_round(float(hv * 1e-3)) : hv; }
        else if (rep == TRep::FP32_RES) { hi = float(hv); r = hv - double(hi); }
    }
    void add(double d) {
        if (rep == TRep::FP64) h += d;
        else if (rep == TRep::FP32) { fh = fh + float(d); h = double(fh); }
        else if (rep == TRep::FIXED_UJ) { int64_t dq; if (!fixed_from_double(d, 1e6, dq)) { overflow++; return; } q += dq; }
        else if (rep == TRep::INT32_MJ) { double s = d * 1000.0; int64_t dq = (s > 2e9 || s < -2e9) ? 0 : int64_t(std::llround(s)); if (s > 2e9 || s < -2e9) overflow++; int64_t nq = q + dq; if (nq > 2147483647LL || nq < -2147483648LL) { overflow++; q = 0; } else q = nq; }
        else if (rep == TRep::FP32_RES) { double want = double(hi) + r + d; hi = float(want); r = want - double(hi); }
        else if (rep == TRep::FP16_KJ) { fh = fp16_round(fh + fp16_round(float(d * 1e-3))); }
    }
    double get() const {
        if (rep == TRep::FP64) return h;
        if (rep == TRep::FP32) return double(fh);
        if (rep == TRep::FIXED_UJ) return double(q) * 1e-6;
        if (rep == TRep::INT32_MJ) return double(q) * 1e-3;
        if (rep == TRep::FP32_RES) return double(hi) + r;
        return double(fh) * 1e3;
    }
};

static void thermal_accuracy(FILE* f, bool& first) {
    double hHot = h_of_T(293.0), hCold = h_of_T(260.17572);
    double hMidF = W_CS * W_TM + 0.5 * W_LF;
    double hMidV = W_CS * W_TM + W_LF + W_CL * (W_TB - W_TM) + 0.5 * W_LV;
    TRep reps[] = {TRep::FP64, TRep::FP32, TRep::FIXED_UJ, TRep::FP32_RES, TRep::FP16_KJ, TRep::INT32_MJ};
    for (TRep rep : reps) {
        // 50 freeze/thaw cycles
        TAcc acc; acc.rep = rep; acc.set(hHot);
        double qc = hCold - hHot, qw = hHot - hCold;
        for (int c = 0; c < 50; ++c) { acc.add(qc); acc.add(qw); }
        PhaseState ps = state_of_h(acc.get());
        if (!first) std::fprintf(f, ",\n"); first = false;
        std::fprintf(f, "{\"kernel\":\"thermal\",\"case\":\"50_freeze_thaw_cycles\",\"rep\":\"%s\",\"h_end\":", trep_name(rep));
        fnum(f, acc.get());
        std::fprintf(f, ",\"h_drift\": "); fnum(f, acc.get() - hHot);
        std::fprintf(f, ",\"T\":"); fnum(f, ps.T); std::fprintf(f, ",\"sf\":"); fnum(f, ps.sf); std::fprintf(f, ",\"lf\":"); fnum(f, ps.lf);
        std::fprintf(f, ",\"gf\":"); fnum(f, ps.gf); std::fprintf(f, ",\"phase\":%d,\"overflow\":%d}", ps.phase, acc.overflow);
        // partial fusion and vaporization
        for (int k = 0; k < 2; ++k) {
            double hv = k == 0 ? hMidF : hMidV;
            TAcc a2; a2.rep = rep; a2.set(hv);
            PhaseState p2 = state_of_h(a2.get());
            if (!first) std::fprintf(f, ",\n"); first = false;
            std::fprintf(f, "{\"kernel\":\"thermal\",\"case\":\"%s\",\"rep\":\"%s\",\"h_end\":", k == 0 ? "partial_fusion_h_mid" : "partial_vaporization_h_mid", trep_name(rep));
            fnum(f, a2.get());
            std::fprintf(f, ",\"T\":"); fnum(f, p2.T); std::fprintf(f, ",\"sf\":"); fnum(f, p2.sf); std::fprintf(f, ",\"lf\":"); fnum(f, p2.lf);
            std::fprintf(f, ",\"gf\":"); fnum(f, p2.gf); std::fprintf(f, ",\"phase\":%d,\"overflow\":%d}", p2.phase, a2.overflow);
        }
        // weak heat accumulation 0.037 K/step in temperature domain
        for (int k = 0; k < 2; ++k) {
            bool alternating = (k == 1);
            TAcc ta; ta.rep = rep; ta.set(293.15);
            // temperature scaled currency: for INT32_MJ the value is h*1000; we reuse TAcc scale by
            // decoding as h here, so use dedicated simple temp accumulator in K for consistent units:
            double tval = 293.15; float tf = float(tval); int64_t tq = 0; { double s = tval * 1e6; tq = int64_t(std::llround(s)); }
            double t_res_hi = float(tval), t_res = tval - double(float(tval));
            int ov = 0;
            const int N = 10000;
            for (int s = 0; s < N; ++s) {
                double d = (alternating && (s & 1)) ? -0.037 : 0.037;
                if (rep == TRep::FP64) tval += d;
                else if (rep == TRep::FP32) { tf = tf + float(d); tval = double(tf); }
                else if (rep == TRep::FIXED_UJ) { int64_t dq = int64_t(std::llround(d * 1e6)); tq += dq; tval = double(tq) * 1e-6; }
                else if (rep == TRep::FP32_RES) { double want = t_res_hi + t_res + d; t_res_hi = float(want); t_res = want - double(t_res_hi); tval = double(t_res_hi) + t_res; }
                else if (rep == TRep::FP16_KJ) { tf = fp16_round(tf + fp16_round(float(d))); tval = double(tf); }
                else { int64_t dq = int64_t(std::llround(d * 1e3)); tq += dq; if (tq > 2147483647LL || tq < -2147483648LL) { ov++; tq = 0; } tval = double(tq) * 1e-3; }
            }
            double oracle = 293.15 + (alternating ? 0.0 : 10000.0 * 0.037);
            if (!first) std::fprintf(f, ",\n"); first = false;
            std::fprintf(f, "{\"kernel\":\"thermal\",\"case\":\"weak_heat_%s_10000\",\"rep\":\"%s\",\"h_end\":", alternating ? "alternating_0.037K" : "samesign_0.037K", trep_name(rep));
            fnum(f, tval);
            std::fprintf(f, ",\"h_drift\":"); fnum(f, tval - oracle);
            std::fprintf(f, ",\"T\":"); fnum(f, tval); std::fprintf(f, ",\"sf\":null,\"lf\":null,\"gf\":null,\"phase\":-1,\"overflow\":%d}", ov);
        }
    }
}

static Stats bench_thermal_trig(TRep rep) {
    const int N = 512;
    std::vector<double> h(N);
    for (int i = 0; i < N; ++i) h[i] = h_of_T(293.0 + 0.05 * (i % 37));
    return measure_impl([&](uint64_t) {
        double chk = 0;
        for (int i = 0; i < N; ++i) {
            TAcc a; a.rep = rep; a.set(h[i]);
            a.add(0.037);
            PhaseState ps = state_of_h(a.get());
            chk += ps.T + ps.sf + double(a.overflow);
        }
        return hash_bits(&chk, sizeof chk);
    }, N, kSamples, kWarmup);
}
static Stats bench_diffusion(double alpha, int N, int steps) {
    return measure_impl([&](uint64_t) {
        std::vector<double> T(N), Tn(N);
        for (int i = 0; i < N; ++i) T[i] = 293.0 + std::sin(2 * PI * i / N);
        for (int s = 0; s < steps; ++s) {
            for (int i = 0; i < N; ++i) {
                int l = (i - 1 + N) % N, r = (i + 1) % N;
                Tn[i] = T[i] + alpha * (T[l] - 2.0 * T[i] + T[r]);
            }
            T.swap(Tn);
        }
        double chk = T[0];
        return hash_bits(&chk, sizeof chk);
    }, N * steps, kSamples, kWarmup);
}

// ============================ RUNE ============================
enum class RuneId { F, I, R };
struct RuneStateD {
    double T = 293.15, Light = 0, Ent = 0.5, Mem = 0, Res = 0, Void = 0, VelX = 0, VelY = 0, Shock = 0;
    bool shockReq = false; double shockMult = 1.0;
};
struct RuneStateF {
    float T = 293.15f, Light = 0, Ent = 0.5f, Mem = 0, Res = 0, Void = 0, VelX = 0, VelY = 0, Shock = 0;
    bool shockReq = false; float shockMult = 1.0f;
};
struct RuneStateQ {
    int64_t T = 293150, Light = 0, Ent = 500, Mem = 0, Res = 0, Void = 0, VelX = 0, VelY = 0, Shock = 0; // Q=1000
    bool shockReq = false; int64_t shockMult = 1000;
};
template <class S> static void rune_single(int id, double mag, S& s);
template <> void rune_single<RuneStateD>(int id, double m, RuneStateD& s) {
    if (id == 0) { s.T += 100.0 * m; s.Light += 50.0 * m; }
    else if (id == 1) { s.T -= 100.0 * m; s.Ent += 0.02 * m; }
    else { double len = std::sqrt(s.VelX * s.VelX + s.VelY * s.VelY); double dx = len > 1e-12 ? s.VelX / len : 1.0; double dy = len > 1e-12 ? s.VelY / len : 0.0; s.VelX += dx * 10.0 * m; s.VelY += dy * 10.0 * m; }
}
template <> void rune_single<RuneStateF>(int id, double m, RuneStateF& s) {
    float fm = float(m);
    if (id == 0) { s.T += 100.0f * fm; s.Light += 50.0f * fm; }
    else if (id == 1) { s.T -= 100.0f * fm; s.Ent += 0.02f * fm; }
    else { float len = std::sqrt(s.VelX * s.VelX + s.VelY * s.VelY); float dx = len > 1e-12f ? s.VelX / len : 1.0f; float dy = len > 1e-12f ? s.VelY / len : 0.0f; s.VelX += dx * 10.0f * fm; s.VelY += dy * 10.0f * fm; }
}
template <> void rune_single<RuneStateQ>(int id, double m, RuneStateQ& s) {
    int64_t qm = int64_t(std::llround(m * 1000.0));
    if (id == 0) { s.T += 100 * qm; s.Light += 50 * qm; }
    else if (id == 1) { s.T -= 100 * qm; s.Ent += qm / 50; }
    else { double len = std::sqrt(double(s.VelX) * double(s.VelX) + double(s.VelY) * double(s.VelY)) / 1000.0; double dx = len > 1e-12 ? (double(s.VelX) / 1000.0) / len : 1.0; double dy = len > 1e-12 ? (double(s.VelY) / 1000.0) / len : 0.0; s.VelX += int64_t(std::llround(dx * 10.0 * m * 1000.0)); s.VelY += int64_t(std::llround(dy * 10.0 * m * 1000.0)); }
}
template <class S> static void rune_pair(int a, int b, S& s);
template <> void rune_pair<RuneStateD>(int a, int b, RuneStateD& s) {
    if ((a == 0 && b == 1) || (a == 1 && b == 0)) s.shockReq = true;
    else if (a == 0 && b == 2) { s.T += 50; s.VelX += 50; }
    else if (a == 2 && b == 0) { s.T += 30; s.VelX += 30; }
    else if (a == 1 && b == 2) { s.T -= 30; s.VelX += 30; }
    else if (a == 2 && b == 1) { s.T -= 20; s.VelX += 20; }
    else if (a == 2 && b == 2) s.VelX += 20;
    else if (a == 0 && b == 0) { s.T += 50; s.Light += 25; }
    else if (a == 1 && b == 1) { s.T -= 50; s.Ent += 0.02; }
}
template <> void rune_pair<RuneStateF>(int a, int b, RuneStateF& s) {
    if ((a == 0 && b == 1) || (a == 1 && b == 0)) s.shockReq = true;
    else if (a == 0 && b == 2) { s.T += 50.f; s.VelX += 50.f; }
    else if (a == 2 && b == 0) { s.T += 30.f; s.VelX += 30.f; }
    else if (a == 1 && b == 2) { s.T -= 30.f; s.VelX += 30.f; }
    else if (a == 2 && b == 1) { s.T -= 20.f; s.VelX += 20.f; }
    else if (a == 2 && b == 2) s.VelX += 20.f;
    else if (a == 0 && b == 0) { s.T += 50.f; s.Light += 25.f; }
    else if (a == 1 && b == 1) { s.T -= 50.f; s.Ent += 0.02f; }
}
template <> void rune_pair<RuneStateQ>(int a, int b, RuneStateQ& s) {
    if ((a == 0 && b == 1) || (a == 1 && b == 0)) s.shockReq = true;
    else if (a == 0 && b == 2) { s.T += 50000; s.VelX += 50000; }
    else if (a == 2 && b == 0) { s.T += 30000; s.VelX += 30000; }
    else if (a == 1 && b == 2) { s.T -= 30000; s.VelX += 30000; }
    else if (a == 2 && b == 1) { s.T -= 20000; s.VelX += 20000; }
    else if (a == 2 && b == 2) s.VelX += 20000;
    else if (a == 0 && b == 0) { s.T += 50000; s.Light += 25000; }
    else if (a == 1 && b == 1) { s.T -= 50000; s.Ent += 20; }
}
template <class S> static void rune_triple(int a, int b, int c, S& s);
template <> void rune_triple<RuneStateD>(int a, int b, int c, RuneStateD& s) {
    if (a == 0 && b == 0 && c == 1) s.T += 200;
    else if (a == 1 && b == 1 && c == 0) s.T -= 200;
    else if (a == 0 && b == 1 && c == 0) { s.T += 150; s.shockMult = 1.5; }
    else if (a == 1 && b == 0 && c == 1) { s.T -= 150; s.shockMult = 1.5; }
    else if (a == 0 && b == 0 && c == 0) { /* not a triple rule */ }
    else if (a == 0 && b == 2 && c == 0) { s.VelX += 100; s.Light += 100; }
    else if (a == 1 && b == 2 && c == 1) { s.VelX += 80; s.T -= 50; }
    else if (a == 2 && b == 0 && c == 2) { s.VelX += 60; s.T += 40; }
    else if (a == 2 && b == 1 && c == 2) { s.VelX += 60; s.T -= 40; }
    else if (a == 2 && b == 2 && c == 0) { s.VelX += 120; s.T += 30; }
    else if (a == 2 && b == 2 && c == 1) { s.VelX += 120; s.T -= 30; }
}
template <> void rune_triple<RuneStateF>(int a, int b, int c, RuneStateF& s) {
    if (a == 0 && b == 0 && c == 1) s.T += 200.f;
    else if (a == 1 && b == 1 && c == 0) s.T -= 200.f;
    else if (a == 0 && b == 1 && c == 0) { s.T += 150.f; s.shockMult = 1.5f; }
    else if (a == 1 && b == 0 && c == 1) { s.T -= 150.f; s.shockMult = 1.5f; }
    else if (a == 0 && b == 2 && c == 0) { s.VelX += 100.f; s.Light += 100.f; }
    else if (a == 1 && b == 2 && c == 1) { s.VelX += 80.f; s.T -= 50.f; }
    else if (a == 2 && b == 0 && c == 2) { s.VelX += 60.f; s.T += 40.f; }
    else if (a == 2 && b == 1 && c == 2) { s.VelX += 60.f; s.T -= 40.f; }
    else if (a == 2 && b == 2 && c == 0) { s.VelX += 120.f; s.T += 30.f; }
    else if (a == 2 && b == 2 && c == 1) { s.VelX += 120.f; s.T -= 30.f; }
}
template <> void rune_triple<RuneStateQ>(int a, int b, int c, RuneStateQ& s) {
    if (a == 0 && b == 0 && c == 1) s.T += 200000;
    else if (a == 1 && b == 1 && c == 0) s.T -= 200000;
    else if (a == 0 && b == 1 && c == 0) { s.T += 150000; s.shockMult = 1500; }
    else if (a == 1 && b == 0 && c == 1) { s.T -= 150000; s.shockMult = 1500; }
    else if (a == 0 && b == 2 && c == 0) { s.VelX += 100000; s.Light += 100000; }
    else if (a == 1 && b == 2 && c == 1) { s.VelX += 80000; s.T -= 50000; }
    else if (a == 2 && b == 0 && c == 2) { s.VelX += 60000; s.T += 40000; }
    else if (a == 2 && b == 1 && c == 2) { s.VelX += 60000; s.T -= 40000; }
    else if (a == 2 && b == 2 && c == 0) { s.VelX += 120000; s.T += 30000; }
    else if (a == 2 && b == 2 && c == 1) { s.VelX += 120000; s.T -= 30000; }
}
template <class S> static void apply_chain(S& s, const std::vector<int>& chain, double mag, double brittleness = 0.8) {
    double peak = 0, trough = 0;
    // template state T accessor conversions
    auto getT = [&](const S& x) -> double {
        if constexpr (std::is_same<S, RuneStateQ>::value) return double(x.T) / 1000.0;
        else return double(x.T);
    };
    peak = trough = getT(s);
    for (size_t i = 0; i < chain.size(); ++i) {
        rune_single<S>(chain[i], mag, s); // benchmark chains use equal magnitude 1 for all runes
        peak = std::max(peak, getT(s)); trough = std::min(trough, getT(s));
    }
    for (size_t i = 0; i + 1 < chain.size(); ++i) {
        rune_pair<S>(chain[i], chain[i + 1], s);
        peak = std::max(peak, getT(s)); trough = std::min(trough, getT(s));
    }
    for (size_t i = 0; i + 2 < chain.size(); ++i) {
        rune_triple<S>(chain[i], chain[i + 1], chain[i + 2], s);
        peak = std::max(peak, getT(s)); trough = std::min(trough, getT(s));
    }
    if (s.shockReq) {
        if constexpr (std::is_same<S, RuneStateQ>::value) {
            s.Shock = int64_t(std::llround((peak - trough) * brittleness * (double(s.shockMult) / 1000.0) * 1000.0));
        } else {
            s.Shock = (peak - trough) * brittleness * s.shockMult;
        }
        s.shockReq = false;
    }
    // clamp field state (FieldState::Clamp)
    if constexpr (std::is_same<S, RuneStateQ>::value) {
        s.T = std::max<int64_t>(s.T, 0); s.Ent = std::min<int64_t>(1000, std::max<int64_t>(0, s.Ent));
        s.Mem = std::min<int64_t>(1000, std::max<int64_t>(0, s.Mem));
        s.Res = std::min<int64_t>(1000, std::max<int64_t>(0, s.Res)); s.Void = std::min<int64_t>(1000000, std::max<int64_t>(0, s.Void));
    } else {
        s.T = std::max(0.0, double(s.T));
        if (s.Ent < 0) s.Ent = 0; if (s.Ent > 1) s.Ent = 1;
        if (s.Mem < 0) s.Mem = 0; if (s.Mem > 1) s.Mem = 1;
        if (s.Res < 0) s.Res = 0; if (s.Res > 1) s.Res = 1;
    }
}
static void rune_emit(FILE* f, bool& first, const char* rep, const RuneStateD& s, const char* caseName) {
    if (!first) std::fprintf(f, ",\n"); first = false;
    std::fprintf(f, "{\"kernel\":\"rune\",\"case\":\"%s\",\"rep\":\"%s\",\"T\":", caseName, rep);
    fnum(f, s.T); std::fprintf(f, ",\"Light\":"); fnum(f, s.Light); std::fprintf(f, ",\"Entropy\":"); fnum(f, s.Ent);
    std::fprintf(f, ",\"VelX\":"); fnum(f, s.VelX); std::fprintf(f, ",\"Shock\":"); fnum(f, s.Shock);
    std::fprintf(f, ",\"overflow\":0}");
}
static RuneStateD toD(const RuneStateF& s) { RuneStateD d; d.T=s.T; d.Light=s.Light; d.Ent=s.Ent; d.Mem=s.Mem; d.Res=s.Res; d.Void=s.Void; d.VelX=s.VelX; d.VelY=s.VelY; d.Shock=s.Shock; return d; }
static RuneStateD toD(const RuneStateQ& s) { RuneStateD d; d.T=double(s.T)/1000; d.Light=double(s.Light)/1000; d.Ent=double(s.Ent)/1000; d.VelX=double(s.VelX)/1000; d.Shock=double(s.Shock)/1000; return d; }

static void rune_accuracy(FILE* f, bool& first) {
    std::vector<std::pair<const char*, std::vector<int>>> cases = {
        {"solo_Fehu", {0}}, {"solo_Isa", {1}}, {"solo_Raidho", {2}},
        {"AB_FI", {0,1}}, {"BA_IF", {1,0}}, {"FR", {0,2}}, {"RF", {2,0}},
        {"IR", {1,2}}, {"RI", {2,1}}, {"RR", {2,2}}, {"FF", {0,0}},
        {"F_I_F", {0,1,0}}, {"F_F_I", {0,0,1}}, {"I_I_F", {1,1,0}}, {"I_F_I", {1,0,1}},
        {"R_R_F", {2,2,0}}, {"R_R_I", {2,2,1}}, {"F_R_F", {0,2,0}}
    };
    for (const auto& c : cases) {
        RuneStateD sd; apply_chain(sd, c.second, 1.0); rune_emit(f, first, "FP64", sd, c.first);
        RuneStateF sf; apply_chain(sf, c.second, 1.0); rune_emit(f, first, "FP32", toD(sf), c.first);
        RuneStateQ sq; apply_chain(sq, c.second, 1.0); rune_emit(f, first, "FIXED_INT64_s1000", toD(sq), c.first);
    }
    // grouping: chain [F,F] vs two separate casts [F] twice
    {
        RuneStateD chain; apply_chain(chain, {0,0}, 1.0);
        RuneStateD sep; apply_chain(sep, {0}, 1.0); apply_chain(sep, {0}, 1.0);
        rune_emit(f, first, "FP64", chain, "grouping_chain_FF");
        rune_emit(f, first, "FP64", sep, "grouping_separate_F_F");
    }
    // weak repeats accumulation: 10000 casts of Fehu magnitude 0.1, starting 293.15
    for (int rep = 0; rep < 3; ++rep) {
        double TD = 293.15;
        float TFldF = 293.15f;
        int64_t TQ = 293150; // Q=1000
        for (int i = 0; i < 10000; ++i) {
            TD += 100.0 * 0.1;
            TFldF = TFldF + 100.0f * 0.1f;
            TQ += 10000; // 100 * 0.1 = 10 K -> 10000 mK
        }
        RuneStateD s; s.Light = 0; s.Ent = 0.5; s.VelX = 0;
        if (rep == 0) s.T = TD;
        else if (rep == 1) s.T = double(TFldF);
        else s.T = double(TQ) / 1000.0;
        const char* rn = rep == 0 ? "FP64" : (rep == 1 ? "FP32" : "FIXED_INT64_s1000");
        rune_emit(f, first, rn, s, "weak_repeat_Fehu_0.1_x10000");
    }
}

template <class S> static Stats rune_bench_impl(const std::vector<int>& chain, int reps) {
    return measure_impl([&](uint64_t) {
        double chk = 0;
        for (int r = 0; r < reps; ++r) {
            S s; apply_chain(s, chain, 1.0);
            if constexpr (std::is_same<S, RuneStateQ>::value) chk += double(s.T + s.Shock);
            else chk += double(s.T) + double(s.Shock);
        }
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)reps, kSamples, kWarmup);
}

// ============================ SPH ============================
template <class T>
static T poly6W(T d, T H) {
    if (d < T(0) || d >= H) return T(0);
    T Tk = T(315.0 / (64.0 * PI)) / std::pow(H, T(9));
    T Q = H * H - d * d;
    return Tk * Q * Q * Q;
}
template <class T>
static void poly6Grad(T dx, T dy, T dz, T H, T& gx, T& gy, T& gz) {
    T dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist <= T(1e-4) || dist >= H) { gx = gy = gz = T(0); return; }
    T Tk = T(-945.0 / (32.0 * PI)) / std::pow(H, T(9));
    T Q = H * H - dist * dist;
    T c = Tk * Q * Q;
    gx = c * dx; gy = c * dy; gz = c * dz;
}
template <class T>
struct SphArrays {
    std::vector<T> px, py, pz, vx, vy, vz, mass, rad, rho, press;
    int n = 0;
    void init_lattice(int nx, int ny, int nz, T dx_cm) {
        n = nx * ny * nz; px.resize(n); py.resize(n); pz.resize(n); vx.assign(n, 0); vy.assign(n, 0); vz.assign(n, 0);
        mass.assign(n, T(1000.0) * dx_cm * dx_cm * dx_cm * T(1e-6)); rad.assign(n, dx_cm);
        rho.assign(n, T(1000.0)); press.assign(n, 0); int idx = 0;
        for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
            px[idx] = T(i) * dx_cm; py[idx] = T(j) * dx_cm; pz[idx] = T(k) * dx_cm; ++idx;
        }
    }
    void density_pressure() {
        for (int i = 0; i < n; ++i) {
            T H = T(2) * rad[i];
            T r = mass[i] * poly6W<T>(T(0), H);
            for (int j = 0; j < n; ++j) {
                if (i == j) continue;
                T dx = px[i] - px[j], dy = py[i] - py[j], dz = pz[i] - pz[j];
                T d = std::sqrt(dx * dx + dy * dy + dz * dz);
                r += mass[j] * poly6W<T>(d, T(2) * rad[j]);
            }
            rho[i] = r * T(1e6);
            T rr = std::max(rho[i], T(1e-4));
            press[i] = T(2000.0) * (std::pow(rr / T(1000.0), T(7)) - T(1));
        }
    }
    void step(T dt) {
        density_pressure();
        std::vector<T> ax(n, T(0)), ay(n, T(0)), az(n, T(-980.0));
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                T dx = px[i] - px[j], dy = py[i] - py[j], dz = pz[i] - pz[j];
                T dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                T Hi = T(2) * rad[i], Hj = T(2) * rad[j], pairH = std::max(Hi, Hj);
                if (dist > T(1e-4) && dist < pairH) {
                    T pOverRho = (press[i] + press[j]) / (rho[i] * rho[j]) * T(1e10);
                    T gx, gy, gz; poly6Grad(dx, dy, dz, pairH, gx, gy, gz);
                    // equal inertia: one mass-analytic common force (production WaterSphCore.cpp:325-331)
                    T common = mass[i] * pOverRho;
                    ax[i] -= common * gx; ay[i] -= common * gy; az[i] -= common * gz;
                    ax[j] += common * gx; ay[j] += common * gy; az[j] += common * gz;
                }
                T Hv = T(2) * std::max(rad[i], rad[j]);
                if (dist > T(1e-4) && dist < Hv) {
                    T W = poly6W<T>(dist, Hv);
                    T rx = vx[j] - vx[i], ry = vy[j] - vy[i], rz = vz[j] - vz[i];
                    T k = T(0.018 * 10.0) * W;
                    T mi = std::max(mass[i], T(1e-4)), mj = std::max(mass[j], T(1e-4));
                    ax[i] += k * rx / mi; ay[i] += k * ry / mi; az[i] += k * rz / mi;
                    ax[j] -= k * rx / mj; ay[j] -= k * ry / mj; az[j] -= k * rz / mj;
                }
            }
        }
        for (int i = 0; i < n; ++i) {
            vx[i] += ax[i] * dt; vy[i] += ay[i] * dt; vz[i] += az[i] * dt;
            px[i] += vx[i] * dt; py[i] += vy[i] * dt; pz[i] += vz[i] * dt;
            // box boundary [-100,100]x[-100,100]x[0,100]
            if (pz[i] < 0) { pz[i] = 0; if (vz[i] < 0) vz[i] = -vz[i] * T(0.2); }
            if (pz[i] > 100) { pz[i] = 100; if (vz[i] > 0) vz[i] = -vz[i] * T(0.2); }
        }
    }
};
template <class T>
static Stats bench_sph(int nx, int ny, int nz, int reps) {
    int N = nx * ny * nz;
    SphArrays<T> s; s.init_lattice(nx, ny, nz, T(2.0));
    return measure_impl([&](uint64_t) {
        T chk = 0;
        for (int r = 0; r < reps; ++r) { s.step(T(1.0 / 60.0)); chk += s.vz[0] + s.press[0]; }
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static double sph_cfl_substeps(double dt, double Hmax, double rhoMax, double vmax, double B = 2000.0, double gamma = 7.0, double rho0 = 1000.0, double mu = 0.018) {
    if (dt <= 0) return 1;
    double c0 = 100.0 * std::sqrt(B * gamma / rho0);
    double cs = c0 * std::pow(rhoMax / rho0, 3.0);
    double nu = mu / rho0 * 1e4;
    double lim = 0.4 * Hmax / std::max(cs, 1e-4);
    if (vmax > 1e-4) lim = std::min(lim, 0.4 * Hmax / vmax);
    lim = std::min(lim, 0.125 * Hmax * Hmax / std::max(nu, 1e-4));
    lim = std::max(lim, 1e-4);
    return std::max(1.0, std::ceil(dt / lim));
}
static Stats bench_cfl(double Hmax, double rhoMax, double vmax) {
    return measure_impl([&](uint64_t) {
        double c = 0;
        for (uint64_t i = 0; i < 200; ++i) c += sph_cfl_substeps(1.0 / 60.0, Hmax, rhoMax, vmax);
        return hash_bits(&c, sizeof c);
    }, 200, kSamples, kWarmup);
}

// ============================ STRUCTURAL (reference only) ============================
static double elastic_bar_tip_fp64(int N) {
    double L = 1.0, A = 1e-4, E = 200e9, P = 1000.0, h = L / N;
    double k = E * A / h;
    std::vector<double> a(N, 0), b(N, 0), c(N, 0), d(N, 0), x(N, 0);
    for (int i = 0; i < N; ++i) {
        b[i] = (i == N - 1) ? k : 2 * k; // unknown u1..uN, u0=0 fixed
        if (i + 1 < N) c[i] = -k;
        if (i > 0) a[i] = -k;
        d[i] = (i == N - 1) ? P : 0.0;
    }
    for (int i = 1; i < N; ++i) { double m = a[i] / b[i - 1]; b[i] -= m * c[i - 1]; d[i] -= m * d[i - 1]; }
    x[N - 1] = d[N - 1] / b[N - 1];
    for (int i = N - 2; i >= 0; --i) x[i] = (d[i] - c[i] * x[i + 1]) / b[i];
    return x[N - 1];
}
static double elastic_bar_tip_fp32(int N) {
    float L = 1.0f, A = 1e-4f, E = 200e9f, P = 1000.0f, h = L / N;
    float k = E * A / h;
    std::vector<float> a(N, 0), b(N, 0), c(N, 0), d(N, 0), x(N, 0);
    for (int i = 0; i < N; ++i) { b[i] = (i == N - 1) ? k : 2 * k; if (i + 1 < N) c[i] = -k; if (i > 0) a[i] = -k; d[i] = (i == N - 1) ? P : 0.0f; }
    for (int i = 1; i < N; ++i) { float m = a[i] / b[i - 1]; b[i] -= m * c[i - 1]; d[i] -= m * d[i - 1]; }
    x[N - 1] = d[N - 1] / b[N - 1];
    for (int i = N - 2; i >= 0; --i) x[i] = (d[i] - c[i] * x[i + 1]) / b[i];
    return double(x[N - 1]);
}
static double elastic_bar_tip_fixed(int N) {
    // Q32.32 Thomas solve (uses long double division; disclosed mixed transcendental)
    const double S = 4294967296.0;
    auto qf = [&](double v) { return int64_t(std::llround(v * S)); };
    auto mul = [&](int64_t a, int64_t b) { __int128 p = (__int128)a * b; return int64_t(p >> 32); };
    auto q2d = [&](int64_t a) { return double(a) / S; };
    double L = 1.0, A = 1e-4, E = 200e9, P = 1000.0, h = L / N;
    int64_t k = qf(E * A / h);
    std::vector<int64_t> a(N, 0), b(N, 0), c(N, 0), d(N, 0), x(N, 0);
    for (int i = 0; i < N; ++i) { b[i] = (i == N - 1) ? k : 2 * k; if (i + 1 < N) c[i] = -k; if (i > 0) a[i] = -k; d[i] = (i == N - 1) ? qf(P) : 0; }
    for (int i = 1; i < N; ++i) {
        double m = q2d(a[i]) / q2d(b[i - 1]);
        b[i] = int64_t(std::llround((q2d(b[i]) - m * q2d(c[i - 1])) * S));
        d[i] = int64_t(std::llround((q2d(d[i]) - m * q2d(d[i - 1])) * S));
    }
    x[N - 1] = int64_t(std::llround((q2d(d[N - 1]) / q2d(b[N - 1])) * S));
    for (int i = N - 2; i >= 0; --i) x[i] = int64_t(std::llround(((q2d(d[i]) - q2d(c[i]) * q2d(x[i + 1])) / q2d(b[i])) * S));
    return q2d(x[N - 1]);
}
static Stats bench_structural(int N, int steps) {
    return measure_impl([&](uint64_t) {
        std::vector<double> strain(N, 0), damage(N, 0), stress(N, 0);
        double chk = 0;
        for (int s = 0; s < steps; ++s) {
            for (int i = 0; i < N; ++i) {
                double e = strain[i] + 1e-5;
                strain[i] = e;
                double st = 200e9 * e;
                stress[i] = st;
                double d = std::min(1.0, std::max(0.0, (e - 0.001) / 0.002));
                damage[i] = d;
                chk += st + d;
            }
        }
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)steps, kSamples, kWarmup);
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
    std::fprintf(f, "{\n\"metadata\":{\"compiler\":\"%s\",\"fast_math\":%d,\"avx2\":%d,\"fma\":%d,\"samples\":30},\n\"accuracy\":[\n",
        metaVer, metaFast, metaAvx, metaFma);
    bool first = true;
    thermal_accuracy(f, first);
    rune_accuracy(f, first);
    // SPH accuracy: one step + 27-particle resting bath 120 frames FP64/FP32; FP16 range probe
    {
        SphArrays<double> sd; sd.init_lattice(3, 3, 3, 2.0);
        SphArrays<float> sf; sf.init_lattice(3, 3, 3, 2.0f);
        for (int frame = 0; frame < 120; ++frame) { sd.step(1.0 / 60.0); sf.step(1.0f / 60.0f); }
        double vmaxD = 0, vmaxF = 0;
        for (int i = 0; i < sd.n; ++i) { vmaxD = std::max(vmaxD, std::sqrt(sd.vx[i]*sd.vx[i]+sd.vy[i]*sd.vy[i]+sd.vz[i]*sd.vz[i])); vmaxF = std::max(vmaxF, std::sqrt(double(sf.vx[i]*sf.vx[i]+sf.vy[i]*sf.vy[i]+sf.vz[i]*sf.vz[i]))); }
        if (!first) std::fprintf(f, ",\n"); first = false;
        std::fprintf(f, "{\"kernel\":\"sph\",\"case\":\"B2_resting_bath_27_120frames\",\"rep\":\"FP64\",\"T\":null,\"h_drift\":null,\"vmax_cm_s\":"); fnum(f, vmaxD);
        std::fprintf(f, ",\"rho_min\":"); fnum(f, *std::min_element(sd.rho.begin(), sd.rho.end()));
        std::fprintf(f, ",\"rho_max\":"); fnum(f, *std::max_element(sd.rho.begin(), sd.rho.end()));
        std::fprintf(f, ",\"p_min\":"); fnum(f, *std::min_element(sd.press.begin(), sd.press.end()));
        std::fprintf(f, ",\"p_max\":"); fnum(f, *std::max_element(sd.press.begin(), sd.press.end()));
        std::fprintf(f, ",\"overflow\":0,\"note\":\"known B2 FAIL preserved; offline transcription, production SPH OFF\"}");
        if (!first) std::fprintf(f, ",\n"); first = false;
        std::fprintf(f, "{\"kernel\":\"sph\",\"case\":\"B2_resting_bath_27_120frames\",\"rep\":\"FP32\",\"T\":null,\"h_drift\":null,\"vmax_cm_s\":"); fnum(f, vmaxF);
        std::fprintf(f, ",\"rho_min\":"); fnum(f, *std::min_element(sf.rho.begin(), sf.rho.end()));
        std::fprintf(f, ",\"rho_max\":"); fnum(f, *std::max_element(sf.rho.begin(), sf.rho.end()));
        std::fprintf(f, ",\"p_min\":"); fnum(f, *std::min_element(sf.press.begin(), sf.press.end()));
        std::fprintf(f, ",\"p_max\":"); fnum(f, *std::max_element(sf.press.begin(), sf.press.end()));
        std::fprintf(f, ",\"overflow\":0}");
    }
    // SPH FP16 range probe: H^9 intermediate 4^9=262144 > 65504 -> overflow
    {
        double H = 4.0; double H9 = std::pow(H, 9.0); double H9half = double(fp16_round(float(H9)));
        if (!first) std::fprintf(f, ",\n"); first = false;
        std::fprintf(f, "{\"kernel\":\"sph\",\"case\":\"fp16_poly6_H9_range_probe\",\"rep\":\"FP16_emulated\",\"T\":null,\"h_drift\":null,\"H9_exact\":");
        fnum(f, H9); std::fprintf(f, ",\"H9_fp16\":"); fnum(f, H9half); std::fprintf(f, ",\"overflow\":%d,\"phase\":-1}", std::isfinite(H9half) && H9half < 60000 ? 0 : 1);
    }
    // structural accuracy
    {
        double exact = 1000.0 * 1.0 / (200e9 * 1e-4);
        for (int k = 0; k < 3; ++k) {
            double tip = k == 0 ? elastic_bar_tip_fp64(16) : (k == 1 ? elastic_bar_tip_fp32(16) : elastic_bar_tip_fixed(16));
            const char* rn = k == 0 ? "FP64" : (k == 1 ? "FP32" : "FIXED_Q32_MIXED");
            if (!first) std::fprintf(f, ",\n"); first = false;
            std::fprintf(f, "{\"kernel\":\"structural\",\"case\":\"elastic_bar_16elem_ref\",\"rep\":\"%s\",\"T\":null,\"h_drift\":null,\"u_tip\":" , rn);
            fnum(f, tip); std::fprintf(f, ",\"exact_u_tip\":"); fnum(f, exact); std::fprintf(f, ",\"overflow\":0,\"note\":\"SMS solver not selected; strength NOT_MODELED; reference only\"}");
        }
        // damage threshold crossing time: 1000 steps increments 1e-5? threshold 0.001 -> 100 steps
        for (int rep = 0; rep < 3; ++rep) {
            double acc = 0; int crossing = -1; int64_t q = 0; float f32 = 0;
            for (int s = 1; s <= 1000; ++s) {
                if (rep == 0) acc += 1e-5;
                else if (rep == 1) { f32 = f32 + 1e-5f; acc = double(f32); }
                else { q += int64_t(std::llround(1e-5 * 4294967296.0)); acc = double(q) / 4294967296.0; }
                if (crossing < 0 && acc >= 0.001) crossing = s;
            }
            const char* rn = rep == 0 ? "FP64" : (rep == 1 ? "FP32" : "FIXED_Q32_MIXED");
            if (!first) std::fprintf(f, ",\n"); first = false;
            std::fprintf(f, "{\"kernel\":\"structural\",\"case\":\"damage_threshold_crossing_1000\",\"rep\":\"%s\",\"T\":null,\"h_drift\":null,\"final_strain\":" , rn);
            fnum(f, acc); std::fprintf(f, ",\"crossing_step\":%d,\"exact_crossing\":100,\"overflow\":0}", crossing);
        }
    }
    std::fprintf(f, "\n],\n\"rows\":[\n");
    bool firstR = true;
    auto emitRow = [&](const std::string& bench, const char* rep, const std::string& mode, const char* isa, const char* note, const Stats& st) {
        Row rw{bench, rep, mode, isa, note, st};
        if (!firstR) std::fprintf(f, ",\n");
        firstR = false;
        print_row_json(f, rw);
    };
    // thermal speed
    for (TRep r : {TRep::FP64, TRep::FP32, TRep::FIXED_UJ, TRep::FP32_RES, TRep::FP16_KJ, TRep::INT32_MJ})
        emitRow("thermal_enthalpy_state_step", trep_name(r), "throughput", "scalar", "N=512 cells, getState per cell", bench_thermal_trig(r));
    { Stats s = bench_diffusion(0.01, 256, 20); emitRow("thermal_1d_diffusion", "FP64", "throughput", "scalar", "N=256 periodic cells alpha=0.01", s); }
    // rune speed
    for (int i = 0; i < 3; ++i) {
        const char* rn = i == 0 ? "FP64" : (i == 1 ? "FP32" : "FIXED_INT64_s1000");
        Stats s;
        if (i == 0) s = rune_bench_impl<RuneStateD>({0, 1, 0}, 200000);
        else if (i == 1) s = rune_bench_impl<RuneStateF>({0, 1, 0}, 200000);
        else s = rune_bench_impl<RuneStateQ>({0, 1, 0}, 200000);
        emitRow("rune_chain_FIF_eval", rn, "throughput", "scalar", "chain [Fehu,Isa,Fehu] pair/triple order", s);
    }
    // SPH speed: density+pressure+forces+integrate step for 64/216/512 particles
    for (int g : {4, 6, 8}) {
        int reps = g == 4 ? 30 : (g == 6 ? 8 : 3);
        emitRow("sph_step_density_pressure_force", "FP64", "throughput", "scalar", ("N=" + std::to_string(g * g * g) + " lattice 2cm, one step").c_str(), bench_sph<double>(g, g, g, reps));
        emitRow("sph_step_density_pressure_force", "FP32", "throughput", "scalar", ("N=" + std::to_string(g * g * g) + " lattice 2cm, one step").c_str(), bench_sph<float>(g, g, g, reps));
    }
    emitRow("sph_cfl_substeps", "FP64", "latency", "scalar", "WATER-2-STAB formula Hmax=4 rhoMax=1000 vmax=100", bench_cfl(4.0, 1000.0, 100.0));
    // structural speed
    emitRow("structural_ref_damage_update", "FP64", "throughput", "scalar", "N=256 elems x 50 steps reference only", bench_structural(256, 50));
    std::fprintf(f, "\n]}\n");
    return 0;
}
