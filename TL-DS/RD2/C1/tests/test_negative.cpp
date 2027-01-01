// Negative control: runs a deliberately WRONG variant (tests/world_step_buggy.hpp, a copy of
// the header with two injected defects: (A) event-driven applies the grant AFTER the post-event
// segment, (B) stepped simulation drops the grant when H == event instant) and checks that the
// expected correct values from the clean model are NOT reproduced.  Expected outcome: bugs
// detected on every injected case (this test PASSES when the bugs are caught).
#include "world_econ.hpp"
#include "world_step_buggy.hpp"
#include <cstdio>
#include <string>
using namespace c1;

struct Expect { const char* name; int64_t Hn, Hd; const char* mode; int64_t stock; int64_t spilled; int64_t unmet; int64_t steps; bool dep; const char* dep_t; };

int main() {
    Params p1 = scenario_S1();
    Params p3 = scenario_S3();
    // correct values taken from the clean run (RESULTS/vectors_check.json)
    Expect cases[] = {
        {"S1 H=183 boundary", 183, 1, "event",   2500, 0, 4980, 3, true, "100"},
        {"S1 H=183 boundary", 183, 1, "stepped", 2500, 0, 4980, 183, true, "100"},
        {"S1 H=365",          365, 1, "event",  12000, 1420, 4980, 5, true, "100"},
        {"S1 H=365",          365, 1, "stepped",12000, 1420, 4980, 365, true, "100"},
        {"S1 H=1",              1, 1, "event",   5940, 0, 0, 1, false, ""},
        // S3 at H=200 exposes the grant-order bug: correct 10600 (cap 12000 reached at T,
        // then 17.5 d * -80), buggy 12000 (clamped after a late grant, spill 750 not 2150).
        {"S3 H=200",          200, 1, "event",  10600, 0, 0, 3, false, ""},
        {"S3 H=182.5",        365, 2, "event", 12000, 2150, 0, 2, false, ""},
    };
    int caught = 0, total = 0;
    for (auto& c : cases) {
        const Params& p = (std::string(c.name).rfind("S3", 0) == 0) ? p3 : p1;
        Rat H(c.Hn, c.Hd);
        RegionState s = (std::string(c.mode) == "event")
            ? event_sim(p, H)
            : stepped_sim(p, H);
        bool ok = (s.stock == c.stock) && (s.spilled == c.spilled) && (s.unmet == c.unmet) && (s.steps == c.steps)
                  && (s.depleted == c.dep) && ((s.depleted ? s.dep_time.str() : std::string("")) == c.dep_t);
        ++total;
        if (!ok) ++caught;
        printf("%-20s %-8s expected(stock=%lld,spill=%lld,unmet=%lld,steps=%lld,dep=%d,dep_t=%s) got(stock=%lld,spill=%lld,unmet=%lld,steps=%lld,dep=%d,dep_t=%s) -> %s\n",
               c.name, c.mode, (long long)c.stock, (long long)c.spilled, (long long)c.unmet, (long long)c.steps, (int)c.dep, c.dep_t,
               (long long)s.stock, (long long)s.spilled, (long long)s.unmet, (long long)s.steps, (int)s.depleted,
               s.depleted ? s.dep_time.str().c_str() : "",
               ok ? "NOT_DETECTED" : "BUG_DETECTED");
    }
    printf("negative_control: %d/%d cases show injected bug (expected: >0)\n", caught, total);
    return caught > 0 ? 0 : 1;
}
