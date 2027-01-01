// main.cpp -- C1 experiment driver: "life of a region without a player".
// Compares tick-stepped simulation vs event-driven closed-form transitions over the same
// Params (integer units, exact rational time). Emits compact JSON to stdout.
//
// Usage: ./c1_sim [--json out.json] [--bench]
#include "world_econ.hpp"
#include "world_step.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <iostream>

using namespace c1;

struct Row {
    std::string scenario;
    std::string horizon;
    std::string mode;   // stepped | event
    int64_t stock = 0, spilled = 0, unmet = 0, steps = 0;
    bool depleted = false;
    std::string dep_time;
};

static std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else o.push_back(c);
    }
    return o;
}

static const char* MODE_STEPPED = "stepped";
static const char* MODE_EVENT = "event";

int main(int argc, char** argv) {
    std::string outpath;
    bool bench = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--json") && i + 1 < argc) outpath = argv[++i];
        else if (!strcmp(argv[i], "--bench")) bench = true;
    }

    std::vector<Params> scenarios = { scenario_S1(), scenario_S2(), scenario_S3() };

    // Horizons: 1, 30, 365 days, exact event instants of each scenario, exhaustion instants,
    // and one tick after each of those.
    std::vector<std::pair<std::string, Rat>> base_horizons = {
        {"1", Rat(1)}, {"30", Rat(30)}, {"365", Rat(365)}
    };

    // hand-computed independent expectations (integer units) for the reference cross-check
    // key: scenario|horizon|mode -> expected stock/spilled/unmet/steps/depleted/dep_time
    std::map<std::string, std::vector<std::string>> expected = {
        // S1: net before -60/d, exhaust at day 100, event 183 (grant 2500), net after +60/d
        {"S1_event_183|1|stepped",    {"5940","0","0","1","false",""}},
        {"S1_event_183|1|event",      {"5940","0","0","1","false",""}},
        {"S1_event_183|30|stepped",   {"4200","0","0","30","false",""}},
        {"S1_event_183|30|event",     {"4200","0","0","1","false",""}},
        {"S1_event_183|365|stepped",  {"12000","1420","4980","365","true","100"}},
        {"S1_event_183|365|event",    {"12000","1420","4980","5","true","100"}},
        {"S1_event_183|183|stepped",  {"2500","0","4980","183","true","100"}},
        {"S1_event_183|183|event",    {"2500","0","4980","3","true","100"}},
        {"S1_event_183|100|stepped",  {"0","0","0","100","true","100"}},
        {"S1_event_183|100|event",    {"0","0","0","1","true","100"}},
        {"S1_event_183|101|stepped",  {"0","0","60","101","true","100"}},
        {"S1_event_183|101|event",    {"0","0","60","2","true","100"}},
        // S2: same rates, event at 182.5, tick 0.5; net after 60/d
        {"S2_event_182_5_early_exhaust|1|stepped",    {"5940","0","0","2","false",""}},
        {"S2_event_182_5_early_exhaust|1|event",      {"5940","0","0","1","false",""}},
        {"S2_event_182_5_early_exhaust|30|stepped",   {"4200","0","0","60","false",""}},
        {"S2_event_182_5_early_exhaust|30|event",     {"4200","0","0","1","false",""}},
        {"S2_event_182_5_early_exhaust|365|stepped",  {"12000","1450","4950","730","true","100"}},
        {"S2_event_182_5_early_exhaust|365|event",    {"12000","1450","4950","5","true","100"}},
        {"S2_event_182_5_early_exhaust|182.5|stepped",{"2500","0","4950","365","true","100"}},
        {"S2_event_182_5_early_exhaust|182.5|event",  {"2500","0","4950","3","true","100"}},
        {"S2_event_182_5_early_exhaust|100|stepped",  {"0","0","0","200","true","100"}},
        {"S2_event_182_5_early_exhaust|100|event",    {"0","0","0","1","true","100"}},
        // S3: 11650 at 182.5, grant -> spill 2150, cap 12000, -80/d -> exhaust at 332.5
        {"S3_event_182_5_late_exhaust|1|stepped",    {"8020","0","0","2","false",""}},
        {"S3_event_182_5_late_exhaust|1|event",      {"8020","0","0","1","false",""}},
        {"S3_event_182_5_late_exhaust|30|stepped",   {"8600","0","0","60","false",""}},
        {"S3_event_182_5_late_exhaust|30|event",     {"8600","0","0","1","false",""}},
        {"S3_event_182_5_late_exhaust|365|stepped",  {"0","2150","2600","730","true","332.5"}},
        {"S3_event_182_5_late_exhaust|365|event",    {"0","2150","2600","4","true","332.5"}},
        {"S3_event_182_5_late_exhaust|182.5|stepped",{"12000","2150","0","365","false",""}},
        {"S3_event_182_5_late_exhaust|182.5|event",  {"12000","2150","0","2","false",""}},
        {"S3_event_182_5_late_exhaust|332.5|stepped",{"0","2150","0","665","true","332.5"}},
        {"S3_event_182_5_late_exhaust|332.5|event",  {"0","2150","0","3","true","332.5"}},
    };

    struct ResultRow {
        std::string scenario, horizon, mode;
        RegionState st;
    };
    std::vector<ResultRow> results;

    for (auto& p : scenarios) {
        std::vector<std::pair<std::string, Rat>> hs = base_horizons;
        hs.push_back({p.event_time.str(), p.event_time});
        if (p.name == "S1_event_183") {
            hs.push_back({"100", Rat(100)});
            hs.push_back({"101", Rat(101)});
        } else if (p.name == "S2_event_182_5_early_exhaust") {
            hs.push_back({"100", Rat(100)});
        } else {
            hs.push_back({"332.5", Rat(665, 2)});
        }
        for (auto& h : hs) {
            if (Rat::cmp(h.second, p.event_time) < 0 || Rat::cmp(h.second, Rat(0)) >= 0) {
                RegionState a = stepped_sim(p, h.second);
                RegionState b = event_sim(p, h.second);
                results.push_back({p.name, h.first, MODE_STEPPED, a});
                results.push_back({p.name, h.first, MODE_EVENT, b});
            }
        }
    }

    // reference cross-check vs hand-computed expectations
    int mismatches = 0;
    std::vector<std::string> mismatch_msgs;
    auto key_of = [](const std::string& sc, const std::string& h, const std::string& mode) {
        return sc + "|" + h + "|" + mode;
    };
    for (auto& r : results) {
        std::string k = key_of(r.scenario, r.horizon, r.mode);
        auto it = expected.find(k);
        if (it == expected.end()) continue;
        auto& e = it->second;
        std::vector<std::string> got = {
            std::to_string(r.st.stock), std::to_string(r.st.spilled), std::to_string(r.st.unmet),
            std::to_string(r.st.steps), r.st.depleted ? "true" : "false",
            r.st.depleted ? r.st.dep_time.str() : ""
        };
        for (size_t i = 0; i < got.size(); ++i) {
            if (got[i] != e[i]) {
                ++mismatches;
                mismatch_msgs.push_back(k + ": field#" + std::to_string(i) + " expected=" + e[i] + " got=" + got[i]);
                break;
            }
        }
    }

    // first divergence between semantics over the tick grid up to 365 days (and up to event times)
    std::map<std::string, Divergence> sweep;
    std::map<std::string, Divergence> sweep_any;
    for (auto& p : scenarios) {
        sweep[p.name] = sweep_first_divergence(p, 365);
        sweep_any[p.name] = sweep_first_any_diff(p, 365);
    }

    // benchmark: identical inputs, warmup, repetitions
    // (measured separately below; results written only if --bench)
    std::map<std::string, std::vector<double>> bench_ms;
    if (bench) {
        for (auto& p : scenarios) {
            const int WARM = 50, REPS = 300;
            auto timeit = [&](auto fn) {
                for (int i = 0; i < WARM; ++i) fn();
                std::vector<double> v; v.reserve(REPS);
                for (int i = 0; i < REPS; ++i) {
                    auto t0 = std::chrono::steady_clock::now();
                    fn();
                    auto t1 = std::chrono::steady_clock::now();
                    v.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
                }
                return v;
            };
            auto vs = timeit([&]{ volatile auto r = stepped_sim(p, Rat(365)); (void)r; });
            auto ve = timeit([&]{ volatile auto r = event_sim(p, Rat(365)); (void)r; });
            // sort for median
            std::sort(vs.begin(), vs.end()); std::sort(ve.begin(), ve.end());
            bench_ms[p.name + "|stepped"] = {vs[vs.size()/2], vs.front(), vs.back()};
            bench_ms[p.name + "|event"]   = {ve[ve.size()/2], ve.front(), ve.back()};
        }
    }

    // ---- JSON output ----
    std::ostringstream js;
    js << "{\n";
    js << "  \"model_tag\": \"" << model_tag() << "\",\n";
    js << "  \"base_status\": \"ABSENT (MODEL_ONLY)\",\n";
    js << "  \"units\": {\"stock\":\"units\",\"spilled\":\"units\",\"unmet\":\"units\",\"time\":\"game_days\"},\n";
    js << "  \"tie_rule\": \"event grant at T applied BEFORE flow of tick/segment starting at T\",\n";
    js << "  \"scenarios\": {\n";
    for (size_t si = 0; si < scenarios.size(); ++si) {
        auto& p = scenarios[si];
        js << "    \"" << esc(p.name) << "\": {\n";
        js << "      \"stock0\": " << p.stock0 << ", \"cap\": " << p.cap
           << ", \"inflow0\": " << p.inflow0 << ", \"inflow1\": " << p.inflow1
           << ", \"consume\": " << p.consume << ", \"grant\": " << p.grant
           << ", \"event_time\": \"" << p.event_time.str() << "\", \"tick\": \"" << p.tick.str() << "\"\n";
        js << "    }" << (si + 1 < scenarios.size() ? "," : "") << "\n";
    }
    js << "  },\n";
    js << "  \"results\": [\n";
    for (size_t i = 0; i < results.size(); ++i) {
        auto& r = results[i];
        js << "    {\"scenario\":\"" << esc(r.scenario) << "\",\"horizon\":\"" << esc(r.horizon)
           << "\",\"mode\":\"" << r.mode << "\",\"stock\":" << r.st.stock
           << ",\"spilled\":" << r.st.spilled << ",\"unmet\":" << r.st.unmet
           << ",\"steps\":" << r.st.steps << ",\"depleted\":" << (r.st.depleted ? "true" : "false")
           << ",\"dep_time\":\"" << (r.st.depleted ? r.st.dep_time.str() : "") << "\"}"
           << (i + 1 < results.size() ? "," : "") << "\n";
    }
    js << "  ],\n";
    js << "  \"reference_check\": {\"mismatches\": " << mismatches << ", \"messages\": [";
    for (size_t i = 0; i < mismatch_msgs.size(); ++i) {
        js << "\"" << esc(mismatch_msgs[i]) << "\"" << (i + 1 < mismatch_msgs.size() ? "," : "");
    }
    js << "]},\n";
    js << "  \"first_divergence_sweep_update<365\": {\n";
    {
        size_t ii = 0;
        for (auto& kv : sweep) {
            auto& d = kv.second;
            js << "    \"" << esc(kv.first) << "\": {\"differ\":" << (d.differ ? "true" : "false")
               << ",\"field\":\"" << esc(d.field) << "\",\"stepped\":\"" << esc(d.stepped_val)
               << "\",\"event\":\"" << esc(d.event_val) << "\",\"horizon\":\"" << esc(d.horizon) << "\"}"
               << (++ii < sweep.size() ? "," : "") << "\n";
        }
    }
    js << "  },\n";
    js << "  \"first_any_divergence_including_steps\": {\n";
    {
        size_t ii = 0;
        for (auto& kv : sweep_any) {
            auto& d = kv.second;
            js << "    \"" << esc(kv.first) << "\": {\"differ\":" << (d.differ ? "true" : "false")
               << ",\"field\":\"" << esc(d.field) << "\",\"stepped\":\"" << esc(d.stepped_val)
               << "\",\"event\":\"" << esc(d.event_val) << "\",\"horizon\":\"" << esc(d.horizon) << "\"}"
               << (++ii < sweep_any.size() ? "," : "") << "\n";
        }
    }
    js << "  }";
    if (bench) {
        js << ",\n  \"benchmark_ms\": {\n";
        size_t ii = 0;
        for (auto& kv : bench_ms) {
            js << "    \"" << esc(kv.first) << "\": {\"median\":" << kv.second[0]
               << ",\"min\":" << kv.second[1] << ",\"max\":" << kv.second[2] << "}"
               << (++ii < bench_ms.size() ? "," : "") << "\n";
        }
        js << "  }\n";
    } else {
        js << "\n";
    }
    js << "}\n";

    std::string out = js.str();
    if (!outpath.empty()) {
        FILE* f = fopen(outpath.c_str(), "wb");
        if (!f) { perror("fopen"); return 1; }
        fwrite(out.data(), 1, out.size(), f);
        fclose(f);
    }
    fputs(out.c_str(), stdout);
    return mismatches ? 2 : 0;
}
