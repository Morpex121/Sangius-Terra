"""Aggregated social/economic model of Life and Death empires.

Physical truth (persons, grain kg, fuel J) is updated only through explicit flows.
Social indices are dimensionless ESTIMATE outputs computed from physical observables.
No per-NPC loop: cost per day is O(provinces), independent of population.
"""
from __future__ import annotations

import copy
import math

from .canonical import blake2b_hex, canonical_json, state_hash
from . import faults

MASK64 = (1 << 64) - 1
HORIZON_DAYS = 3650
PROVINCES_PER_EMPIRE = 4
ENSEMBLE_SEEDS = list(range(1000, 1032))

ARCHETYPES = {
    "life": {
        "land_ha": 500.0, "yield_kg_ha_day": 18.0, "need_grain_kg_person_day": 0.60,
        "fuel_need_j_person_day": 2.5e6, "fuel_yield_j_ha_day": 8.0e7,
        "birth_rate_day": 0.00038, "death_base_day": 0.00010, "spoilage_rate": 0.0004,
        "shock_sigma": 0.050, "rho": 0.75, "labor_ref_persons": 5000.0,
        "grain_reserve_days": 6.0, "fuel_reserve_days": 5.0, "initial_pop": 12000.0,
        "initial_grain_range": (9000.0, 19000.0), "initial_fuel_factor": (2.0, 4.5),
        "shock_hazard_per_day": 0.0018, "shock_duration_days": (240, 960),
        "shock_severity_range": (0.20, 0.80),
        "legit_bias": 0.12, "fear_bias": -0.03, "zeal_bias": 0.06,
    },
    "death": {
        "land_ha": 500.0, "yield_kg_ha_day": 18.2, "need_grain_kg_person_day": 0.62,
        "fuel_need_j_person_day": 3.2e6, "fuel_yield_j_ha_day": 8.2e7,
        "birth_rate_day": 0.00065, "death_base_day": 0.00013, "spoilage_rate": 0.0007,
        "shock_sigma": 0.080, "rho": 0.74, "labor_ref_persons": 5000.0,
        "grain_reserve_days": 5.0, "fuel_reserve_days": 4.0, "initial_pop": 12000.0,
        "initial_grain_range": (6000.0, 14000.0), "initial_fuel_factor": (1.5, 3.5),
        "shock_hazard_per_day": 0.0018, "shock_duration_days": (240, 960),
        "shock_severity_range": (0.20, 0.80),
        "legit_bias": 0.02, "fear_bias": 0.14, "zeal_bias": 0.04,
    },
}

STARVATION_DEATH_COEFF = 0.10
FUEL_DEATH_COEFF = 0.04
SOCIAL_KEYS = ("legitimacy", "cohesion", "fear", "zeal", "unrest", "admin_capacity")


def _clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


class SplitMix64:
    __slots__ = ("state",)

    def __init__(self, seed: str):
        self.state = int(blake2b_hex("soc\x1f" + seed, 8), 16)

    def next_u64(self) -> int:
        self.state = (self.state + 0x9E3779B97F4A7C15) & MASK64
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK64
        return (z ^ (z >> 31)) & MASK64

    def uniform(self) -> float:
        return (self.next_u64() >> 11) / float(1 << 53)

    def approx_normal(self) -> float:
        return (self.uniform() + self.uniform() + self.uniform() - 1.5) * 2.0


