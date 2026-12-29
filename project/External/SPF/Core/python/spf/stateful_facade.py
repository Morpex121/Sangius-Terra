"""SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1 Pack 5-7 Gate B Python reference."""
from __future__ import annotations
import copy, hashlib, json, math
from typing import Any
from .catalog import get_catalog
from .oracle import oracle_profile, enthalpy_at_temperature, state_from_enthalpy


class _ThermalSink:
    def __init__(self, mass: float, T0: float, valid_max: float):
        self.mass = float(mass); self.T0 = float(T0); self.valid_max = float(valid_max)
        rec = get_catalog().get("Copper")
        self.profile = oracle_profile(rec)
        self.phase_hint = self.profile["initial_phase"]
        self.cumulative_heat_J = 0.0; self.api_calls = 0
        self.internal_energy_J = self.mass * enthalpy_at_temperature(self.profile, T0, self.phase_hint)
        self.temperature_K, self.phase = state_from_enthalpy(self.profile, self.internal_energy_J / self.mass, self.phase_hint)

    def apply_heat(self, Q: float) -> dict[str, Any]:
        if not _finite(Q) or Q < 0.0:
            return _ref("REFUSED_NUMERIC_DOMAIN", "heat must be finite >=0")
        e = self.internal_energy_J + float(Q)
        if e < 0.0:
            return _ref("REFUSED_THERMAL_SINK_FAILURE", "clamp")
        T, ph = state_from_enthalpy(self.profile, e / self.mass, self.phase)
        if not math.isfinite(T) or T < 0.0 or T > self.valid_max:
            return _ref("REFUSED_THERMAL_SINK_FAILURE", "range")
        self.internal_energy_J = e; self.temperature_K = T; self.phase = ph
        self.cumulative_heat_J += float(Q); self.api_calls += 1
        return {"ok": True, "status": "OK"}

SCHEMA = "spf.state.v1"
MAX_JOURNAL = 256
MAX_SNAPSHOT_BYTES = 65536


def _ref(code: str, reason: str) -> dict[str, Any]:
    return {"status": code, "ok": False, "reason": reason}


def _finite(x: Any) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(float(x))


def _safe_id(s: Any) -> bool:
    return isinstance(s, str) and 1 <= len(s) <= 128 and all(c.isalnum() or c in "_-.:" for c in s)


def _sig(s: str) -> str:
    h = 1469598103934665603
    for b in s.encode("utf-8"):
        h ^= b; h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return format(h, "x")


def _num(x: float) -> str:
    return json.dumps(float(x), allow_nan=False)


