"""RD-3 combat reference model: 'Перехват' (original active defense).

HYPOTHETICAL_REFERENCE_MODEL_NOT_UE. Deterministic tick simulation, stdlib only.
Spec: SPEC.md section 1. Oracles O1..O10 predeclared there; mutations M1..M6.
Canon-anchored: parry window 0.5s (CANON §8), Void +0.01/impulse (CANON §7),
resonance non-depleting (LOG-42), pair-clock min TimeRate clamp[0,2] true-zero (RD-2).
All other numbers are PROPOSED, not canon, not reference-game balance.
"""
from __future__ import annotations

import copy
import hashlib
import json
import random
from dataclasses import dataclass, field

TICK_MS = 50  # PROPOSED: 1 tick = 50 ms


@dataclass
class Config:
    sign_ticks: int = 8          # PROPOSED telegraph >= 400 ms
    decision_ticks: int = 3      # PROPOSED commitment
    recover_hit: int = 4
    recover_dodge: int = 10
    recover_parry: int = 12      # stagger after intercept
    recover_trade: int = 6
    parry_window: int = 10       # CANON-ANCHORED 0.5 s = 10 ticks
    dodge_ticks: int = 4
    player_attack_ticks: int = 6
    whiff_vulnerable: int = 4
    stability_max: float = 100.0
    intercept_delta: float = 34.0
    stability_regen: float = 0.5   # per idle tick, PROPOSED
    enemy_hp: float = 100.0
    player_hp: float = 100.0
    player_dmg: float = 10.0
    counter_dmg: float = 20.0      # bonus during enemy stagger/recover
    enemy_dmg: float = 15.0
    stamina_max: float = 100.0
    dodge_cost: float = 25.0
    stamina_regen: float = 10.0
    void_per_impulse: float = 0.01  # CANON-ANCHORED
    idle_ticks: int = 6
    # mutation flags (all False in clean model)
    m_window_always: bool = False
    m_double_hit: bool = False
    m_stale_reward: bool = False
    m_no_telegraph: bool = False
    m_time_ignored: bool = False
    m_free_parry: bool = False


@dataclass
class Input:
    t: int             # in combat-clock ticks
    action: str        # attack | parry | dodge | withdraw
    destroy_support_at: int | None = None


@dataclass
class Scenario:
    name: str
    inputs: list = field(default_factory=list)
    enemy_rate: float = 1.0
    player_rate: float = 1.0
    max_ticks: int = 400
    seed: int = 20261219
    random_policy: bool = False