def _new_province(arch: str, seed: int, pidx: int) -> dict:
    P = ARCHETYPES[arch]
    rng = SplitMix64(f"{seed}\x1f{arch}\x1finit\x1f{pidx}")
    pop = P["initial_pop"] * (0.95 + 0.10 * rng.uniform())
    lo, hi = P["initial_grain_range"]
    grain = lo + (hi - lo) * rng.uniform()
    flo, fhi = P["initial_fuel_factor"]
    fuel = pop * P["fuel_need_j_person_day"] * (flo + (fhi - flo) * rng.uniform())
    return {
        "id": f"{arch}_p{pidx}",
        "archetype": arch,
        "idx": pidx,
        "population": pop,
        "grain_kg": grain,
        "fuel_j": fuel,
        "land_ha": P["land_ha"],
        "weather": 1.0,
        "rng": SplitMix64(f"{seed}\x1f{arch}\x1fweather\x1f{pidx}"),
        "last_nutrition": 1.0,
        "last_fuel_ratio": 1.0,
        "last_births": 0.0,
        "last_deaths": 0.0,
        "received_transfer": False,
        "ledger": {
            "initial_grain_kg": grain, "harvest_grain_kg": 0.0, "transfer_in_grain_kg": 0.0,
            "transfer_out_grain_kg": 0.0, "spoilage_grain_kg": 0.0, "consumed_grain_kg": 0.0,
            "initial_fuel_j": fuel, "harvest_fuel_j": 0.0, "spoilage_fuel_j": 0.0,
            "consumed_fuel_j": 0.0, "initial_pop": pop, "births_persons": 0.0, "deaths_persons": 0.0,
        },
        "estimates": {
            "legitimacy": 0.62 if arch == "life" else 0.55,
            "cohesion": 0.62 if arch == "life" else 0.58,
            "fear": 0.25 if arch == "life" else 0.38,
            "zeal": 0.52 if arch == "life" else 0.50,
            "unrest": 0.30 if arch == "life" else 0.34,
            "admin_capacity": 0.60 if arch == "life" else 0.64,
        },
    }


def _update_weather(prov: dict, P: dict) -> float:
    z = prov["rng"].approx_normal()
    w = 1.0 + P["rho"] * (prov["weather"] - 1.0) + P["shock_sigma"] * z
    w = _clamp(w, 0.55, 1.30)
    prov["weather"] = w
    return w


def _transfer_policy(provinces: list[dict], arch: str, day: int, transfers: list[dict],
                     transfer_stats: dict) -> None:
    P = ARCHETYPES[arch]
    need = P["need_grain_kg_person_day"]
    reserve_days = P["grain_reserve_days"]
    # Recipients: provinces below grain reserve whose previous social estimate signals distress.
    for rec in sorted(provinces, key=lambda p: p["grain_kg"] / max(1.0, p["population"] * need)):
        reserve = rec["population"] * need * reserve_days
        if rec["grain_kg"] >= reserve:
            continue
        est = rec["estimates"]
        if not (est["unrest"] >= 0.40 or est["legitimacy"] <= 0.50):
            continue
        deficit = reserve - rec["grain_kg"]
        donors = [d for d in provinces if d is not rec]
        if not donors:
            continue
        donor = max(donors, key=lambda d: (d["grain_kg"] - d["population"] * need * reserve_days, -d["idx"]))
        donor_reserve = donor["population"] * need * reserve_days
        available = max(0.0, donor["grain_kg"] - donor_reserve)
        amount = min(deficit, available, 3000.0)
        if amount > 1e-6:
            if faults.is_fault("society_inject_grain"):
                # Mutant: recipient receives grain without donor debit (creates mass).
                rec["grain_kg"] += amount
                rec["ledger"]["transfer_in_grain_kg"] += amount
            else:
                donor["grain_kg"] -= amount
                donor["ledger"]["transfer_out_grain_kg"] += amount
                rec["grain_kg"] += amount
                rec["ledger"]["transfer_in_grain_kg"] += amount
            rec["received_transfer"] = True
            transfers.append({"day": day, "from": donor["id"], "to": rec["id"], "amount_kg": amount})
            transfer_stats["count"] += 1
            transfer_stats["total_kg"] += amount
            # Rolling deterministic hash for physical state identity.
            h = int(blake2b_hex(f"tr\x1f{day}\x1f{donor['id']}\x1f{rec['id']}\x1f{amount:.12g}", 8), 16)
            transfer_stats["hash"] = (transfer_stats["hash"] * 1000003 ^ h) & MASK64