class CoupledSession:
    def __init__(self, params: dict[str, Any]):
        self.p = copy.deepcopy(params)
        self.state_id = str(self.p.get("state_id", "coupled"))
        if not _safe_id(self.state_id):
            raise ValueError("REFUSED_INVALID_SOURCE_ID")
        for k, d in (("E_capacity_J", None), ("E_available_J", None), ("VocV", None), ("RintOhm", 0.0),
                     ("RcoilOhm", 0.0), ("RloadOhm", 0.0), ("ImaxA", None), ("PterminalMaxW", None),
                     ("L0H", None), ("LqHPerM", 0.0), ("MassKg", None), ("Q0", 0.0), ("V0", 0.0), ("I0", 0.0),
                     ("QMin", -1.0), ("QMax", 1.0), ("VMax", 10.0), ("ThermalMassKg", 0.2),
                     ("ThermalInitialK", 300.0), ("ThermalValidMaxK", 400.0), ("journal_max_entries", 256)):
            if k not in self.p and d is not None:
                self.p[k] = d
        for k in ("E_capacity_J", "E_available_J", "VocV", "RintOhm", "RcoilOhm", "RloadOhm", "ImaxA",
                  "PterminalMaxW", "L0H", "LqHPerM", "MassKg", "Q0", "V0", "I0", "QMin", "QMax", "VMax",
                  "ThermalMassKg", "ThermalInitialK", "ThermalValidMaxK"):
            if k not in self.p or not _finite(self.p[k]):
                raise ValueError("REFUSED_NONFINITE")
        p = self.p
        if p["E_capacity_J"] <= 0 or p["E_available_J"] < 0 or p["E_available_J"] > p["E_capacity_J"]:
            raise ValueError("REFUSED_NUMERIC_DOMAIN")
        if p["VocV"] <= 0 or min(p["RintOhm"], p["RcoilOhm"], p["RloadOhm"]) < 0 or p["ImaxA"] <= 0 or p["PterminalMaxW"] <= 0:
            raise ValueError("REFUSED_NUMERIC_DOMAIN")
        if p["L0H"] <= 0 or p["MassKg"] <= 0 or p["QMin"] >= p["QMax"] or not (p["QMin"] <= p["Q0"] <= p["QMax"]) or p["VMax"] <= 0:
            raise ValueError("REFUSED_NUMERIC_DOMAIN")
        lmin = min(p["L0H"] + p["LqHPerM"] * p["QMin"], p["L0H"] + p["LqHPerM"] * p["QMax"])
        if lmin < 1e-12:
            raise ValueError("REFUSED_NUMERIC_DOMAIN")
        if abs(p["V0"]) > p["VMax"] or p["I0"] < 0 or p["I0"] > p["ImaxA"]:
            raise ValueError("REFUSED_NUMERIC_DOMAIN")
        jm = p["journal_max_entries"]
        if not isinstance(jm, int) or isinstance(jm, bool) or not (1 <= jm <= MAX_JOURNAL):
            raise ValueError("REFUSED_BUDGET_EXCEEDED")
        self.revision = 1
        self.time_s = 0.0
        self.E_available_J = float(p["E_available_J"])
        self.I = float(p["I0"]); self.V = float(p["V0"]); self.Q = float(p["Q0"])
        self.Wsrc = self.Qint = self.Qcoil = self.Qload = 0.0
        self.thermal = _ThermalSink(float(p["ThermalMassKg"]), float(p["ThermalInitialK"]), float(p["ThermalValidMaxK"]))
        self.journal: dict[str, dict[str, Any]] = {}
        self.capability = "FINITE_DISCHARGE_ONLY_SOURCE_E2_RELUCTANCE_SLIDER_THERMAL_SINK"

    def _metrics(self) -> dict[str, float]:
        L = self.p["L0H"] + self.p["LqHPerM"] * self.Q
        return {"E_after_J": self.E_available_J, "final_i_A": self.I, "final_v_m_per_s": self.V,
                "final_q_m": self.Q, "flux_Wb": L * self.I, "W_source_total_cum_J": self.Wsrc,
                "Q_internal_total_cum_J": self.Qint, "Q_coil_total_cum_J": self.Qcoil,
                "Q_load_total_cum_J": self.Qload, "thermal_cum_heat_J": self.thermal.cumulative_heat_J,
                "thermal_temp_K": self.thermal.temperature_K}

    def snapshot(self) -> str:
        p = self.p
        obj = {"schema_version": SCHEMA, "state_id": self.state_id, "model_id": "coupled_e2_slider",
               "revision": self.revision, "time_s": self.time_s, "units": "SI", "capability": self.capability,
               "journal_max_entries": p["journal_max_entries"], "E_capacity_J": p["E_capacity_J"],
               "E_available_J": self.E_available_J, "VocV": p["VocV"], "RintOhm": p["RintOhm"],
               "RcoilOhm": p["RcoilOhm"], "RloadOhm": p["RloadOhm"], "ImaxA": p["ImaxA"],
               "PterminalMaxW": p["PterminalMaxW"], "L0H": p["L0H"], "LqHPerM": p["LqHPerM"],
               "MassKg": p["MassKg"], "QMin": p["QMin"], "QMax": p["QMax"], "VMax": p["VMax"],
               "Q0": p["Q0"], "V0": p["V0"], "I0": p["I0"], "ThermalMassKg": p["ThermalMassKg"],
               "ThermalInitialK": p["ThermalInitialK"], "ThermalValidMaxK": p["ThermalValidMaxK"],
               "current_Q": self.Q, "current_I": self.I, "current_V": self.V,
               "W_source_total_J": self.Wsrc, "Q_internal_total_J": self.Qint, "Q_coil_total_J": self.Qcoil,
               "Q_load_total_J": self.Qload, "thermal_cumulative_heat_J": self.thermal.cumulative_heat_J,
               "journal_size": len(self.journal), "last_request_id": next(reversed(self.journal), ""),
               "last_payload_signature": self.journal[next(reversed(self.journal))]["sig"] if self.journal else ""}
        return json.dumps(obj, sort_keys=True, separators=(",", ":"), allow_nan=False)

    @classmethod
    def restore(cls, text: str) -> "CoupledSession":
        if len(text.encode()) > MAX_SNAPSHOT_BYTES:
            raise ValueError("REFUSED_BUDGET_EXCEEDED")
        try:
            o = json.loads(text)
        except Exception as exc:
            raise ValueError("REFUSED_SNAPSHOT_INVALID") from exc
        if o.get("schema_version") != SCHEMA or o.get("model_id") != "coupled_e2_slider":
            raise ValueError("REFUSED_UNKNOWN_SCHEMA_OR_VERSION")
        if not _safe_id(o.get("state_id")):
            raise ValueError("REFUSED_SNAPSHOT_INVALID")
        s = cls({k: o[k] for k in ("state_id", "E_capacity_J", "E_available_J", "VocV", "RintOhm", "RcoilOhm",
                                   "RloadOhm", "ImaxA", "PterminalMaxW", "L0H", "LqHPerM", "MassKg", "Q0", "V0",
                                   "I0", "QMin", "QMax", "VMax", "ThermalMassKg", "ThermalInitialK",
                                   "ThermalValidMaxK", "journal_max_entries")})
        s.revision = int(o["revision"]); s.time_s = float(o["time_s"])
        s.Q = float(o["current_Q"]); s.I = float(o["current_I"]); s.V = float(o["current_V"])
        s.Wsrc = float(o["W_source_total_J"]); s.Qint = float(o["Q_internal_total_J"])
        s.Qcoil = float(o["Q_coil_total_J"]); s.Qload = float(o["Q_load_total_J"])
        h = float(o["thermal_cumulative_heat_J"])
        s.thermal = _ThermalSink(float(o["ThermalMassKg"]), float(o["ThermalInitialK"]), float(o["ThermalValidMaxK"]))
        if h > 0:
            r = s.thermal.apply_heat(h)
            if not r.get("ok"):
                raise ValueError("REFUSED_SNAPSHOT_INVALID")
        return s

    def _check(self, y: list[float], Ebase: float) -> str | None:
        p = self.p; i, v, q = y[0], y[1], y[2]
        if not (math.isfinite(i) and math.isfinite(v)):
            return "REFUSED_NUMERIC_DOMAIN"
        if i < 0:
            return "REFUSED_SOURCE_RECHARGE_NOT_SUPPORTED"
        pt = (p["VocV"] - p["RintOhm"] * i) * i
        if pt < 0:
            return "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER"
        if i > p["ImaxA"]:
            return "REFUSED_SOURCE_OVERCURRENT"
        if pt > p["PterminalMaxW"]:
            return "REFUSED_SOURCE_OVERPOWER"
        if abs(v) > p["VMax"] or q < p["QMin"] or q > p["QMax"]:
            return "REFUSED_INSUFFICIENT_SOURCE_ENERGY"
        if y[6] < 0 or y[6] > Ebase:
            return "REFUSED_INSUFFICIENT_SOURCE_ENERGY"
        return None

    def prepare(self, request_id: str, duration_s: float, expected_revision: int | None = None) -> dict[str, Any]:
        cand = copy.deepcopy(self)
        res = cand.step(request_id, duration_s, expected_revision)
        if not res.get("ok"):
            return {"status": res.get("status", "REFUSED_INVALID_PROTOCOL"), "ok": False, "reason": res.get("reason", "prepare refused")}
        return {"status": "OK", "ok": True, "request_id": request_id, "base_revision": self.revision,
                "candidate": cand, "result": res}

    def commit(self, prepared: dict[str, Any]) -> dict[str, Any]:
        if not isinstance(prepared, dict) or not prepared.get("ok"):
            return _ref("REFUSED_INVALID_PROTOCOL", "invalid prepared token")
        if prepared.get("base_revision") != self.revision:
            return _ref("REFUSED_STALE_PREPARED_REVISION", "revision changed since prepare")
        cand = prepared["candidate"]
        self.__dict__.update(copy.deepcopy(cand.__dict__))
        out = copy.deepcopy(prepared["result"]); out["idempotent_replay"] = False; out["state_changed"] = True
        return out

    def abort(self, prepared: dict[str, Any]) -> dict[str, Any]:
        return {"status": "OK", "ok": True, "aborted": True, "state_unchanged": True}

    def step(self, request_id: str, duration_s: float, expected_revision: int | None = None) -> dict[str, Any]:
        if not _safe_id(request_id):
            return _ref("REFUSED_INVALID_SOURCE_ID", "request id invalid")
        if not _finite(duration_s) or not (1e-9 <= duration_s <= 0.05):
            return _ref("REFUSED_NUMERIC_DOMAIN", "duration invalid")
        if expected_revision is not None and expected_revision != self.revision:
            return _ref("REFUSED_STALE_REVISION", "stale revision")
        sig = _sig(f"{request_id}|{_num(duration_s)}|{'' if expected_revision is None else expected_revision}")
        if request_id in self.journal:
            ent = self.journal[request_id]
            if ent["sig"] != sig:
                return _ref("REFUSED_REQUEST_ID_CONFLICT", "conflict")
            out = copy.deepcopy(ent["result"]); out["idempotent_replay"] = True; out["state_changed"] = False
            return out
        if self.E_available_J <= 0:
            return {"status": "REFUSED_SOURCE_DEPLETED", "ok": False, "reason": "depleted", "admissible_interval_s": 0.0, "state_unchanged": True}
        p = self.p
        Rtot = p["RintOhm"] + p["RcoilOhm"] + p["RloadOhm"]
        Lmin = min(p["L0H"] + p["LqHPerM"] * p["QMin"], p["L0H"] + p["LqHPerM"] * p["QMax"])
        hmax = min(0.05, 0.2 * Lmin / Rtot if Rtot > 0 else 0.05, 0.05 / max(1.0, p["VMax"]))
        nsub = max(1, int(math.ceil(duration_s / hmax - 1e-12)))
        if nsub > 1000:
            return _ref("REFUSED_DT_STABILITY_BUDGET", "substeps > 1000")
        h = duration_s / nsub
        cand = copy.deepcopy(self)
        y = [self.I, self.V, self.Q, 0.0, 0.0, 0.0, 0.0]
        Wmag0 = 0.5 * (p["L0H"] + p["LqHPerM"] * self.Q) * self.I * self.I
        K0 = 0.5 * p["MassKg"] * self.V * self.V
        safe_t = 0.0
        def deriv(st):
            i, v, q = st[0], st[1], st[2]
            L = p["L0H"] + p["LqHPerM"] * q
            if L < 1e-12 or q < p["QMin"] or q > p["QMax"]:
                return None
            d = [(p["VocV"] - Rtot * i - p["LqHPerM"] * i * v) / L,
                 0.5 * i * i * p["LqHPerM"] / p["MassKg"], v,
                 p["RintOhm"] * i * i, p["RcoilOhm"] * i * i, p["RloadOhm"] * i * i, p["VocV"] * i]
            return d if all(math.isfinite(x) for x in d) else None
        for _ in range(nsub):
            k1 = deriv(y)
            if k1 is None:
                return _ref("REFUSED_NUMERIC_DOMAIN", "derivative failed")
            y2 = [y[j] + 0.5 * h * k1[j] for j in range(7)]
            err = self._check(y2, self.E_available_J - self.Wsrc)
            if err:
                return {"status": err, "ok": False, "reason": "constraint exceeded", "admissible_interval_s": safe_t, "state_unchanged": True}
            k2 = deriv(y2)
            if k2 is None:
                return _ref("REFUSED_NUMERIC_DOMAIN", "derivative failed")
            y3 = [y[j] + 0.5 * h * k2[j] for j in range(7)]
            err = self._check(y3, self.E_available_J - self.Wsrc)
            if err:
                return {"status": err, "ok": False, "reason": "constraint exceeded", "admissible_interval_s": safe_t, "state_unchanged": True}
            k3 = deriv(y3)
            if k3 is None:
                return _ref("REFUSED_NUMERIC_DOMAIN", "derivative failed")
            y4 = [y[j] + h * k3[j] for j in range(7)]
            err = self._check(y4, self.E_available_J - self.Wsrc)
            if err:
                return {"status": err, "ok": False, "reason": "constraint exceeded", "admissible_interval_s": safe_t, "state_unchanged": True}
            k4 = deriv(y4)
            if k4 is None:
                return _ref("REFUSED_NUMERIC_DOMAIN", "derivative failed")
            yn = [y[j] + h / 6.0 * (k1[j] + 2 * k2[j] + 2 * k3[j] + k4[j]) for j in range(7)]
            err = self._check(yn, self.E_available_J - self.Wsrc - y[6])
            if err:
                return {"status": err, "ok": False, "reason": "constraint exceeded", "admissible_interval_s": safe_t, "state_unchanged": True}
            y = yn; safe_t += h
        Wsrc_d, Qint_d, Qcoil_d, Qload_d = y[6], y[3], y[4], y[5]
        Wmag1 = 0.5 * (p["L0H"] + p["LqHPerM"] * y[2]) * y[0] * y[0]
        K1 = 0.5 * p["MassKg"] * y[1] * y[1]
        dW, dK = Wmag1 - Wmag0, K1 - K0
        res = Wsrc_d - (dW + dK + Qint_d + Qcoil_d + Qload_d)
        scale = max(1.0, abs(Wsrc_d), abs(dW), abs(dK), abs(Qint_d) + abs(Qcoil_d) + abs(Qload_d))
        if abs(res) > 1e-5 + 1e-6 * scale:
            return _ref("REFUSED_ENERGY_LEDGER_RESIDUAL", "ledger residual")
        cand.E_available_J = self.E_available_J - Wsrc_d
        if cand.E_available_J < -1e-12:
            return _ref("REFUSED_SOURCE_DEPLETED", "reservoir negative")
        if cand.E_available_J < 0: cand.E_available_J = 0.0
        cand.I, cand.V, cand.Q = y[0], y[1], y[2]
        cand.Wsrc = self.Wsrc + Wsrc_d; cand.Qint = self.Qint + Qint_d
        cand.Qcoil = self.Qcoil + Qcoil_d; cand.Qload = self.Qload + Qload_d
        Qj = Qint_d + Qcoil_d + Qload_d
        heat = cand.thermal.apply_heat(Qj)
        if not heat.get("ok"):
            return _ref("REFUSED_THERMAL_SINK_FAILURE", heat.get("reason", "sink"))
        cand.revision += 1; cand.time_s += duration_s
        out = {"status": "OK", "ok": True, "idempotent_replay": False, "state_changed": True,
               "request_id": request_id, "revision": cand.revision, "time_s": cand.time_s,
               "E_before_J": self.E_available_J, "E_after_J": cand.E_available_J,
               "W_source_oc_J": Wsrc_d, "W_terminal_J": Wsrc_d - Qint_d, "Q_internal_J": Qint_d,
               "Q_coil_J": Qcoil_d, "Q_load_J": Qload_d, "Q_joule_J": Qj,
               "delta_Wmag_J": dW, "delta_K_J": dK, "Wmag_after_J": Wmag1, "K_after_J": K1,
               "final_i_A": y[0], "final_v_m_per_s": y[1], "final_q_m": y[2],
               "final_flux_Wb": (p["L0H"] + p["LqHPerM"] * y[2]) * y[0],
               "residual_J": res, "compensation_J": 0.0, "substeps": nsub,
               "thermal_update_count": 1 if Qj > 0 else 0, "thermal_temp_K": cand.thermal.temperature_K,
               "thermal_internal_energy_J": cand.thermal.internal_energy_J,
               "W_source_total_cum_J": cand.Wsrc, "Q_internal_total_cum_J": cand.Qint,
               "Q_coil_total_cum_J": cand.Qcoil, "Q_load_total_cum_J": cand.Qload,
               "thermal_cumulative_heat_J": cand.thermal.cumulative_heat_J,
               "snapshot": cand.snapshot()}
        cand.journal[request_id] = {"sig": sig, "result": copy.deepcopy(out)}
        while len(cand.journal) > p["journal_max_entries"]:
            cand.journal.pop(next(iter(cand.journal)))
        self.__dict__.update(cand.__dict__)
        return out


def coupled_reference_case(case: dict[str, Any]) -> dict[str, Any]:
    try:
        s = CoupledSession(case)
    except ValueError as exc:
        code = str(exc).split(":")[0]
        return _ref(code if code.startswith("REFUSED") else "REFUSED_INVALID_PROTOCOL", str(exc))
    r = s.step(case.get("request_id", "r1"), case.get("duration_s", 0.001), case.get("expected_revision"))
    return r