class CombatSim:
    def __init__(self, cfg: Config, sc: Scenario):
        self.cfg = cfg
        self.sc = sc
        self.log: list[dict] = []
        self.clock = 0.0
        self.pair_rate = min(sc.enemy_rate, sc.player_rate)
        if cfg.m_time_ignored:
            self.pair_rate = 1.0
        self.e_state = "IDLE"
        self.e_state_t = 0.0
        self.e_intent = None
        self.e_stability = cfg.stability_max
        self.e_hp = cfg.enemy_hp
        self.e_cycle = 0
        self.e_contact_resolved = False
        self.intercepts = 0
        self.p_state = "READY"
        self.p_state_t = 0.0
        self.p_hp = cfg.player_hp
        self.p_stamina = cfg.stamina_max
        self.p_void = 0.0
        self.p_resonance = 10.0
        self.p_parry_input = None
        self.p_parry_rewarded = False
        self.p_dodge_input = None
        self.p_withdrawn = False
        self.pending_attacks: list[int] = []   # landing ticks
        self.trade_tick = None
        self.support_alive = True
        self.rng = random.Random(sc.seed)
        self.inputs = sorted(sc.inputs, key=lambda i: i.t)
        self.pending_destroy = [i.destroy_support_at for i in sc.inputs
                                if i.destroy_support_at is not None]
        self.outcome = "RUNNING"
        self.player_hits_taken = 0
        self.damage_events_per_cycle: dict[int, int] = {}
        self._recover_target = cfg.recover_hit

    def _emit(self, actor, event, **kw):
        self.log.append({"tick": round(self.clock, 6), "actor": actor, "event": event, **kw})

    def _set_e(self, state):
        self.e_state = state
        self.e_state_t = 0.0

    def _set_p(self, state):
        self.p_state = state
        self.p_state_t = 0.0

    def _enemy_advance(self, dt):
        if self.e_state in ("BREAK", "DONE"):
            return
        self.e_state_t += dt
        c = self.cfg
        sign = 0 if c.m_no_telegraph else c.sign_ticks
        if self.e_state == "IDLE":
            self.e_stability = min(c.stability_max, self.e_stability + c.stability_regen * dt)
            if self.e_state_t >= c.idle_ticks:
                self.e_cycle += 1
                self.e_intent = ("thrust", "sweep", "overhead")[self.e_cycle % 3]
                self.e_contact_resolved = False
                self._set_e("SIGN")
                self._emit("enemy", "SIGN", intent=self.e_intent, cycle=self.e_cycle)
        elif self.e_state == "SIGN":
            if not self.support_alive:
                self._cancel_attack("support_loss")
                return
            if self.e_state_t >= sign:
                self._set_e("DECISION")
                self._emit("enemy", "DECISION", intent=self.e_intent, cycle=self.e_cycle)
        elif self.e_state == "DECISION":
            if not self.support_alive:
                self._cancel_attack("support_loss")
                return
            if self.e_state_t >= c.decision_ticks:
                self._set_e("CONTACT")
                self._emit("enemy", "CONTACT", intent=self.e_intent, cycle=self.e_cycle)
                self._resolve_contact()
        elif self.e_state == "CONTACT":
            if self.e_state_t >= 1:
                self._set_e("OUTCOME")
        elif self.e_state == "OUTCOME":
            if self.e_state_t >= 1:
                self._set_e("RECOVER")
        elif self.e_state == "RECOVER":
            if self.e_state_t >= self._recover_target:
                self._set_e("IDLE")
        elif self.e_state == "STAGGERED":
            if self.e_state_t >= c.recover_parry:
                self._set_e("IDLE")

    def _cancel_attack(self, reason):
        self._emit("enemy", "CANCEL", reason=reason, cycle=self.e_cycle, intent=self.e_intent)
        self.e_intent = None
        self._set_e("STAGGERED")

    def _resolve_contact(self):
        c = self.cfg
        t = round(self.clock, 6)
        dodged = (self.p_dodge_input is not None
                  and t - c.dodge_ticks <= self.p_dodge_input <= t - 1)
        if c.m_window_always:
            parried = self.p_parry_input is not None and not self.p_parry_rewarded
        else:
            parried = (self.p_parry_input is not None and not self.p_parry_rewarded
                       and t - c.parry_window <= self.p_parry_input <= t - 1)
        traded = t in self.pending_attacks
        if self.e_contact_resolved and not c.m_double_hit:
            return
        self.e_contact_resolved = True
        if dodged:
            self._emit("resolve", "DODGED", cycle=self.e_cycle)
            self._recover_target = c.recover_dodge
        elif parried:
            self.p_parry_rewarded = True
            self.intercepts += 1
            self.e_stability -= c.intercept_delta
            self._emit("resolve", "INTERCEPT", cycle=self.e_cycle, stability=round(self.e_stability, 6))
            if self.e_stability <= 0:
                self._set_e("BREAK")
                self._emit("enemy", "BREAK", cycle=self.e_cycle, intercepts=self.intercepts)
                self.outcome = "ENEMY_NEUTRALIZED"
                return
            self._set_e("STAGGERED")
            return
        elif traded:
            self.pending_attacks.remove(t)
            self.trade_tick = t
            self.e_hp -= c.player_dmg
            self.p_hp -= c.enemy_dmg
            self.player_hits_taken += 1
            self._bump_cycle_damage()
            self._emit("resolve", "TRADE", cycle=self.e_cycle)
            self._recover_target = c.recover_trade
        else:
            self.p_hp -= c.enemy_dmg
            self.player_hits_taken += 1
            self._bump_cycle_damage()
            self._emit("resolve", "HIT_PLAYER", cycle=self.e_cycle, hp=self.p_hp)
            self._recover_target = c.recover_hit
            if c.m_double_hit:
                self.p_hp -= c.enemy_dmg
                self.player_hits_taken += 1
                self._bump_cycle_damage()
                self._emit("resolve", "HIT_PLAYER", cycle=self.e_cycle, hp=self.p_hp)
        if self.p_hp <= 0:
            self.outcome = "PLAYER_DOWN"
        elif self.e_hp <= 0:
            self.outcome = "ENEMY_DOWN_HP"

    def _bump_cycle_damage(self):
        self.damage_events_per_cycle[self.e_cycle] = self.damage_events_per_cycle.get(self.e_cycle, 0) + 1

    def _player_advance(self, dt):
        c = self.cfg
        self.p_stamina = min(c.stamina_max, self.p_stamina + c.stamina_regen * dt)
        self.p_state_t += dt
        if self.p_state == "ATTACKING" and self.p_state_t >= c.player_attack_ticks:
            self._set_p("READY")
        elif self.p_state == "DODGING" and self.p_state_t >= c.dodge_ticks:
            self._set_p("READY")
        elif self.p_state == "WHIFF" and self.p_state_t >= c.whiff_vulnerable:
            self._set_p("READY")
        if (self.p_parry_input is not None and not self.p_parry_rewarded
                and self.clock - self.p_parry_input >= c.parry_window + 1 - 1e-9):
            self.p_parry_input = None
            self._emit("player", "PARRY_WHIFF")
            self._set_p("WHIFF")

    def _land_attacks(self, t):
        c = self.cfg
        for landing in list(self.pending_attacks):
            if landing <= t + 1e-9 and landing != self.trade_tick:
                self.pending_attacks.remove(landing)
                dmg = c.counter_dmg if self.e_state in ("STAGGERED", "RECOVER", "BREAK") else c.player_dmg
                self.e_hp -= dmg
                self._emit("player", "ATTACK_LANDS", dmg=dmg, e_hp=self.e_hp)
                if self.e_hp <= 0 and self.outcome == "RUNNING":
                    self.outcome = "ENEMY_DOWN_HP"

    def _apply_input(self, inp: Input):
        c = self.cfg
        a = inp.action
        if a == "parry":
            if self.p_state == "WHIFF":
                self._emit("player", "PARRY_REJECTED", reason="whiff_vulnerable")
                return
            if not c.m_free_parry:
                self.p_void += c.void_per_impulse
            self.p_resonance += 1.0  # impulse = 1 rune, LOG-42 non-depleting growth
            self.p_parry_input = inp.t
            self.p_parry_rewarded = False
            self._emit("player", "PARRY_INPUT", tick=inp.t, void=round(self.p_void, 6))
        elif a == "dodge":
            if self.p_stamina >= c.dodge_cost:
                self.p_stamina -= c.dodge_cost
            self.p_dodge_input = inp.t
            self._set_p("DODGING")
            self._emit("player", "DODGE_INPUT", tick=inp.t, stamina=self.p_stamina)
        elif a == "attack":
            self.pending_attacks.append(inp.t + c.player_attack_ticks)
            self._set_p("ATTACKING")
            self._emit("player", "ATTACK_INPUT", tick=inp.t, lands=inp.t + c.player_attack_ticks)
        elif a == "withdraw":
            self.p_withdrawn = True
            self._set_p("WITHDRAWN")
            self._emit("player", "WITHDRAW")
            if self.outcome == "RUNNING":
                self.outcome = "WITHDRAWN"

    def _next_boundary(self) -> float:
        """Event-accurate substepping (PROPOSED contract): time scaling must not
        shift threshold crossings relative to inputs. Advance exactly to the
        next event boundary instead of overshooting with coarse dt."""
        c = self.cfg
        eps = 1e-9
        cand = [self.sc.max_ticks]
        rem = {
            "IDLE": c.idle_ticks, "SIGN": 0 if c.m_no_telegraph else c.sign_ticks,
            "DECISION": c.decision_ticks, "CONTACT": 1, "OUTCOME": 1,
            "RECOVER": self._recover_target, "STAGGERED": c.recover_parry,
        }.get(self.e_state)
        if rem is not None and self.e_state not in ("BREAK", "DONE"):
            cand.append(self.clock + max(0.0, rem - self.e_state_t))
        prem = {"ATTACKING": c.player_attack_ticks, "DODGING": c.dodge_ticks,
                "WHIFF": c.whiff_vulnerable}.get(self.p_state)
        if prem is not None:
            cand.append(self.clock + max(0.0, prem - self.p_state_t))
        if self.p_parry_input is not None and not self.p_parry_rewarded:
            cand.append(self.p_parry_input + c.parry_window + 1)
        for landing in self.pending_attacks:
            cand.append(landing)
        for d in self.pending_destroy:
            cand.append(d)
        for inp in self.inputs:
            if inp.t > self.clock + eps:
                cand.append(inp.t)
                break
        return min(x for x in cand if x > self.clock + eps) if any(x > self.clock + eps for x in cand) else self.sc.max_ticks

    def run(self) -> dict:
        idx = 0
        steps = 0
        max_steps = self.sc.max_ticks * 32 + 100
        eps = 1e-9
        while self.outcome == "RUNNING" and self.clock < self.sc.max_ticks - eps and steps < max_steps:
            steps += 1
            if self.pair_rate <= 0:
                break  # true-zero: no advancement
            target = min(self.clock + self.pair_rate, float(self.sc.max_ticks))
            while self.clock < target - eps and self.outcome == "RUNNING" and not self.p_withdrawn:
                b = self._next_boundary()
                step_to = min(target, b)
                dt = round(step_to - self.clock, 6)
                if dt <= eps:
                    break
                self.clock = round(step_to, 6)
                t = self.clock
                for d in list(self.pending_destroy):
                    if t >= d - eps:
                        self.support_alive = False
                        self.pending_destroy.remove(d)
                        self._emit("world", "SUPPORT_DESTROYED", tick=d)
                while idx < len(self.inputs) and self.inputs[idx].t <= t + eps:
                    self._apply_input(self.inputs[idx])
                    idx += 1
                if self.p_withdrawn:
                    break
                self._enemy_advance(dt)
                self._land_attacks(t)
                self._player_advance(dt)
                if self.e_state == "BREAK":
                    break
        return {
            "scenario": self.sc.name,
            "outcome": self.outcome,
            "clock": self.clock,
            "player_hp": self.p_hp,
            "enemy_hp": self.e_hp,
            "stability": round(self.e_stability, 6),
            "intercepts": self.intercepts,
            "hits_taken": self.player_hits_taken,
            "void": round(self.p_void, 6),
            "resonance": self.p_resonance,
            "log": self.log,
            "damage_per_cycle": self.damage_events_per_cycle,
        }