def _update_social(prov: dict, P: dict, arch: str, weight_scale: float) -> None:
    est = prov["estimates"]
    nutrition = prov["last_nutrition"]
    fuel_ratio = prov["last_fuel_ratio"]
    pop = max(1.0, prov["population"])
    need = P["need_grain_kg_person_day"]
    grain_months = prov["grain_kg"] / max(1.0, pop * need * 30.0)
    death_pressure = (prov["last_deaths"] / pop) * 100.0
    received = 0.05 if prov["received_transfer"] else 0.0
    obs_scale = weight_scale
    if arch == "life":
        legit_target = (0.52 + P["legit_bias"]
                        + obs_scale * (0.35 * (nutrition - 0.7) + 0.15 * (fuel_ratio - 0.7)
                                       + 0.10 * math.tanh((grain_months - 1.0) * 2.0) + received))
        fear_target = (0.15 + P["fear_bias"]
                       + obs_scale * (0.20 * (1.0 - fuel_ratio) + 0.15 * (1.0 - nutrition)
                                      + 0.02 * max(0.0, death_pressure)))
        zeal_target = 0.45 + P["zeal_bias"] + obs_scale * (0.15 * (nutrition - 0.6) + received)
        cohesion_target = (0.50 + obs_scale * (0.25 * nutrition + 0.15 * fuel_ratio
                                               + received - 0.15 * est["unrest"]))
        admin_target = _clamp(0.95 * est["admin_capacity"] + 0.05 * (1.0 - max(0.0, pop / 60000.0 - 0.7)), 0.0, 1.0)
    else:
        legit_target = (0.40 + P["legit_bias"]
                        + obs_scale * (0.25 * (fuel_ratio - 0.7) + 0.15 * (nutrition - 0.7)
                                       + 0.18 * est["fear"] - 0.10 * est["unrest"]
                                       + 0.05 * received + 0.04 * (1.0 if nutrition < 0.85 else 0.0)))
        fear_target = (0.28 + P["fear_bias"]
                       + obs_scale * (0.20 * (1.0 - fuel_ratio) + 0.15 * (1.0 - nutrition)
                                      + 0.02 * max(0.0, death_pressure)))
        zeal_target = 0.46 + P["zeal_bias"] + obs_scale * (0.12 * (nutrition - 0.6) + 0.08 * est["fear"])
        cohesion_target = (0.48 + obs_scale * (0.20 * nutrition + 0.15 * fuel_ratio
                                               + 0.10 * est["fear"] + received - 0.12 * est["unrest"]))
        admin_target = _clamp(0.95 * est["admin_capacity"] + 0.05 * (1.0 - max(0.0, pop / 60000.0 - 0.7)), 0.0, 1.0)
    est["legitimacy"] = _clamp(0.90 * est["legitimacy"] + 0.10 * legit_target, 0.0, 1.0)
    est["fear"] = _clamp(0.90 * est["fear"] + 0.10 * fear_target, 0.0, 1.0)
    est["zeal"] = _clamp(0.92 * est["zeal"] + 0.08 * zeal_target, 0.0, 1.0)
    est["cohesion"] = _clamp(0.88 * est["cohesion"] + 0.12 * cohesion_target, 0.0, 1.0)
    est["admin_capacity"] = admin_target
    unrest_target = (1.0 - 0.55 * est["legitimacy"] - 0.35 * nutrition + 0.25 * est["fear"]
                     + 0.10 * (1.0 - est["cohesion"]))
    est["unrest"] = _clamp(0.85 * est["unrest"] + 0.15 * unrest_target, 0.0, 1.0)


