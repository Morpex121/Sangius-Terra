// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_econ.hpp
// Life/Death empire economy and demography model (MODEL_ONLY, integer fixed
// point). Conservation ledger: resources = initial + produced - consumed -
// losses; deficits are recorded, never silently invented, nothing goes negative.
#pragma once
#include "world_core.hpp"

namespace w7 {

struct EmpireParams {
    i64 biomass_gain_milli = 0;   // per day production, units*1000
    i64 stone_gain = 0;           // per day, units
    i64 consume_milli = 0;        // per population unit per day, units*1000
    i64 birth_milli = 0;          // per population unit per day, units*1000
    i64 death_milli = 0;          // per population unit per day, units*1000
};

struct Empire {
    std::string name;
    bool is_life = true;
    i64 biomass = 0, stone = 0, population = 0;
    i64 biomass_produced = 0, stone_produced = 0;
    i64 biomass_consumed = 0, stone_consumed = 0;
    i64 birth_total = 0, death_total = 0;
    i64 deficit_days = 0, deficit_units = 0;
    i64 days = 0;
};

inline EmpireParams params_for_seed(u64 seed, bool life) {
    EmpireParams p;
    u64 s = mix64(seed ^ (life ? 0xA11CEull : 0xDEADull));
    auto next = [&s]() { s = mix64(s + 0x2545f4914f6cdd1dull); return s; };
    if (life) {
        p.biomass_gain_milli = 800 + static_cast<i64>(next() % 900);
        p.stone_gain = 0 + static_cast<i64>(next() % 6);
        p.consume_milli = 300 + static_cast<i64>(next() % 400);
        p.birth_milli = 12 + static_cast<i64>(next() % 18);
        p.death_milli = 4 + static_cast<i64>(next() % 10);
    } else {
        p.biomass_gain_milli = 200 + static_cast<i64>(next() % 500);
        p.stone_gain = 5 + static_cast<i64>(next() % 14);
        p.consume_milli = 250 + static_cast<i64>(next() % 450);
        p.birth_milli = 5 + static_cast<i64>(next() % 12);
        p.death_milli = 6 + static_cast<i64>(next() % 14);
    }
    return p;
}

// One day of the model. Order: production, consumption (clamped at zero with
// explicit deficit accounting), then demography (births, deaths, clamped >= 0).
inline void econ_day(Empire& e, const EmpireParams& p) {
    e.days += 1;

    i64 bio_gain = (p.biomass_gain_milli >= 0) ? p.biomass_gain_milli / 1000 : 0;
    i64 stone_gain = (p.stone_gain >= 0) ? p.stone_gain : 0;
    e.biomass = sat_add(e.biomass, bio_gain);
    e.biomass_produced = sat_add(e.biomass_produced, bio_gain);
    e.stone = sat_add(e.stone, stone_gain);
    e.stone_produced = sat_add(e.stone_produced, stone_gain);

    i64 demand = (e.population > 0 && p.consume_milli > 0)
                     ? sat_mul(e.population, p.consume_milli) / 1000
                     : 0;
    i64 demand_stone = demand / 4;
    i64 taken_bio = std::min(demand, e.biomass);
    i64 taken_stone = std::min(demand_stone, e.stone);
    i64 shortfall = (demand - taken_bio) + (demand_stone - taken_stone);
    if (shortfall > 0) {
        e.deficit_days += 1;
        e.deficit_units = sat_add(e.deficit_units, shortfall);
    }
    e.biomass -= taken_bio;
    e.stone -= taken_stone;
    e.biomass_consumed = sat_add(e.biomass_consumed, taken_bio);
    e.stone_consumed = sat_add(e.stone_consumed, taken_stone);

    if (e.population > 0) {
        i64 births = sat_mul(e.population, p.birth_milli) / 1000;
        i64 deaths = sat_mul(e.population, p.death_milli) / 1000;
        // Starvation adds deaths proportional to the unmet shortfall.
        if (shortfall > 0) deaths = sat_add(deaths, std::min(e.population, shortfall / 2));
        e.population = sat_add(e.population, births);
        e.population = sat_add(e.population, -std::min(deaths, e.population));
        e.birth_total = sat_add(e.birth_total, births);
        e.death_total = sat_add(e.death_total, deaths);
    }
}

inline void econ_run(Empire& e, const EmpireParams& p, i64 days) {
    for (i64 d = 0; d < days; ++d) econ_day(e, p);
}

// Conservation invariant: initial + produced - consumed == current (clamped at
// zero) and no negative stock. Returns empty string when ok.
inline std::string econ_check_conservation(const Empire& e, i64 bio0, i64 stone0) {
    if (e.biomass < 0) return "NEGATIVE_BIOMASS";
    if (e.stone < 0) return "NEGATIVE_STONE";
    if (e.population < 0) return "NEGATIVE_POP";
    if (sat_add(sat_add(bio0, e.biomass_produced), -e.biomass_consumed) != e.biomass) return "BIO_BALANCE";
    if (sat_add(sat_add(stone0, e.stone_produced), -e.stone_consumed) != e.stone) return "STONE_BALANCE";
    return "";
}

} // namespace w7