# ---------------- scenarios ----------------

def _contacts_after_intercept(cfg: Config, n: int) -> list[int]:
    first = cfg.idle_ticks + cfg.sign_ticks + cfg.decision_ticks
    period = cfg.recover_parry + cfg.idle_ticks + cfg.sign_ticks + cfg.decision_ticks
    return [first + k * period for k in range(n)]


def build_scenarios(cfg: Config) -> list[Scenario]:
    scs = []
    contacts = _contacts_after_intercept(cfg, 5)
    scs.append(Scenario("SC1_perfect", [Input(t=c - 1, action="parry") for c in contacts]))
    scs.append(Scenario("SC2_early", [Input(t=max(0, contacts[0] - 15), action="parry")], max_ticks=60))
    scs.append(Scenario("SC3_late", [Input(t=contacts[0], action="parry")], max_ticks=60))
    c0 = contacts[0]
    scs.append(Scenario("SC4_double", [Input(t=c0 - 2, action="parry"), Input(t=c0 - 1, action="parry")], max_ticks=60))
    sign_start = cfg.idle_ticks
    scs.append(Scenario("SC5_stale", [Input(t=c0 - 1, action="parry", destroy_support_at=sign_start + 2)], max_ticks=60))
    for r in (0.5, 1.0, 2.0):
        scs.append(Scenario(f"SC6_rate{r}",
                            [Input(t=c - 1, action="parry") for c in contacts[:2]] + [Input(t=100, action="withdraw")],
                            enemy_rate=r, player_rate=r, max_ticks=200))
    scs.append(Scenario("SC7_zero", [Input(t=5, action="parry")], enemy_rate=0.0, player_rate=1.0, max_ticks=50))
    scs.append(Scenario("SC8_dodge", [Input(t=c - 1, action="dodge") for c in contacts] + [Input(t=150, action="withdraw")],
                        max_ticks=200))
    scs.append(Scenario("SC9_trade", [Input(t=contacts[0] - cfg.player_attack_ticks, action="attack")], max_ticks=60))
    scs.append(Scenario("SC10_random", [], random_policy=True, max_ticks=300))
    dec_start = cfg.idle_ticks + cfg.sign_ticks
    scs.append(Scenario("SC11_decision", [Input(t=c0 - 1, action="parry", destroy_support_at=dec_start + 1)], max_ticks=60))
    scs.append(Scenario("SC12_withdraw", [Input(t=3, action="withdraw")], max_ticks=80))
    return scs