def run_empire(arch: str, seed: int, horizon_days: int = HORIZON_DAYS,
               policy_feedback: bool = True, social_weight_scale: float = 1.0,
               pop_scale: float = 1.0) -> dict:
    P = ARCHETYPES[arch]
    provinces = [_new_province(arch, seed, i) for i in range(PROVINCES_PER_EMPIRE)]
    if pop_scale != 1.0:
        # Cost probe only: scale population and land together, preserving per-capita flows.
        for pr in provinces:
            pr["population"] *= pop_scale
            pr["land_ha"] *= pop_scale
            pr["grain_kg"] *= pop_scale
            pr["fuel_j"] *= pop_scale
            pr["ledger"]["initial_grain_kg"] *= pop_scale
            pr["ledger"]["initial_fuel_j"] *= pop_scale
            pr["ledger"]["initial_pop"] *= pop_scale
    transfers: list[dict] = []
    transfer_stats = {"count": 0, "total_kg": 0.0, "hash": 1469598103934665603}
    shock_rng = SplitMix64(f"{seed}\x1f{arch}\x1fempire_shock")
    shock_left = 0
    shock_sev = 0.0
    shocks_started = 0
    shock_days_total = 0
    op_count = 0
    day = 0
    for day in range(horizon_days):
        # Empire-wide exogenous shock: Life = drought/blight, Death = cold/fuel crisis.
        if shock_left <= 0:
            if shock_rng.uniform() < P["shock_hazard_per_day"]:
                dlo, dhi = P["shock_duration_days"]
                slo, shi = P["shock_severity_range"]
                shock_left = int(dlo + shock_rng.uniform() * (dhi - dlo))
                u = shock_rng.uniform()
                shock_sev = slo + (shi - slo) * (u * u)
                shocks_started += 1
            else:
                shock_sev = 0.0
        if shock_sev > 0.0:
            shock_days_total += 1
            shock_left -= 1
        for pr in provinces:
            op_count += 1
            # 1) weather + harvest (physical source)
            w = _update_weather(pr, P)
            if arch == "life":
                grain_shock = 1.0 - shock_sev
                fuel_shock = 1.0 - 0.5 * shock_sev
                fuel_need_mult = 1.0
            else:
                grain_shock = 1.0 - 0.5 * shock_sev
                fuel_shock = 1.0 - shock_sev
                fuel_need_mult = 1.0 + 0.5 * shock_sev
            labor_factor = _clamp(pr["population"] / P["labor_ref_persons"], 0.35, 1.0)
            harvest_grain = pr["land_ha"] * P["yield_kg_ha_day"] * w * labor_factor * grain_shock
            harvest_fuel = pr["land_ha"] * P["fuel_yield_j_ha_day"] * w * labor_factor * fuel_shock
            pr["grain_kg"] += harvest_grain
            pr["fuel_j"] += harvest_fuel
            L = pr["ledger"]
            L["harvest_grain_kg"] += harvest_grain
            L["harvest_fuel_j"] += harvest_fuel
            # 2) spoilage (explicit sink)
            spoil_g = pr["grain_kg"] * P["spoilage_rate"]
            spoil_f = pr["fuel_j"] * 0.0002
            pr["grain_kg"] -= spoil_g
            pr["fuel_j"] -= spoil_f
            L["spoilage_grain_kg"] += spoil_g
            L["spoilage_fuel_j"] += spoil_f
            pr["received_transfer"] = False
        # 3) explicit policy transfers between provinces (social estimates may trigger only this path)
        if policy_feedback:
            _transfer_policy(provinces, arch, day, transfers, transfer_stats)
        for pr in provinces:
            # 4) consumption and physical population dynamics
            L = pr["ledger"]
            need_grain = pr["population"] * P["need_grain_kg_person_day"]
            take_grain = min(need_grain, pr["grain_kg"]) if need_grain > 0 else 0.0
            pr["grain_kg"] -= take_grain
            L["consumed_grain_kg"] += take_grain
            nutrition = (take_grain / need_grain) if need_grain > 0 else 1.0
            need_fuel = pr["population"] * P["fuel_need_j_person_day"] * (fuel_need_mult if arch == "death" else 1.0)
            take_fuel = min(need_fuel, pr["fuel_j"]) if need_fuel > 0 else 0.0
            pr["fuel_j"] -= take_fuel
            L["consumed_fuel_j"] += take_fuel
            fuel_ratio = (take_fuel / need_fuel) if need_fuel > 0 else 1.0
            pr["last_nutrition"] = nutrition
            pr["last_fuel_ratio"] = fuel_ratio
            pop = pr["population"]
            birth_factor = _clamp((0.7 * nutrition + 0.3 * fuel_ratio - 0.35) / 0.65, 0.0, 1.5)
            births = pop * P["birth_rate_day"] * birth_factor
            death_rate = (P["death_base_day"] + STARVATION_DEATH_COEFF * max(0.0, 1.0 - nutrition)
                          + FUEL_DEATH_COEFF * max(0.0, 1.0 - fuel_ratio))
            deaths = min(pop, pop * death_rate)
            pr["population"] = max(0.0, pop + births - deaths)
            L["births_persons"] += births
            L["deaths_persons"] += deaths
            pr["last_births"] = births
            pr["last_deaths"] = deaths
            # 5) social estimates (ESTIMATE outputs; do not alter physical state)
            _update_social(pr, P, arch, social_weight_scale)
    # ledger closure per province
    worst = 0.0
    min_stock = 0.0
    for pr in provinces:
        L = pr["ledger"]
        g_pred = (L["initial_grain_kg"] + L["harvest_grain_kg"] + L["transfer_in_grain_kg"]
                  - L["transfer_out_grain_kg"] - L["spoilage_grain_kg"] - L["consumed_grain_kg"])
        g_scale = max(1.0, abs(L["initial_grain_kg"]) + L["harvest_grain_kg"] + L["consumed_grain_kg"])
        f_pred = (L["initial_fuel_j"] + L["harvest_fuel_j"] - L["spoilage_fuel_j"] - L["consumed_fuel_j"])
        f_scale = max(1.0, abs(L["initial_fuel_j"]) + L["harvest_fuel_j"] + L["consumed_fuel_j"])
        p_pred = L["initial_pop"] + L["births_persons"] - L["deaths_persons"]
        p_scale = max(1.0, L["initial_pop"] + L["births_persons"])
        worst = max(worst, abs(g_pred - pr["grain_kg"]) / g_scale,
                    abs(f_pred - pr["fuel_j"]) / f_scale,
                    abs(p_pred - pr["population"]) / p_scale)
        min_stock = min(min_stock, pr["grain_kg"], pr["fuel_j"], pr["population"])
    # Empire-level balance: internal transfers cancel, so source/sink remainders must match stocks.
    g_initial = sum(pr["ledger"]["initial_grain_kg"] for pr in provinces)
    g_harvest = sum(pr["ledger"]["harvest_grain_kg"] for pr in provinces)
    g_spoil = sum(pr["ledger"]["spoilage_grain_kg"] for pr in provinces)
    g_cons = sum(pr["ledger"]["consumed_grain_kg"] for pr in provinces)
    g_actual = sum(pr["grain_kg"] for pr in provinces)
    g_emp_pred = g_initial + g_harvest - g_spoil - g_cons
    empire_grain_residual = abs(g_emp_pred - g_actual) / max(1.0, g_initial + g_harvest + g_cons)
    f_initial = sum(pr["ledger"]["initial_fuel_j"] for pr in provinces)
    f_harvest = sum(pr["ledger"]["harvest_fuel_j"] for pr in provinces)
    f_spoil = sum(pr["ledger"]["spoilage_fuel_j"] for pr in provinces)
    f_cons = sum(pr["ledger"]["consumed_fuel_j"] for pr in provinces)
    f_actual = sum(pr["fuel_j"] for pr in provinces)
    empire_fuel_residual = abs(f_initial + f_harvest - f_spoil - f_cons - f_actual) / max(1.0, f_initial + f_harvest + f_cons)
    worst = max(worst, empire_grain_residual, empire_fuel_residual)
    estimates_mean = {k: sum(pr["estimates"][k] for pr in provinces) / len(provinces) for k in SOCIAL_KEYS}
    estimates_min = min(pr["estimates"][k] for pr in provinces for k in SOCIAL_KEYS)
    estimates_max = max(pr["estimates"][k] for pr in provinces for k in SOCIAL_KEYS)
    initial_pop = sum(pr["ledger"]["initial_pop"] for pr in provinces)
    final_pop = sum(pr["population"] for pr in provinces)
    ratio = final_pop / initial_pop if initial_pop > 0 else 0.0
    outcome = "collapse" if ratio < 0.5 else ("thrive" if ratio > 1.05 else "survive_stagnant")
    physical = {
        "initial_population": initial_pop,
        "final_population": final_pop,
        "final_grain_kg": sum(pr["grain_kg"] for pr in provinces),
        "final_fuel_j": sum(pr["fuel_j"] for pr in provinces),
        "population_ratio": ratio,
        "outcome": outcome,
        "ledger_residual_rel": worst,
        "empire_grain_residual_rel": empire_grain_residual,
        "empire_fuel_residual_rel": empire_fuel_residual,
        "min_stock": min_stock,
        "op_count": op_count,
        "transfer_count": transfer_stats["count"],
        "transfer_total_kg": transfer_stats["total_kg"],
        "transfer_hash": transfer_stats["hash"],
        "shocks_started": shocks_started,
        "shock_days": shock_days_total,
        "province_final": [[pr["id"], pr["population"], pr["grain_kg"], pr["fuel_j"], pr["land_ha"]]
                           for pr in provinces],
    }
    physical["physical_hash"] = state_hash(physical)
    return {
        "archetype": arch, "seed": seed, "horizon_days": horizon_days,
        "physical": physical,
        "social_estimates": {
            "kind": "ESTIMATE",
            "mean": estimates_mean,
            "min": estimates_min,
            "max": estimates_max,
            "uncertainty_note": "aggregated estimate; ensemble spread reported separately in run_ensemble",
        },
        "transfers": transfers,
    }


