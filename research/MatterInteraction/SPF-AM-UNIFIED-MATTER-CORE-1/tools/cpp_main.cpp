#include "matter_core.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <vector>

using namespace mc;

static double now_ms() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

int main(int argc, char** argv) {
    std::string mode = argc > 1 ? argv[1] : "--parity";
    try {
        if (mode == "--parity") {
            const double initial_T[] = {250.0, 260.17572, 273.0, 293.0, 350.0, 373.0, 380.0};
            const double heats[] = {-100000.0, 0.0, 50000.0, 250000.0, 500000.0, 1000000.0, 3000000.0};
            const double masses[] = {0.5, 1.0, 2.0};
            std::cout << "{\"cases\":[";
            bool first = true;
            for (double T : initial_T) {
                for (double Q : heats) {
                    for (double M : masses) {
                        MatterState s = from_temperature("Water", M, T);
                        double h0 = s.enthalpy_J();
                        if (Q < 0.0) {
                            // only apply if h stays >= 0; otherwise emit refusal marker
                            if (h0 + Q < 0.0) {
                                if (!first) std::cout << ",";
                                first = false;
                                std::cout << "{\"T0\":" << T << ",\"Q\":" << Q << ",\"M\":" << M << ",\"refused\":\"REFUSED_NEGATIVE_ENTHALPY\"}";
                                continue;
                            }
                        }
                        s.add_heat(Q);
                        ThermalState ts = s.thermal();
                        if (!first) std::cout << ",";
                        first = false;
                        std::cout << std::setprecision(17)
                                  << "{\"T0\":" << T << ",\"Q\":" << Q << ",\"M\":" << M
                                  << ",\"refused\":null,\"h\":" << s.components[0].specific_enthalpy_J_per_kg
                                  << ",\"T\":" << ts.temperature_K << ",\"phase\":\"" << ts.phase
                                  << "\",\"solid\":" << ts.solid_fraction << ",\"liquid\":" << ts.liquid_fraction
                                  << ",\"gas\":" << ts.gas_fraction << ",\"mass\":" << s.mass_kg() << "}";
                    }
                }
            }
            std::cout << "]}\n";
            return 0;
        }
        if (mode == "--bench") {
            int n = argc > 2 ? std::stoi(argv[2]) : 1000;
            int reps = argc > 3 ? std::stoi(argv[3]) : 7;
            std::vector<double> times;
            double sink = 0.0;
            std::string js;
            for (int r = 0; r < reps + 1; ++r) {
                double t0 = now_ms();
                MatterState s = from_temperature("Water", 1.0, 260.0);
                for (int i = 0; i < n; ++i) {
                    s.add_heat((i % 2 == 0 ? 1.0 : -0.5) * 2500.0);
                    sink += s.temperature_K();
                }
                double t1 = now_ms();
                if (r > 0) times.push_back(t1 - t0);
                if (r == 0) js = canonical_json(s);
            }
            std::sort(times.begin(), times.end());
            std::cout << std::setprecision(10)
                      << "{\"mode\":\"cpp\",\"n\":" << n << ",\"reps\":" << reps
                      << ",\"p50_ms\":" << times[times.size() / 2]
                      << ",\"p95_ms\":" << times[(size_t)std::min((int)times.size() - 1, (int)(0.95 * (times.size() - 1) + 0.5))]
                      << ",\"serialized_bytes\":" << js.size() << ",\"sink\":" << sink << "}\n";
            return 0;
        }
        if (mode == "--merge-selftest") {
            MatterState a = from_temperature("Water", 1.0, 280.0, "a");
            MatterState b = from_temperature("Water", 2.0, 300.0, "b");
            a.momentum_kg_m_s[0] = 3.0; b.momentum_kg_m_s[0] = -1.5;
            a.com_m[0] = -0.5; b.com_m[0] = 1.0;
            a.components[0].damage = 0.25; b.components[0].damage = 0.5;
            double hb = a.enthalpy_J() + b.enthalpy_J();
            MatterState m = merge_inelastic(a, b, "merge-1");
            std::cout << std::setprecision(17) << "{\"mass\":" << m.mass_kg()
                      << ",\"enthalpy_before\":" << hb << ",\"enthalpy_after\":" << m.enthalpy_J()
                      << ",\"momentum_x\":" << m.momentum_kg_m_s[0]
                      << ",\"com_x\":" << m.com_m[0]
                      << ",\"damage\":" << m.components[0].damage
                      << ",\"canonical\":\"" << canonical_json(m) << "\"}\n";
            return 0;
        }
        std::cerr << "unknown mode\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "ERROR " << e.what() << "\n";
        return 1;
    }
}