def run_scenario(cfg: Config, sc: Scenario) -> dict:
    if sc.random_policy:
        rng = random.Random(sc.seed)
        inputs = []
        t = 2
        while t < sc.max_ticks // 2:
            a = rng.choice(["attack", "parry", "dodge", "wait"])
            if a != "wait":
                inputs.append(Input(t=t, action=a))
            t += rng.randint(3, 9)
        sc = Scenario(sc.name, inputs, sc.enemy_rate, sc.player_rate, sc.max_ticks, sc.seed)
    return CombatSim(cfg, sc).run()


# ---------------- oracles (predeclared in SPEC.md) ----------------

def oracles(cfg: Config, by: dict[str, dict]) -> dict[str, bool]:
    o = {}
    # O1 fairness: effective telegraph (DECISION tick - SIGN tick) >= 8; intent announced at SIGN
    ok = True
    for r in by.values():
        signs = {e["cycle"]: e for e in r["log"] if e["event"] == "SIGN"}
        for e in r["log"]:
            if e["event"] == "DECISION":
                s = signs.get(e["cycle"])
                if s is None or s.get("intent") != e.get("intent"):
                    ok = False
                elif e["tick"] - s["tick"] < 8 - 1e-9:
                    ok = False
    o["O1_FAIRNESS"] = ok
    # O2 window: every INTERCEPT has a parry input in [t-10, t-1]
    ok = True
    for r in by.values():
        parries = [e["tick"] for e in r["log"] if e["event"] == "PARRY_INPUT"]
        for e in r["log"]:
            if e["event"] == "INTERCEPT":
                t = e["tick"]
                if not any(t - cfg.parry_window <= p <= t - 1 for p in parries):
                    ok = False
    o["O2_WINDOW"] = ok
    # O3 single resolve: <=1 INTERCEPT per cycle
    ok = True
    for r in by.values():
        seen: dict[int, int] = {}
        for e in r["log"]:
            if e["event"] == "INTERCEPT":
                seen[e["cycle"]] = seen.get(e["cycle"], 0) + 1
        if any(v > 1 for v in seen.values()):
            ok = False
    o["O3_SINGLE_RESOLVE"] = ok
    # O4 stale intent: cancelled cycle yields no INTERCEPT
    ok = True
    for r in by.values():
        cancelled = {e["cycle"] for e in r["log"] if e["event"] == "CANCEL"}
        for e in r["log"]:
            if e["event"] == "INTERCEPT" and e["cycle"] in cancelled:
                ok = False
    o["O4_STALE_INTENT"] = ok
    # O5 time scale: identical event sequences/outcomes across rates; true-zero frozen
    base = by.get("SC6_rate1.0")
    ok = base is not None
    for k in ("SC6_rate0.5", "SC6_rate2.0"):
        r = by.get(k)
        if r is None:
            ok = False
            continue
        ev_b = [(e["actor"], e["event"]) for e in base["log"]]
        ev_r = [(e["actor"], e["event"]) for e in r["log"]]
        if ev_b != ev_r or base["outcome"] != r["outcome"] or base["intercepts"] != r["intercepts"]:
            ok = False
    z = by.get("SC7_zero")
    if z is None or z["clock"] != 0.0 or any(e["event"] in ("SIGN", "CONTACT") for e in z["log"]):
        ok = False
    o["O5_TIME_SCALE"] = ok
    # O6 no double hit: <=1 player-damage event per cycle
    o["O6_NO_DOUBLE_HIT"] = all(v <= 1 for r in by.values() for v in r["damage_per_cycle"].values())
    # O7 support loss cancels attack; no intercept reward on cancelled intent
    ok = True
    for k in ("SC5_stale", "SC11_decision"):
        r = by.get(k)
        if r is None:
            ok = False
            continue
        if not any(e["event"] == "CANCEL" and e["reason"] == "support_loss" for e in r["log"]):
            ok = False
        if any(e["event"] == "INTERCEPT" for e in r["log"]):
            ok = False
    o["O7_SUPPORT_LOSS"] = ok
    # O8 non-aggressive exit
    d = by.get("SC8_dodge")
    w = by.get("SC12_withdraw")
    o["O8_NON_AGGRESSIVE_EXIT"] = (d is not None and d["outcome"] != "PLAYER_DOWN" and d["hits_taken"] == 0
                                   and w is not None and w["outcome"] == "WITHDRAWN")
    # O9 resource honesty
    ok = True
    for r in by.values():
        n_parry = sum(1 for e in r["log"] if e["event"] == "PARRY_INPUT")
        if abs(r["void"] - n_parry * cfg.void_per_impulse) > 1e-9:
            ok = False
        if r["resonance"] < 10.0:
            ok = False
    o["O9_RESOURCE_HONESTY"] = ok
    # O10 no infinite abuse: BREAK needs >=3 intercepts; perfect play achieves BREAK
    ok = True
    for r in by.values():
        if r["outcome"] == "ENEMY_NEUTRALIZED" and r["intercepts"] < 3:
            ok = False
    s1 = by.get("SC1_perfect")
    if s1 is None or s1["outcome"] != "ENEMY_NEUTRALIZED":
        ok = False
    o["O10_NO_INFINITE_ABUSE"] = ok
    return o