def run_ensemble(seeds: list[int] = ENSEMBLE_SEEDS, horizon_days: int = HORIZON_DAYS) -> dict:
    summary = {}
    for arch in ("life", "death"):
        outcomes = {"collapse": 0, "thrive": 0, "survive_stagnant": 0}
        worst_ledger = 0.0
        min_stock = 0.0
        final_pops = []
        final_grain = []
        final_fuel = []
        est_series = {k: [] for k in SOCIAL_KEYS}
        for seed in seeds:
            r = run_empire(arch, seed, horizon_days)
            ph = r["physical"]
            outcomes[ph["outcome"]] += 1
            worst_ledger = max(worst_ledger, ph["ledger_residual_rel"])
            min_stock = min(min_stock, ph["min_stock"])
            final_pops.append(ph["final_population"])
            final_grain.append(ph["final_grain_kg"])
            final_fuel.append(ph["final_fuel_j"])
            for k in SOCIAL_KEYS:
                est_series[k].append(r["social_estimates"]["mean"][k])
        n = len(seeds)
        mean_est = {}
        std_est = {}
        for k in SOCIAL_KEYS:
            vals = est_series[k]
            mu = sum(vals) / n
            var = sum((v - mu) ** 2 for v in vals) / n
            mean_est[k] = mu
            std_est[k] = math.sqrt(var)
        summary[arch] = {
            "outcomes": outcomes,
            "seeds": n,
            "physical_truth": {
                "final_population_min": min(final_pops), "final_population_max": max(final_pops),
                "final_grain_kg_min": min(final_grain), "final_grain_kg_max": max(final_grain),
                "final_fuel_j_min": min(final_fuel), "final_fuel_j_max": max(final_fuel),
                "worst_ledger_residual_rel": worst_ledger,
                "min_stock": min_stock,
            },
            "social_estimates": {
                "kind": "ESTIMATE",
                "mean_across_seeds": mean_est,
                "std_across_seeds": std_est,
            },
        }
    return {"seeds": list(seeds), "horizon_days": horizon_days, "empires": summary}


def cost_probe(population: float, days: int = HORIZON_DAYS, seed: int = 1000) -> dict:
    """Cost of one empire run at a given population scale (land scaled with population)."""
    scale = population / ARCHETYPES["life"]["initial_pop"]
    r = run_empire("life", seed, days, policy_feedback=True, pop_scale=scale)
    return {"population": population, "days": days, "op_count": r["physical"]["op_count"],
            "ledger_residual_rel": r["physical"]["ledger_residual_rel"],
            "final_population": r["physical"]["final_population"]}
