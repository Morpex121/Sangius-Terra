// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_step.hpp
// Event-driven vs fixed-step comparison on the same horizon. The daily
// recurrence is integer, so batching a gap of N days with no events must give
// exactly the same state as stepping N days one by one.
#pragma once
#include "world_core.hpp"

namespace w7 {

struct SimState {
    i64 day = 0;
    i64 resource = 0;
    i64 population = 0;
    i64 produced = 0;
    i64 consumed = 0;
    i64 deficits = 0;
    i64 events_applied = 0;
};

struct SimRates {
    i64 produce_per_day = 0;
    i64 consume_milli_per_pop = 0; // units*1000 consumed per population unit per day
    i64 growth_milli = 0;          // population births per 1000 pop per day
};

inline void sim_day(SimState& s, const SimRates& r) {
    s.day += 1;
    s.resource = sat_add(s.resource, r.produce_per_day);
    s.produced = sat_add(s.produced, r.produce_per_day);
    i64 demand = (r.consume_milli_per_pop >= 0)
                     ? (s.population > 0 ? sat_mul(s.population, r.consume_milli_per_pop) / 1000 : 0)
                     : 0;
    i64 eaten = demand;
    if (eaten > s.resource) { s.deficits = sat_add(s.deficits, eaten - s.resource); eaten = s.resource; }
    s.resource = sat_add(s.resource, -eaten);
    s.consumed = sat_add(s.consumed, eaten);
    i64 births = sat_mul(s.population, r.growth_milli) / 1000;
    s.population = sat_add(s.population, births);
}

inline void advance_days(SimState& s, const SimRates& r, i64 days) {
    for (i64 d = 0; d < days; ++d) sim_day(s, r);
}

// A scheduled event: at day `at`, apply `delta_resource` (+/-) to the state.
struct SimEvent {
    i64 at = 0;
    u64 id = 0;
    i64 delta_resource = 0;
    std::string kind = "shock";
};

inline void apply_sim_event(SimState& s, const SimEvent& e) {
    s.resource = sat_add(s.resource, e.delta_resource);
    if (e.delta_resource > 0) s.produced = sat_add(s.produced, e.delta_resource);
    else s.consumed = sat_add(s.consumed, -e.delta_resource);
    s.events_applied++;
}

inline std::vector<SimEvent> normalize_events(std::vector<SimEvent> evs) {
    std::sort(evs.begin(), evs.end(), [](const SimEvent& a, const SimEvent& b) {
        if (a.at != b.at) return a.at < b.at;
        return a.id < b.id;
    });
    // De-duplicate by id (idempotent event log).
    std::vector<SimEvent> out;
    for (const auto& e : evs) {
        bool dup = false;
        for (const auto& o : out) if (o.id == e.id) { dup = true; break; }
        if (!dup) out.push_back(e);
    }
    return out;
}

// Fixed step: one day at a time, event applied at the start of its day.
inline SimState run_fixed_step(SimState s, const SimRates& r, i64 horizon, std::vector<SimEvent> evs) {
    evs = normalize_events(std::move(evs));
    std::size_t ei = 0;
    for (i64 d = 1; d <= horizon; ++d) {
        while (ei < evs.size() && evs[ei].at == d) { apply_sim_event(s, evs[ei]); ++ei; }
        sim_day(s, r);
    }
    s.day = std::max(s.day, horizon);
    return s;
}

// Event driven: jump to the next event day, advance the gap in one batch, apply
// event(s), repeat; then advance the remaining tail. Must match run_fixed_step.
inline SimState run_event_driven(SimState s, const SimRates& r, i64 horizon, std::vector<SimEvent> evs) {
    evs = normalize_events(std::move(evs));
    i64 cur = 0;
    std::size_t i = 0;
    while (i < evs.size()) {
        i64 day = evs[i].at;
        if (day > horizon) break;
        if (day < 1) day = 1;
        if (day > cur) advance_days(s, r, day - 1 - cur);
        // all events of the same day are applied before that day's recurrence,
        // exactly as in run_fixed_step
        while (i < evs.size() && evs[i].at <= day && evs[i].at <= horizon) {
            apply_sim_event(s, evs[i]);
            ++i;
        }
        sim_day(s, r);
        cur = day;
    }
    if (cur < horizon) advance_days(s, r, horizon - cur);
    s.day = std::max(s.day, horizon);
    return s;
}

inline std::string sim_summary(const SimState& s) {
    return "day=" + i64s(s.day) + " res=" + i64s(s.resource) + " pop=" + i64s(s.population) +
           " prod=" + i64s(s.produced) + " cons=" + i64s(s.consumed) + " def=" + i64s(s.deficits) +
           " ev=" + i64s(s.events_applied);
}

inline bool sim_equal(const SimState& a, const SimState& b) {
    return a.day == b.day && a.resource == b.resource && a.population == b.population &&
           a.produced == b.produced && a.consumed == b.consumed && a.deficits == b.deficits &&
           a.events_applied == b.events_applied;
}

} // namespace w7