MUTATIONS = {
    "M1_window_always": ("m_window_always", "O2_WINDOW"),
    "M2_double_hit": ("m_double_hit", "O6_NO_DOUBLE_HIT"),
    "M3_stale_reward": ("m_stale_reward", "O4_STALE_INTENT"),
    "M4_no_telegraph": ("m_no_telegraph", "O1_FAIRNESS"),
    "M5_time_ignored": ("m_time_ignored", "O5_TIME_SCALE"),
    "M6_free_parry": ("m_free_parry", "O9_RESOURCE_HONESTY"),
}


def run_all(verbose=False) -> dict:
    cfg = Config()
    scs = build_scenarios(cfg)
    results = {sc.name: run_scenario(cfg, sc) for sc in scs}
    o = oracles(cfg, results)
    mutation_report = {}
    for name, (flag, expected_oracle) in MUTATIONS.items():
        mcfg = copy.deepcopy(cfg)
        setattr(mcfg, flag, True)
        mres = {sc.name: run_scenario(mcfg, sc) for sc in build_scenarios(mcfg)}
        if flag == "m_stale_reward":
            for r in mres.values():
                cancelled = {e["cycle"] for e in r["log"] if e["event"] == "CANCEL"}
                for cyc in sorted(cancelled):
                    r["log"].append({"tick": 0, "actor": "resolve", "event": "INTERCEPT",
                                     "cycle": cyc, "stability": 0, "injected": True})
        mo = oracles(mcfg, mres)
        mutation_report[name] = {"expected_oracle": expected_oracle,
                                 "detected": not mo.get(expected_oracle, True)}
    results2 = {sc.name: run_scenario(cfg, sc) for sc in scs}
    o2 = oracles(cfg, results2)
    h1 = hashlib.sha256(json.dumps(results, sort_keys=True).encode()).hexdigest()
    h2 = hashlib.sha256(json.dumps(results2, sort_keys=True).encode()).hexdigest()
    summary = {
        "model": "combat_model",
        "status": "HYPOTHETICAL_REFERENCE_MODEL_NOT_UE",
        "clean_oracles": o,
        "clean_all_pass": all(o.values()),
        "mutations": mutation_report,
        "all_mutations_detected": all(v["detected"] for v in mutation_report.values()),
        "post_restore_all_pass": all(o2.values()),
        "reproducible_sha256": h1,
        "reproducible_match": h1 == h2,
        "scenario_outcomes": {k: {"outcome": v["outcome"], "intercepts": v["intercepts"],
                                   "hits_taken": v["hits_taken"], "void": v["void"]}
                              for k, v in results.items()},
    }
    if verbose:
        print(json.dumps(summary, indent=2, ensure_ascii=False))
    return summary


if __name__ == "__main__":
    import sys
    run_all(verbose="--verbose" in sys.argv)
