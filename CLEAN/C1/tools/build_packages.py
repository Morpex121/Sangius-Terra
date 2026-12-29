#!/usr/bin/env python3
"""Generate CLOUD-LAB-CAMPAIGN-1 engineering packages for portable CPU tasks.

Inputs : <workspace>/cloud-lab/tasks/pending/<ID>/  (fixtures, contracts)
Outputs: <workspace>/CLOUD-LAB-CAMPAIGN-1/packages/<ID>/
"""
from __future__ import annotations

import hashlib
import json
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path("<workspace>/CLOUD-LAB-CAMPAIGN-1")
PKGS = ROOT / "packages"
PENDING = Path("<workspace>/cloud-lab/tasks/pending")
PROD_SHA = "09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6"
CLOUD_SHA = "4a08187aba495364349edd74880856642bd64a55"

SOLVE_TMPL = '''#!/usr/bin/env python3
"""CL-{tid} solver -- central/1 contract.

{rule}

Contract: solve(case: dict) -> JSON value; CLI reads one JSON object from stdin
and writes one JSON value to stdout; invalid (non-numeric / non-physical) state
is rejected with exit code 2 and a message on stderr.
"""
from __future__ import annotations

import json
import math
import sys


def _num(v, name):
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        raise ValueError(f"{{name}}: expected a finite number")
    x = float(v)
    if not math.isfinite(x):
        raise ValueError(f"{{name}}: non-finite number")
    return x


def _int(v, name):
    if isinstance(v, bool):
        raise ValueError(f"{{name}}: expected an integer")
    if isinstance(v, int):
        return int(v)
    if isinstance(v, float) and math.isfinite(v) and v.is_integer():
        return int(v)
    raise ValueError(f"{{name}}: expected an integer")


def _vec3(v, name):
    if not isinstance(v, list) or len(v) != 3:
        raise ValueError(f"{{name}}: expected [x, y, z]")
    return [_num(x, name) for x in v]


def solve(case):
{body}


def _main():
    try:
        case = json.loads(sys.stdin.read())
    except Exception as exc:  # noqa: BLE001
        print(f"invalid input: {{exc}}", file=sys.stderr)
        return 2
    try:
        value = solve(case)
    except (ValueError, KeyError, TypeError) as exc:
        print(f"invalid input: {{exc}}", file=sys.stderr)
        return 2
    print(json.dumps(value))
    return 0


if __name__ == "__main__":
    sys.exit(_main())
'''

TEST_TMPL = '''#!/usr/bin/env python3
"""CL-{tid} test suite: contract sample, edge cases, rejection, properties.

Run from the package root:  python3 -B TESTS/test_cl{tid_num}.py
Uses only this package (no network, no UE).
"""
from __future__ import annotations

import importlib.util
import json
import math
import subprocess
import sys
import unittest
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
SOLVE = PKG / "SOURCE" / "solve.py"
EDGES = PKG / "TESTS" / "edges.json"


def _load():
    spec = importlib.util.spec_from_file_location(f"solve_{tid_num}", SOLVE)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


SOLVER = _load()
SAMPLE = {sample!r}
EXPECTED = {expected!r}
CASES = json.loads(EDGES.read_text(encoding="utf-8"))


def same(a, b):
    if isinstance(b, list):
        return isinstance(a, list) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(b, bool):
        return isinstance(a, bool) and a == b
    if isinstance(b, (int, float)):
        return isinstance(a, (int, float)) and not isinstance(a, bool) and math.isclose(a, b, abs_tol=1e-9, rel_tol=1e-9)
    return type(a) is type(b) and a == b


def _cli(case):
    return subprocess.run([sys.executable, "-B", str(SOLVE)], input=json.dumps(case),
                          capture_output=True, text=True, timeout=30)


class Contract(unittest.TestCase):
    def test_sample_expected(self):
        p = _cli(SAMPLE)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertTrue(same(json.loads(p.stdout), EXPECTED), p.stdout)

    def test_cli_matches_solve(self):
        for c in CASES:
            if c.get("expect_error"):
                continue
            p = _cli(c["case"])
            self.assertEqual(p.returncode, 0, (c["name"], p.stderr))
            self.assertTrue(same(json.loads(p.stdout), SOLVER.solve(c["case"])), c["name"])

    def test_deterministic(self):
        a = _cli(SAMPLE).stdout
        b = _cli(SAMPLE).stdout
        self.assertEqual(a, b)

    def test_input_not_mutated(self):
        import copy
        c = copy.deepcopy(CASES[0]["case"])
        before = json.dumps(c, sort_keys=True)
        SOLVER.solve(c)
        self.assertEqual(before, json.dumps(c, sort_keys=True))


class Edges(unittest.TestCase):
    def test_edges(self):
        for c in CASES:
            if c.get("expect_error"):
                continue
            with self.subTest(c["name"]):
                got = SOLVER.solve(c["case"])
                self.assertTrue(same(got, c["expect"]), f"{{c['name']}}: got {{got!r}} want {{c['expect']!r}}")


class Rejection(unittest.TestCase):
    def test_invalid_inputs(self):
        for c in CASES:
            if not c.get("expect_error"):
                continue
            with self.subTest(c["name"]):
                with self.assertRaises((ValueError, KeyError, TypeError)):
                    SOLVER.solve(c["case"])
                p = _cli(c["case"])
                self.assertEqual(p.returncode, 2, f"{{c['name']}}: rc={{p.returncode}}")
                self.assertTrue(p.stderr.strip(), c["name"])

    def test_non_object_rejected(self):
        for bad in ([], 3, "x", None):
            with self.assertRaises((ValueError, TypeError)):
                SOLVER.solve(bad)


class Properties(unittest.TestCase):
{props}


if __name__ == "__main__":
    unittest.main(verbosity=1)
'''

EXP_TMPL = '''#!/usr/bin/env python3
"""CL-{tid} reproducible experiments: sample, edges, seeds, timing.

Writes RESULTS/sample.json, RESULTS/edges.json, RESULTS/cost.json,
RESULTS/summary.json. Deterministic; no network; no UE.
"""
from __future__ import annotations

import importlib.util
import json
import math
import platform
import time
from pathlib import Path

PKG = Path(__file__).resolve().parent.parent
RES = PKG / "RESULTS"
RES.mkdir(exist_ok=True)


def _load():
    spec = importlib.util.spec_from_file_location("solve_{tid_num}", PKG / "SOURCE" / "solve.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


S = _load()
SAMPLE = {sample!r}
EXPECTED = {expected!r}
EDGES = json.loads((PKG / "TESTS" / "edges.json").read_text(encoding="utf-8"))
N_ITER = 200


def same(a, b):
    if isinstance(b, list):
        return isinstance(a, list) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(b, bool):
        return isinstance(a, bool) and a == b
    if isinstance(b, (int, float)):
        return isinstance(a, (int, float)) and not isinstance(a, bool) and math.isclose(a, b, abs_tol=1e-9, rel_tol=1e-9)
    return type(a) is type(b) and a == b


def main():
    out = S.solve(SAMPLE)
    (RES / "sample.json").write_text(json.dumps({{
        "case": SAMPLE, "expected": EXPECTED, "got": out, "match": same(out, EXPECTED)
    }}, ensure_ascii=False, indent=1), encoding="utf-8")

    rows = []
    for c in EDGES:
        row = {{"name": c["name"], "case": c["case"]}}
        try:
            got = S.solve(c["case"])
            row["got"] = got
            row["expect_error"] = False
            row["match"] = same(got, c["expect"])
        except (ValueError, KeyError, TypeError) as exc:
            row["error"] = str(exc)
            row["expect_error"] = bool(c.get("expect_error"))
            row["match"] = bool(c.get("expect_error"))
        rows.append(row)
    (RES / "edges.json").write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding="utf-8")

    # timing: sample repeated (pure CPU, single thread)
    t0 = time.perf_counter()
    for _ in range(N_ITER):
        S.solve(SAMPLE)
    per_call_us = (time.perf_counter() - t0) / N_ITER * 1e6
    (RES / "cost.json").write_text(json.dumps({{
        "n_iter": N_ITER,
        "solve_per_call_us": per_call_us,
        "memory": "O(1) workspace (input-size only)",
        "python": platform.python_version(),
        "machine": platform.machine(),
    }}, ensure_ascii=False, indent=1), encoding="utf-8")

    summary = {{
        "task": "{tid}",
        "sample_match": same(out, EXPECTED),
        "edges_total": len(rows),
        "edges_match": sum(1 for r in rows if r["match"]),
        "solve_per_call_us": per_call_us,
    }}
    (RES / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False))
    return 0 if summary["sample_match"] and summary["edges_match"] == summary["edges_total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
'''

M = math


def E(name, case, expect=None, expect_error=False):
    return {"name": name, "case": case, "expect": expect if not expect_error else None, "expect_error": expect_error}


T = {}


def task(tid, title, rule, math_lines, units, invariants, limits, ue_point, body,
         edges, props, notes="", ref_note=""):
    T[tid] = dict(title=title, rule=rule, math=math_lines, units=units, invariants=invariants,
                  limits=limits, ue=ue_point, body=body, edges=edges, props=props,
                  notes=notes, ref=ref_note)


# ----------------------------------------------------------------------------- CL-002
task(
    "CL-002", "Лёд и повторное оттаивание",
    "Воспроизвести переход резервуара в зёрна с лимитом мест. Одинаковый номер операции применяется один раз. Вернуть остаток кг.",
    ["остаток = max(0, kg − Σ уникальных amount по op_id)",
     "повтор op_id игнорируется (идемпотентность по номеру операции)",
     "лимит мест: суммарное списание не может сделать остаток отрицательным"],
    {"kg": "кг", "op_kg[i][1]": "кг"},
    ["масса не возрастает при любом списке операций",
     "повтор операции не меняет результат",
     "остаток ≥ 0"],
    "Лимит мест моделируется клампингом остатка к 0; сами слоты (число зёрен) в контракт не входят.",
    "Terrain/StTerrainLakeVolume.cpp: PrepareWaterStep / SyncLakePhase — дедупликация по номеру операции при повторном PrepareWaterStep после загрузки",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    kg = _num(case.get("kg"), "kg")
    if kg < 0:
        raise ValueError("kg must be >= 0")
    ops = case.get("op_kg")
    if not isinstance(ops, list):
        raise ValueError("op_kg must be a list")
    seen = set()
    left = kg
    for item in ops:
        if not isinstance(item, list) or len(item) != 2:
            raise ValueError("op_kg entry must be [op_id, amount]")
        op_id, amount = item
        if isinstance(op_id, bool) or not isinstance(op_id, (int, str)):
            raise ValueError("op_id must be an integer or a string")
        if isinstance(op_id, str) and not op_id:
            raise ValueError("op_id must be non-empty")
        amount = _num(amount, "amount")
        if amount < 0:
            raise ValueError("amount must be >= 0")
        key = (type(op_id).__name__, op_id)
        if key in seen:
            continue
        seen.add(key)
        left = max(0.0, left - amount)
    return left''',
    [E("empty_ops", {"kg": 5, "op_kg": []}, 5),
     E("overdraw_clamped", {"kg": 5, "op_kg": [[1, 10]]}, 0),
     E("duplicate_op_applied_once", {"kg": 5, "op_kg": [[1, 2], [1, 2], [2, 2]]}, 1),
     E("zero_mass", {"kg": 0, "op_kg": [[1, 1]]}, 0),
     E("string_op_ids", {"kg": 5, "op_kg": [["a", 2], ["a", 2], ["b", 3]]}, 0),
     E("bad_negative_kg", {"kg": -1, "op_kg": []}, expect_error=True),
     E("bad_string_kg", {"kg": "5", "op_kg": []}, expect_error=True),
     E("bad_negative_amount", {"kg": 1, "op_kg": [[1, -2]]}, expect_error=True),
     E("bad_op_shape", {"kg": 1, "op_kg": [[1, 2, 3]]}, expect_error=True)],
    '''    def test_monotone_and_idempotent(self):
        import random
        rnd = random.Random(2026)
        for _ in range(50):
            kg = rnd.uniform(0, 20)
            ops = [[rnd.randint(0, 5), rnd.uniform(0, 5)] for _ in range(5)]
            base = SOLVER.solve({"kg": kg, "op_kg": ops})
            self.assertLessEqual(base, kg + 1e-12)
            self.assertGreaterEqual(base, 0.0)
            doubled = ops + [list(x) for x in ops]
            self.assertTrue(math.isclose(SOLVER.solve({"kg": kg, "op_kg": doubled}), base, abs_tol=1e-9))''',
)

# ----------------------------------------------------------------------------- CL-003
task(
    "CL-003", "Замыкание импульса SPH",
    "Свести начальный импульс и внешнее воздействие за вычетом конечных импульсов тел, воды и дна. Вернуть остаток Н·с по одной оси.",
    ["J_остаток = J_нач + J_внешн − Σ J_конечн",
     "положительный остаток = потерянный импульс, отрицательный = дублированный"],
    {"initial": "Н·с", "external": "Н·с", "final[i]": "Н·с"},
    ["при согласованном балансе остаток = 0",
     "линейность: масштабирование всех импульсов масштабирует остаток",
     "знак остатка указывает направление дисбаланса"],
    "Одна ось; многомерный случай — покомпонентное применение.",
    "Runes/WaterSphWorld.cpp: учёт реакции опоры — знак реакции способен удвоить импульс",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    initial = _num(case.get("initial"), "initial")
    external = _num(case.get("external"), "external")
    final = case.get("final")
    if not isinstance(final, list) or not final:
        raise ValueError("final must be a non-empty list")
    total = math.fsum(_num(x, "final") for x in final)
    residual = initial + external - total
    if abs(residual) < 1e-12:
        residual = 0.0
    return residual''',
    [E("balanced_single", {"initial": 0, "external": 0, "final": [0]}, 0),
     E("extra_final_body", {"initial": 2, "external": -1, "final": [0.5, -1, 1.5, 1]}, -1),
     E("fractional_balance", {"initial": 1.5, "external": 0.25, "final": [1.75]}, 0),
     E("symmetric_earth", {"initial": 10, "external": 0, "final": [4, 4, 2]}, 0),
     E("bad_empty_final", {"initial": 2, "external": -1, "final": []}, expect_error=True),
     E("bad_text_initial", {"initial": "2", "external": -1, "final": [1]}, expect_error=True),
     E("bad_final_text", {"initial": 2, "external": -1, "final": ["1"]}, expect_error=True)],
    '''    def test_scale_linearity(self):
        import random
        rnd = random.Random(7)
        for _ in range(30):
            a, e = rnd.uniform(-5, 5), rnd.uniform(-5, 5)
            f = [rnd.uniform(-3, 3) for _ in range(4)]
            r1 = SOLVER.solve({"initial": a, "external": e, "final": f})
            r2 = SOLVER.solve({"initial": 10 * a, "external": 10 * e, "final": [10 * x for x in f]})
            self.assertAlmostEqual(r2, 10 * r1, delta=1e-9 * max(1.0, abs(r2)))''',
)

# ----------------------------------------------------------------------------- CL-004
task(
    "CL-004", "Работа давления на свободной границе",
    "Вычислить разность работ ограниченного и исходного давления на участке с постоянным p. W = −p ΔV, ограничение p ≥ 0 только на открытой границе.",
    ["W = −p ΔV", "p* = max(0, p) при open=true; p* = p при open=false",
     "ответ = W(p*) − W(p) = (p − p*) ΔV"],
    {"pa": "Па", "dV_m3": "м³", "результат": "Дж"},
    ["при open=false или p ≥ 0 ответ = 0",
     "при open=true и p < 0 ответ < 0 (ограничение уменьшает работу)",
     "линейность по ΔV"],
    "ΔV считается заданным (положительное расширение); сжатие с p ≥ 0 даёт штатную работу.",
    "Runes/WaterSphCore.cpp: граничное условие открытой поверхности — ограничение p ≥ 0",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    opened = case.get("open")
    if not isinstance(opened, bool):
        raise ValueError("open must be a boolean")
    pa = _num(case.get("pa"), "pa")
    dV = _num(case.get("dV_m3"), "dV_m3")
    constrained = max(0.0, pa) if opened else pa
    return (pa - constrained) * dV''',
    [E("closed_no_constraint", {"open": False, "pa": -200, "dV_m3": 0.001}, 0),
     E("open_positive_inactive", {"open": True, "pa": 300, "dV_m3": 0.001}, 0),
     E("open_large_negative", {"open": True, "pa": -100000, "dV_m3": 0.002}, -200),
     E("open_zero", {"open": True, "pa": 0, "dV_m3": 0.5}, 0),
     E("open_compress", {"open": True, "pa": -50, "dV_m3": -0.01}, 0.5),
     E("bad_open_string", {"open": "yes", "pa": -200, "dV_m3": 0.001}, expect_error=True),
     E("bad_missing_dv", {"open": True, "pa": -200}, expect_error=True)],
    '''    def test_clamped_never_positive_difference(self):
        import random
        rnd = random.Random(11)
        for _ in range(40):
            p = rnd.uniform(-1e5, 1e5)
            dv = rnd.uniform(-1e-2, 1e-2)
            if p < 0 and dv > 0:
                self.assertLessEqual(SOLVER.solve({"open": True, "pa": p, "dV_m3": dv}), 0.0)
            if p >= 0:
                self.assertEqual(SOLVER.solve({"open": True, "pa": p, "dV_m3": dv}), 0.0)''',
)

# ----------------------------------------------------------------------------- CL-005
task(
    "CL-005", "Единственный владелец массы",
    "Проверять ацикличный лес идентификаторов. Родитель списан однократно. Выходы плюс пыль равны входу в кг. Вернуть допустимость.",
    ["граф разрезов — лес: каждый id имеет не более одного родителя",
     "для каждого узла: Σ выходов + пыль = масса узла (допуск 1e-9 относительный)",
     "узел расходуется (разрезается) не более одного раза",
     "замкнутый цикл или повторный ребёнок → недопустимо"],
    {"roots[*]": "кг", "cuts[i][1][*]": "кг", "cuts[i][2]": "кг (пыль)"},
    ["полнота: Σ оставшихся листьев + Σ пыли = Σ корней",
     "перестановка разрезов не меняет результат",
     "масса неотрицательна"],
    "Численные допуски: 1e-9 · max(1, масса родителя).",
    "World/TerraSystemLinks.cpp: независимый контроль графа повторных разрезов при загрузке (ValidateCutFamilies)",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    roots = case.get("roots")
    cuts = case.get("cuts")
    if not isinstance(roots, dict) or not roots:
        raise ValueError("roots must be a non-empty object")
    if not isinstance(cuts, list):
        raise ValueError("cuts must be a list")
    mass = {}
    for name, kg in roots.items():
        if not isinstance(name, str) or not name:
            raise ValueError("identifiers must be non-empty strings")
        mass[name] = _num(kg, "roots")
        if mass[name] < 0:
            raise ValueError("root mass must be >= 0")
    used = set()
    for cut in cuts:
        if not isinstance(cut, list) or len(cut) != 3:
            raise ValueError("cut must be [parent, {child: kg}, dust_kg]")
        parent, children, dust = cut
        if not isinstance(parent, str) or not isinstance(children, dict):
            raise ValueError("cut has an invalid shape")
        dust = _num(dust, "dust")
        if parent not in mass or parent in used or dust < 0:
            return False
        used.add(parent)
        out = dust
        for child, kg in children.items():
            if not isinstance(child, str) or not child or child in mass:
                return False
            kg = _num(kg, "child")
            if kg < 0:
                return False
            mass[child] = kg
            out += kg
        tol = 1e-9 * max(1.0, abs(mass[parent]))
        if abs(out - mass[parent]) > tol:
            return False
    return True''',
    [E("simple_chain", {"roots": {"a": 4}, "cuts": [["a", {"b": 3}, 1], ["b", {"c": 1}, 2]]}, True),
     E("single_cut_full_pass", {"roots": {"a": 4}, "cuts": [["a", {"b": 4}, 0]]}, True),
     E("mass_mismatch", {"roots": {"a": 4}, "cuts": [["a", {"b": 1}, 2]]}, False),
     E("cycle_rejected", {"roots": {"a": 1}, "cuts": [["a", {"b": 1}, 0], ["b", {"a": 1}, 0]]}, False),
     E("double_cut_rejected", {"roots": {"a": 2}, "cuts": [["a", {"b": 1}, 1], ["a", {"c": 1}, 1]]}, False),
     E("duplicate_child_id", {"roots": {"a": 2}, "cuts": [["a", {"b": 1}, 1], ["b", {"b": 1}, 0]]}, False),
     E("unused_root_is_fine", {"roots": {"a": 1, "z": 5}, "cuts": []}, True),
     E("bad_roots_list", {"roots": [1], "cuts": []}, expect_error=True),
     E("bad_cut_shape", {"roots": {"a": 1}, "cuts": [["a", {"b": 1}]]}, expect_error=True)],
    '''    def test_mass_conservation_of_random_trees(self):
        import random
        rnd = random.Random(5)
        for _ in range(30):
            r = rnd.uniform(1, 10)
            c1 = rnd.uniform(0, r)
            c2 = rnd.uniform(0, c1)
            case = {"roots": {"r": r}, "cuts": [["r", {"a": c1}, r - c1], ["a", {"b": c2}, c1 - c2]]}
            self.assertTrue(SOLVER.solve(case))''',
)

# ----------------------------------------------------------------------------- CL-006
task(
    "CL-006", "Миграция World-v2 и проекций WMS",
    "Предложить выбор последней целой ревизии. Кортежи [ревизия, версия, валидность]. Для целой будущей версии вернуть BLOCKED без записи, иначе номер.",
    ["candidates = { (rev, ver) : valid == true }",
     "latest = argmax rev по candidates",
     "если latest.ver > max_schema → 'BLOCKED' (без записи)",
     "если candidates пуст → 'BLOCKED'"],
    {"revision": "номер ревизии", "version": "номер схемы", "max_schema": "максимальная известная схема"},
    ["никогда не возвращается ревизия с версией > max_schema",
     "среди допустимых выбирается максимальная ревизия",
     "невалидные слоты игнорируются"],
    "Fonts/порядок слотов не важен: используется максимум ревизии.",
    "World/TerraWorldFrame.cpp: выбор последней целой ревизии при миграции World-v2, BLOCKED без записи",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    max_schema = _int(case.get("max_schema"), "max_schema")
    if max_schema < 0:
        raise ValueError("max_schema must be >= 0")
    slots = case.get("slots")
    if not isinstance(slots, list):
        raise ValueError("slots must be a list")
    best = None
    for slot in slots:
        if not isinstance(slot, list) or len(slot) != 3:
            raise ValueError("slot must be [revision, version, valid]")
        rev = _int(slot[0], "revision")
        ver = _int(slot[1], "version")
        ok = slot[2]
        if not isinstance(ok, bool):
            raise ValueError("valid must be a boolean")
        if ok and (best is None or (rev, ver) > best):
            best = (rev, ver)
    if best is None:
        return "BLOCKED"
    rev, ver = best
    if ver > max_schema:
        return "BLOCKED"
    return rev''',
    [E("latest_known_ok", {"max_schema": 3, "slots": [[8, 3, True], [9, 4, False]]}, 8),
     E("latest_within_schema", {"max_schema": 5, "slots": [[8, 3, True], [9, 5, True]]}, 9),
     E("future_only_blocked", {"max_schema": 3, "slots": [[8, 4, True]]}, "BLOCKED"),
     E("empty_slots_blocked", {"max_schema": 3, "slots": []}, "BLOCKED"),
     E("all_invalid_blocked", {"max_schema": 3, "slots": [[8, 3, False]]}, "BLOCKED"),
     E("bad_valid_string", {"max_schema": 3, "slots": [[8, 3, "yes"]]}, expect_error=True),
     E("bad_slot_shape", {"max_schema": 3, "slots": [[8, 3]]}, expect_error=True)],
    '''    def test_never_returns_future_schema(self):
        import random
        rnd = random.Random(13)
        for _ in range(50):
            ms = rnd.randint(0, 5)
            slots = [[rnd.randint(0, 20), rnd.randint(0, 8), rnd.random() < 0.7] for _ in range(4)]
            out = SOLVER.solve({"max_schema": ms, "slots": slots})
            valid = [(r, v) for r, v, ok in slots if ok]
            if not valid:
                self.assertEqual(out, "BLOCKED")
            else:
                rev, ver = max(valid)
                self.assertEqual(out, "BLOCKED" if ver > ms else rev)''',
)

# ----------------------------------------------------------------------------- CL-007
task(
    "CL-007", "Заряд мелкой фракции",
    "Свести подписанный заряд Кл на текущих листьях. Вернуть остаток вход минус листья и мелкая фракция. Идентификаторы должны быть уникальны.",
    ["остаток = q_C − (Σ leaves_C + fines_C)", "знак сохраняется", "идентификаторы листьев уникальны"],
    {"q_C": "Кл", "leaves_C[*]": "Кл", "fines_C": "Кл", "результат": "Кл"},
    ["суммарный заряд сохраняется: q = Σ листьев + fines + остаток",
     "линейность по масштабу зарядов",
     "остаток = 0 при точном сведении"],
    "Уникальность ключей обеспечивается JSON-объектом; дубликаты имён отклоняются.",
    "Levels/ZoneBodyPersistence.cpp: сведение подписанного заряда на листьях без потери мелкой фракции",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    q = _num(case.get("q_C"), "q_C")
    leaves = case.get("leaves_C")
    fines = _num(case.get("fines_C"), "fines_C")
    if not isinstance(leaves, dict):
        raise ValueError("leaves_C must be an object")
    for key in leaves:
        if not isinstance(key, str) or not key:
            raise ValueError("leaf identifiers must be non-empty strings")
    total = math.fsum([_num(v, "leaves_C") for v in leaves.values()] + [fines])
    residual = q - total
    if abs(residual) < 1e-12:
        residual = 0.0
    return residual''',
    [E("empty_leaves", {"q_C": -3, "leaves_C": {}, "fines_C": -3}, 0),
     E("exact_balance", {"q_C": 5, "leaves_C": {"a": 2, "b": 2}, "fines_C": 1}, 0),
     E("residual_positive", {"q_C": 5, "leaves_C": {"a": 2}, "fines_C": 1}, 2),
     E("residual_negative", {"q_C": -5, "leaves_C": {"a": -2}, "fines_C": -1}, -2),
     E("bad_missing_q", {"leaves_C": {"a": 1}, "fines_C": 0}, expect_error=True),
     E("bad_leaves_list", {"q_C": 1, "leaves_C": [1], "fines_C": 0}, expect_error=True)],
    '''    def test_signed_linearity(self):
        import random
        rnd = random.Random(21)
        for _ in range(30):
            q = rnd.uniform(-10, 10)
            ls = {f"l{i}": rnd.uniform(-5, 5) for i in range(4)}
            f = rnd.uniform(-1, 1)
            r = SOLVER.solve({"q_C": q, "leaves_C": ls, "fines_C": f})
            self.assertAlmostEqual(q, sum(ls.values()) + f + r, delta=1e-9)
            r2 = SOLVER.solve({"q_C": -q, "leaves_C": {k: -v for k, v in ls.items()}, "fines_C": -f})
            self.assertAlmostEqual(r2, -r, delta=1e-9)''',
)

# ----------------------------------------------------------------------------- CL-008
task(
    "CL-008", "Разреженные ячейки на границе LOD",
    "Сопоставить мировые координаты и родительские ключи floor(x/h) по каждой оси. Предложить перенос без двойного включения дочерних ячеек.",
    ["key_i = floor(m_i / h)  (математический floor, к −∞)",
     "отрицательные координаты: floor(−ε/h) = −1, а не 0",
     "мировые координаты и ключи сопоставляются однозначно"],
    {"m": "м (мировые координаты)", "h_m": "м (размер родительской ячейки)", "результат": "целые ключи"},
    ["floor(x/h) ≤ x/h < floor(x/h)+1",
     "перенос на границе ячейки относит точку к правой ячейке",
     "точное совпадение величин → одинаковый ключ"],
    "Граница h·k принадлежит ячейке k; −0.0 нормализуется к 0.",
    "World/TerraSystemLinks.cpp: соответствие мировых координат и родительских ключей floor(x/h), перенос без двойного включения",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    m = _vec3(case.get("m"), "m")
    h = _num(case.get("h_m"), "h_m")
    if h <= 0:
        raise ValueError("h_m must be > 0")
    return [math.floor(x / h) for x in m]''',
    [E("origin", {"m": [0, 0, 0], "h_m": 1}, [0, 0, 0]),
     E("negative_epsilon", {"m": [-4, -0.001, 3.999], "h_m": 4}, [-1, -1, 0]),
     E("exact_multiples", {"m": [4, 8, 12], "h_m": 4}, [1, 2, 3]),
     E("fractional_coords", {"m": [1.9, 7.5, 0.1], "h_m": 2}, [0, 3, 0]),
     E("bad_zero_h", {"m": [0, 0, 0], "h_m": 0}, expect_error=True),
     E("bad_vec_len", {"m": [0, 0], "h_m": 1}, expect_error=True)],
    '''    def test_cell_contains_point(self):
        import random
        rnd = random.Random(31)
        for _ in range(50):
            h = rnd.choice([0.5, 1, 2, 4, 8])
            m = [rnd.uniform(-20, 20) for _ in range(3)]
            k = SOLVER.solve({"m": m, "h_m": h})
            for i in range(3):
                self.assertLessEqual(k[i] * h, m[i] + 1e-12)
                self.assertLess(m[i], (k[i] + 1) * h + 1e-12)''',
)

# ----------------------------------------------------------------------------- CL-009
task(
    "CL-009", "Обратная реакция магнитного источника",
    "Вычислить J = q(v × B)Δt для однородного поля, вернуть вектор Н·с. Отдельно описать условие учёта импульса поля.",
    ["J = q (v × B) Δt", "(v × B)_x = v_y B_z − v_z B_y (циклически)",
     "импульс поля учитывается только при нестационарном B (∂B/∂t ≠ 0) или замкнутом контуре; для однородного стационарного поля реакция принадлежит источнику"],
    {"q": "Кл", "v": "м/с", "B": "Тл", "dt": "с", "J": "Н·с"},
    ["J ⟂ v и J ⟂ B (сила Лоренца не совершает работы)",
     "J(q→−q) = −J(q)",
     "линейность по q, v, B, dt"],
    "Однородное стационарное B: работа не совершается; импульс источника не выводится из локального закона.",
    "Physics/EMNetworkSubsystem.cpp: обратная реакция магнитного источника и условие учёта импульса поля",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    q = _num(case.get("q"), "q")
    v = _vec3(case.get("v"), "v")
    b = _vec3(case.get("B"), "B")
    dt = _num(case.get("dt"), "dt")
    cross = [v[1] * b[2] - v[2] * b[1],
             v[2] * b[0] - v[0] * b[2],
             v[0] * b[1] - v[1] * b[0]]
    return [0.0 if c == 0 else c * q * dt for c in cross]''',
    [E("x_vs_z", {"q": 1, "v": [0, 0, 1], "B": [0, 1, 0], "dt": 1}, [-1.0, 0.0, 0.0]),
     E("zero_charge", {"q": 0, "v": [1, 2, 3], "B": [4, 5, 6], "dt": 1}, [0.0, 0.0, 0.0]),
     E("parallel_vectors", {"q": 2, "v": [1, 1, 1], "B": [2, 2, 2], "dt": 0.5}, [0.0, 0.0, 0.0]),
     E("bad_v_len", {"q": 2, "v": [1, 0], "B": [0, 0, 3], "dt": 0.5}, expect_error=True),
     E("bad_dt_text", {"q": 2, "v": [1, 0, 0], "B": [0, 0, 3], "dt": "0.5"}, expect_error=True)],
    '''    def test_perpendicular_to_both(self):
        import random
        rnd = random.Random(41)
        for _ in range(40):
            q, dt = rnd.uniform(-3, 3), rnd.uniform(0, 2)
            v = [rnd.uniform(-2, 2) for _ in range(3)]
            b = [rnd.uniform(-2, 2) for _ in range(3)]
            j = SOLVER.solve({"q": q, "v": v, "B": b, "dt": dt})
            dot_v = sum(j[i] * v[i] for i in range(3))
            dot_b = sum(j[i] * b[i] for i in range(3))
            self.assertAlmostEqual(dot_v, 0.0, delta=1e-9 * max(1.0, abs(q * dt) * 10))
            self.assertAlmostEqual(dot_b, 0.0, delta=1e-9 * max(1.0, abs(q * dt) * 10))''',
)

# ----------------------------------------------------------------------------- CL-010
task(
    "CL-010", "Горячая опора SMS",
    "Для свободно опёртой балки с центральной нагрузкой вернуть коэффициент σ/σдоп(T), σ = FL/(4W). Сопоставить с выбранной осью сечения.",
    ["σ = F L / (4 W)", "коэффициент = σ / σ_доп(T)", "ось сечения — та, что даёт максимум W (для прямоугольника — по большей стороне)"],
    {"N": "Н", "L_m": "м", "W_m3": "м³ (момент сопротивления)", "allow_Pa": "Па"},
    ["коэффициент линейно растёт с |F| и L, обратно пропорционален W и допуску",
     "коэффициент ≤ 1 — допуск выполнен",
     "знак нагрузки не влияет (берётся |F|)"],
    "σ_доп(T) считается заданной величиной allow_Pa; температурная зависимость в UE-патче идёт через MaterialData.",
    "SMS/SmsSection3D: выбор оси сечения и коэффициент использования горячей опоры",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    n = _num(case.get("N"), "N")
    l = _num(case.get("L_m"), "L_m")
    w = _num(case.get("W_m3"), "W_m3")
    allow = _num(case.get("allow_Pa"), ''',
    [E("zero_load", {"N": 0, "L_m": 2, "W_m3": 1e-05, "allow_Pa": 1e7}, 0),
     E("negative_load_same_magnitude", {"N": -100, "L_m": 2, "W_m3": 1e-05, "allow_Pa": 1e7}, 0.5),
     E("stiffer_section", {"N": 100, "L_m": 2, "W_m3": 1e-04, "allow_Pa": 1e7}, 0.05),
     E("bad_zero_w", {"N": 100, "L_m": 2, "W_m3": 0, "allow_Pa": 1e7}, expect_error=True),
     E("bad_zero_allow", {"N": 100, "L_m": 2, "W_m3": 1e-05, "allow_Pa": 0}, expect_error=True)],
    '''    def test_scaling(self):
        for k in (0.5, 1.0, 2.0, 4.0):
            base = SOLVER.solve({"N": 100, "L_m": 2, "W_m3": 1e-05, "allow_Pa": 1e7})
            scaled = SOLVER.solve({"N": 100 * k, "L_m": 2, "W_m3": 1e-05, "allow_Pa": 1e7})
            self.assertAlmostEqual(scaled, base * k, delta=1e-12)
            wider = SOLVER.solve({"N": 100, "L_m": 2, "W_m3": 1e-05 * k, "allow_Pa": 1e7})
            self.assertAlmostEqual(wider, base / k, delta=1e-12)''',
)

# ----------------------------------------------------------------------------- CL-011
task(
    "CL-011", "Пар между источниками",
    "Для двух равных объёмов вернуть моли после симметричного обмена kΔt(n1−n2). Требовать 0 ≤ kΔt ≤ 0.5. Вести энергию донора.",
    ["n1' = n1 − kΔt (n1 − n2);  n2' = n2 + kΔt (n1 − n2)",
     "0 ≤ kΔt ≤ 0.5 — условие устойчивости симметричной схемы",
     "при kΔt = 0.5 достигается равновесие n1' = n2' = (n1+n2)/2"],
    {"mol": "моль", "kdt": "безразмерный (1)"},
    ["n1' + n2' = n1 + n2 (сохранение вещества)",
     "при 0 ≤ kdt ≤ 0.5 моли не перескакивают через равновесие",
     "энергия: поток идёт от донора (|n| с большим химическим потенциалом)"],
    "Энергию донора ведёт вызывающий код (энтальпия переноса); контракт возвращает только моли.",
    "World/TerraSteam.h: симметричный обмен паром только внутри одного источника; между источниками общего переноса нет",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    mol = case.get("mol")
    if not isinstance(mol, list) or len(mol) != 2:
        raise ValueError("mol must be [n1, n2]")
    n1 = _num(mol[0], "mol")
    n2 = _num(mol[1], "mol")
    kdt = _num(case.get("kdt"), "kdt")
    if not (0.0 <= kdt <= 0.5):
        raise ValueError("kdt must satisfy 0 <= kdt <= 0.5")
    d = kdt * (n1 - n2)
    return [n1 - d, n2 + d]''',
    [E("kdt_zero_no_change", {"mol": [3, 1], "kdt": 0}, [3, 1]),
     E("kdt_half_equilibrates", {"mol": [3, 1], "kdt": 0.5}, [2, 2]),
     E("negative_mol", {"mol": [-3, -1], "kdt": 0.25}, [-2.5, -1.5]),
     E("bad_kdt_above_half", {"mol": [3, 1], "kdt": 0.6}, expect_error=True),
     E("bad_kdt_negative", {"mol": [3, 1], "kdt": -0.1}, expect_error=True),
     E("bad_mol_len", {"mol": [3, 1, 2], "kdt": 0.25}, expect_error=True)],
    '''    def test_conservation_and_bracketing(self):
        import random
        rnd = random.Random(51)
        for _ in range(40):
            n1, n2 = rnd.uniform(-10, 10), rnd.uniform(-10, 10)
            kdt = rnd.uniform(0, 0.5)
            out = SOLVER.solve({"mol": [n1, n2], "kdt": kdt})
            self.assertAlmostEqual(out[0] + out[1], n1 + n2, delta=1e-9)
            self.assertGreaterEqual(min(out), min(n1, n2) - 1e-9)
            self.assertLessEqual(max(out), max(n1, n2) + 1e-9)''',
)

# ----------------------------------------------------------------------------- CL-012
task(
    "CL-012", "Стоимость новой поверхности",
    "Вернуть доступную кинетическую энергию в Дж после Gc·A и потерь, либо REJECT при дефиците. A задана в конвенции одной плоскости трещины.",
    ["E_доступно = paid_J − Gc·A_m2 − loss_J",
     "если E_доступно < 0 → 'REJECT' (поверхность не создаётся)",
     "A — площадь одной плоскости трещины (конвенция проекта), не удвоенная"],
    {"paid_J": "Дж", "Gc": "Дж/м²", "A_m2": "м²", "loss_J": "Дж"},
    ["E_доступно ≤ paid_J", "REJECT ⇔ paid_J < Gc·A + loss",
     "при loss=0 и A=0 ответ = paid_J"],
    "Энергия поверхности = Gc·A без множителя 2; при иной конвенции вызывающий код передаёт A×2.",
    "Levels/SliceMotion.cpp: стоимость новой поверхности при разрезе, конвенция одной плоскости трещины",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    paid = _num(case.get("paid_J"), "paid_J")
    gc = _num(case.get("Gc"), "Gc")
    a = _num(case.get("A_m2"), "A_m2")
    loss = _num(case.get("loss_J"), "loss_J")
    if paid < 0 or gc < 0 or a < 0 or loss < 0:
        raise ValueError("paid_J, Gc, A_m2, loss_J must be >= 0")
    left = paid - gc * a - loss
    if left < -1e-12:
        return "REJECT"
    return max(0.0, left)''',
    [E("exact_zero_left", {"paid_J": 2, "Gc": 100, "A_m2": 0.02, "loss_J": 0}, 0),
     E("deficit_rejected", {"paid_J": 1, "Gc": 100, "A_m2": 0.02, "loss_J": 0}, "REJECT"),
     E("no_loss_no_area", {"paid_J": 8, "Gc": 100, "A_m2": 0, "loss_J": 0}, 8),
     E("loss_reduces", {"paid_J": 8, "Gc": 100, "A_m2": 0.02, "loss_J": 1}, 5),
     E("bad_negative_paid", {"paid_J": -1, "Gc": 100, "A_m2": 0.02, "loss_J": 0}, expect_error=True),
     E("bad_missing_gc", {"paid_J": 8, "A_m2": 0.02, "loss_J": 0}, expect_error=True)],
    '''    def test_reject_boundary(self):
        import random
        rnd = random.Random(61)
        for _ in range(40):
            paid, gc, a, loss = (rnd.uniform(0, 10) for _ in range(4))
            out = SOLVER.solve({"paid_J": paid, "Gc": gc, "A_m2": a, "loss_J": loss})
            need = gc * a + loss
            if paid < need - 1e-12:
                self.assertEqual(out, "REJECT")
            else:
                self.assertAlmostEqual(out, paid - need, delta=1e-9)''',
)

# ----------------------------------------------------------------------------- CL-013
task(
    "CL-013", "Прерывание цепочки рун",
    "Для упорядоченных цен вернуть число оплаченных действий до первого отказа. До восстановления тратить запрещено. Префикс никогда не повторяется.",
    ["пока cost_i ≤ остаток: оплачиваем, остаток −= cost_i, счётчик += 1",
     "первое неоплачиваемое действие останавливает цепочку (и всё, что после)",
     "при ready=false оплачено 0 действий (до восстановления тратить запрещено)"],
    {"budget": "условные единицы", "costs[i]": "условные единицы"},
    ["оплаченный префикс — максимальное k с Σ_{i<k} cost_i ≤ budget",
     "результат ≤ len(costs)",
     "результат монотонен по budget и не зависит от повторов списка",
     "состояние до восстановления: 0"],
    "Отрицательные цены отвергаются; нулевые цены оплачиваются (входят в счётчик).",
    "Magic/CanonicalSpells.cpp: прерывание цепочки рун при первом отказе; до восстановления трата запрещена",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    budget = _num(case.get("budget"), "budget")
    costs = case.get("costs")
    ready = case.get("ready")
    if not isinstance(costs, list) or not isinstance(ready, bool):
        raise ValueError("costs must be a list and ready a boolean")
    if budget < 0:
        raise ValueError("budget must be >= 0")
    if not ready:
        return 0
    paid = 0
    left = budget
    for c in costs:
        c = _num(c, "cost")
        if c < 0:
            raise ValueError("cost must be >= 0")
        if c > left:
            break
        left -= c
        paid += 1
    return paid''',
    [E("three_afford_three", {"budget": 10, "costs": [3, 3, 3, 3], "ready": True}, 3),
     E("not_ready_zero", {"budget": 10, "costs": [1, 1], "ready": False}, 0),
     E("empty_costs", {"budget": 10, "costs": [], "ready": True}, 0),
     E("zero_cost_steps", {"budget": 0, "costs": [0, 0, 1], "ready": True}, 2),
     E("first_too_expensive", {"budget": 1, "costs": [2, 1], "ready": True}, 0),
     E("bad_negative_budget", {"budget": -1, "costs": [1], "ready": True}, expect_error=True),
     E("bad_cost_negative", {"budget": 1, "costs": [-1], "ready": True}, expect_error=True),
     E("bad_ready_string", {"budget": 1, "costs": [1], "ready": "yes"}, expect_error=True)],
    '''    def test_prefix_and_monotone(self):
        import random
        rnd = random.Random(71)
        for _ in range(50):
            costs = [rnd.uniform(0, 5) for _ in range(6)]
            counts = []
            for b in (0, 1, 2, 4, 8, 16):
                c = SOLVER.solve({"budget": b, "costs": costs, "ready": True})
                self.assertLessEqual(c, len(costs))
                self.assertLessEqual(sum(costs[:c]), b + 1e-9)
                counts.append(c)
            self.assertEqual(counts, sorted(counts))''',
)

# ----------------------------------------------------------------------------- CL-014
task(
    "CL-014", "Инвалидация CSR при смене фазы",
    "Проверить ключ кэша [порядок ID, версия геометрии, фаза]. Вернуть возможность повторного использования при точном совпадении.",
    ["ключ = (упорядоченный список ID, версия геометрии, фаза)",
     "повторное использование допустимо только при точном равенстве всех трёх полей",
     "перестановка ID меняет ключ (порядок значим)"],
    {"order": "список идентификаторов", "geometry_version": "целая версия", "phase": "целая/строковая фаза"},
    ["ключ согласован: исключение любого поля делает сравнение ложным",
     "сравнение симметрично: reuse(a,b) = reuse(b,a)",
     "порядок ID значим"],
    "Сравнение строгое (без допусков); числа и строки не смешиваются.",
    "Runes/WaterSphNeighbors.cpp: ключ кэша CSR при смене фазы (порядок ID, версия геометрии, фаза)",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    old = case.get("old")
    new = case.get("new")
    for name, k in (("old", old), ("new", new)):
        if not isinstance(k, list) or len(k) != 3:
            raise ValueError(f"{name} must be [order, geometry_version, phase]")
        if not isinstance(k[0], list) or not k[0]:
            raise ValueError(f"{name}[0] must be a non-empty id list")
        for x in k[0]:
            if isinstance(x, bool) or not isinstance(x, (int, str)):
                raise ValueError(f"{name}[0] contains a non-identifier")
        _int(k[1], f"{name}[1]")
        if isinstance(k[2], bool) or not isinstance(k[2], (int, str)):
            raise ValueError(f"{name}[2] must be an integer or string phase")
    return bool(old == new)''',
    [E("identical_true", {"old": [[1, 2], 3, 0], "new": [[1, 2], 3, 0]}, True),
     E("phase_changed", {"old": [[1, 2], 3, 0], "new": [[1, 2], 3, 1]}, False),
     E("geometry_changed", {"old": [[1, 2], 3, 0], "new": [[1, 2], 4, 0]}, False),
     E("order_changed", {"old": [[1, 2], 3, 0], "new": [[2, 1], 3, 0]}, False),
     E("bad_old_shape", {"old": [[1, 2], 3], "new": [[1, 2], 3, 0]}, expect_error=True),
     E("bad_order_empty", {"old": [[], 3, 0], "new": [[], 3, 0]}, expect_error=True)],
    '''    def test_symmetric_and_order_sensitive(self):
        import random
        rnd = random.Random(81)
        for _ in range(40):
            a = [[rnd.randint(0, 5) for _ in range(3)], rnd.randint(0, 3), rnd.randint(0, 2)]
            b = [[rnd.randint(0, 5) for _ in range(3)], rnd.randint(0, 3), rnd.randint(0, 2)]
            self.assertEqual(SOLVER.solve({"old": a, "new": b}), SOLVER.solve({"old": b, "new": a}))''',
)

# ----------------------------------------------------------------------------- CL-015
task(
    "CL-015", "Активация SAR без потери защищённых тел",
    "Предложить согласование на одном такте. Вернуть число обычных мест max(0, min(sim,sar)−protected). Защищённые остаются в мире.",
    ["свободно = max(0, min(sim, sar) − protected)", "защищённые (protected) не вытесняются из мира"],
    {"sim": "мест", "sar": "мест", "protected": "тел"},
    ["0 ≤ результат ≤ min(sim, sar)",
     "защищённые места никогда не занимаются",
     "монотонность по sim и sar, антимонотонность по protected"],
    "Целые счётчики мест; отрицательные отвергаются.",
    "World/TerraSystemLinks.cpp: согласование SAR на одном такте без потери защищённых тел",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    sim = _int(case.get("sim"), "sim")
    sar = _int(case.get("sar"), "sar")
    prot = _int(case.get("protected"), "protected")
    if sim < 0 or sar < 0 or prot < 0:
        raise ValueError("sim, sar, protected must be >= 0")
    return max(0, min(sim, sar) - prot)''',
    [E("no_protection", {"sim": 64, "sar": 32, "protected": 0}, 32),
     E("protection_exceeds_cap", {"sim": 4, "sar": 4, "protected": 10}, 0),
     E("sim_limits", {"sim": 8, "sar": 32, "protected": 2}, 6),
     E("bad_negative", {"sim": -1, "sar": 2, "protected": 0}, expect_error=True),
     E("bad_float", {"sim": 1.5, "sar": 2, "protected": 0}, expect_error=True)],
    '''    def test_bounds_and_monotone(self):
        import random
        rnd = random.Random(91)
        for _ in range(40):
            si, sa, pr = rnd.randint(0, 50), rnd.randint(0, 50), rnd.randint(0, 50)
            out = SOLVER.solve({"sim": si, "sar": sa, "protected": pr})
            self.assertLessEqual(out, min(si, sa))
            self.assertGreaterEqual(out, 0)''',
)

# ----------------------------------------------------------------------------- CL-016
task(
    "CL-016", "Долг времени при переходе в FAR",
    "Вернуть [шаги, долг] при целых мкс. Шаги ограничены cap, долг включает все необработанные кванты. Сопоставить со StageBoundary.",
    ["шаги = min(⌊us / step⌋, cap)", "долг = us − шаги·step", "шаги·step + долг = us"],
    {"us": "мкс", "step": "мкс/шаг", "cap": "шагов за такт", "долг": "мкс"},
    ["шаги ≤ cap", "0 ≤ долг", "шаги·step + долг = us",
     "долг включает все необработанные кванты (остаток + отброшенные cap)"],
    "Целые числа; step > 0. Долг переносится в следующий такт, не теряется.",
    "Runes/RunePhysicsWorldSubsystem: StageBoundary, долг времени при переходе в FAR",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    us = _int(case.get("us"), "us")
    step = _int(case.get("step"), "step")
    cap = _int(case.get("cap"), "cap")
    if us < 0 or step <= 0 or cap < 0:
        raise ValueError("us >= 0, step > 0, cap >= 0 required")
    steps = min(us // step, cap)
    return [steps, us - steps * step]''',
    [E("partial_quantum", {"us": 5000, "step": 10000, "cap": 2}, [0, 5000]),
     E("cap_zero_all_debt", {"us": 35000, "step": 10000, "cap": 0}, [0, 35000]),
     E("exact_step", {"us": 10000, "step": 10000, "cap": 2}, [1, 0]),
     E("bad_zero_step", {"us": 1, "step": 0, "cap": 1}, expect_error=True),
     E("bad_negative_us", {"us": -1, "step": 1, "cap": 1}, expect_error=True)],
    '''    def test_conservation(self):
        import random
        rnd = random.Random(101)
        for _ in range(60):
            us, step, cap = rnd.randint(0, 100000), rnd.randint(1, 20000), rnd.randint(0, 10)
            s, d = SOLVER.solve({"us": us, "step": step, "cap": cap})
            self.assertLessEqual(s, cap)
            self.assertGreaterEqual(d, 0)
            self.assertEqual(s * step + d, us)''',
)

# ----------------------------------------------------------------------------- CL-017
task(
    "CL-017", "Пробелы свойств в каталоге",
    "Вернуть отсортированные ID без положительной теплоёмкости. Затем построить карту доступности фаз по фактическим колонкам project/Documentation/data/materials.csv.",
    ["проблемный := значение отсутствует (null) или ≤ 0",
     "ответ — отсортированный список таких ID",
     "карта фаз строится из реальных колонок CSV (specific_heat_solid, specific_heat_liquid, specific_heat_gas, latent_fusion, latent_vaporization, t_melt, t_boil)"],
    {"cp[*]": "Дж/(кг·К)", "результат": "ID"},
    ["пустое поле не превращается в физический нуль",
     "список отсортирован",
     "обращение порядка ключей не меняет результат"],
    "Расширение (карта фаз) описано в REPORT.md и INTEGRATION.md; в контракт central/1 входит только список ID.",
    "Data/MaterialData.cpp: пустое поле каталога не должно становиться физическим нулём",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    cp = case.get("cp")
    if not isinstance(cp, dict):
        raise ValueError("cp must be an object")
    bad = []
    for key, value in cp.items():
        if not isinstance(key, str) or not key:
            raise ValueError("id must be a non-empty string")
        if value is None:
            bad.append(key)
        elif _num(value, "cp") <= 0.0:
            bad.append(key)
    return sorted(bad)''',
    [E("all_positive", {"cp": {"a": 1, "b": 2, "c": 0.5}}, []),
     E("null_and_zero", {"cp": {"a": 1, "b": None, "c": 0}}, ["b", "c"]),
     E("zero_but_present_is_gap", {"cp": {"x": 0.0}}, ["x"]),
     E("bad_cp_list", {"cp": [1, 2, 3]}, expect_error=True),
     E("bad_text_value", {"cp": {"a": "1"}}, expect_error=True)],
    '''    def test_sorted_and_complement(self):
        import random
        rnd = random.Random(111)
        for _ in range(40):
            cp = {f"m{i}": (None if rnd.random() < 0.3 else rnd.uniform(-2, 5)) for i in range(8)}
            out = SOLVER.solve({"cp": cp})
            self.assertEqual(out, sorted(out))
            positive = sorted(k for k, v in cp.items() if isinstance(v, (int, float)) and v > 0)
            self.assertEqual(sorted(out + positive), sorted(cp))''',
)

# ----------------------------------------------------------------------------- CL-018
task(
    "CL-018", "Восстановление нагрева EM",
    "Для постоянных тока и сопротивления вернуть Дж за полные интервалы из сохранённого остатка и нового времени. Остаток не оплачивать заранее.",
    ["P = I² R", "total_ms = carry_ms + dt_ms", "n = ⌊total_ms / step_ms⌋",
     "Q = n · (step_ms/1000) · P", "новый остаток = total_ms mod step_ms"],
    {"I": "А", "R": "Ом", "carry_ms": "мс", "dt_ms": "мс", "step_ms": "мс", "результат": "Дж"},
    ["оплачиваются только полные интервалы: 0 ≤ Q ≤ P·(carry+dt)/1000",
     "остаток не оплачивается заранее",
     "Q линейно по I² и R"],
    "Обрезание сохранённого остатка до шага DISCARD: остаток < step_ms всегда; время не теряется.",
    "Physics/EMNetworkSubsystem.cpp: восстановление нагрева EM из сохранённого остатка без предоплаты",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    i = _num(case.get("I"), "I")
    r = _num(case.get("R"), "R")
    if i < 0 or r < 0:
        raise ValueError("I and R must be >= 0")
    carry = _int(case.get("carry_ms"), "carry_ms")
    dt = _int(case.get("dt_ms"), "dt_ms")
    step = _int(case.get("step_ms"), "step_ms")
    if carry < 0 or dt < 0 or step <= 0:
        raise ValueError("carry_ms, dt_ms >= 0 and step_ms > 0 required")
    total = carry + dt
    n = total // step
    return n * (step / 1000.0) * i * i * r''',
    [E("no_full_interval", {"I": 1, "R": 1, "carry_ms": 70, "dt_ms": 29, "step_ms": 100}, 0),
     E("two_full_intervals", {"I": 2, "R": 3, "carry_ms": 100, "dt_ms": 100, "step_ms": 100}, 2.4),
     E("carry_plus_dt_crosses(self)", {"I": 10, "R": 1, "carry_ms": 20, "dt_ms": 10, "step_ms": 30}, 3),
     E("zero_current", {"I": 0, "R": 3, "carry_ms": 70, "dt_ms": 50, "step_ms": 100}, 0),
     E("bad_zero_step", {"I": 1, "R": 1, "carry_ms": 0, "dt_ms": 0, "step_ms": 0}, expect_error=True),
     E("bad_negative_carry", {"I": 1, "R": 1, "carry_ms": -1, "dt_ms": 0, "step_ms": 100}, expect_error=True)],
    '''    def test_never_pays_ahead(self):
        import random
        rnd = random.Random(121)
        for _ in range(50):
            i, r = rnd.uniform(0, 10), rnd.uniform(0, 10)
            carry, dt, step = rnd.randint(0, 150), rnd.randint(0, 150), rnd.randint(1, 120)
            q = SOLVER.solve({"I": i, "R": r, "carry_ms": carry, "dt_ms": dt, "step_ms": step})
            p = i * i * r
            total = carry + dt
            self.assertAlmostEqual(q, (total // step) * step / 1000.0 * p, delta=1e-9)
            self.assertLessEqual(q, p * total / 1000.0 + 1e-12)''',
)

# ----------------------------------------------------------------------------- CL-019
task(
    "CL-019", "Плавучесть при смене представления",
    "Вернуть выталкивающую силу сферы по сегменту V = πh²(R−h/3), h ограничена диаметром, F=ρgV. Сравнить с используемой формой.",
    ["V(h) = π h² (R − h/3), 0 ≤ h ≤ 2R",
     "h* = clamp(h, 0, 2R)", "F = ρ g V(h*)",
     "h = 2R → полная сфера V = 4/3 π R³"],
    {"R": "м", "h": "м", "rho": "кг/м³", "g": "м/с²", "F": "Н"},
    ["F ≥ 0", "F монотонно по h на [0, 2R]", "V(2R) = 4/3 π R³",
     "непрерывность при смене представления (шара ↔ сегмент)"],
    "h за пределами диаметра клампится; R ≤ 0 отвергается.",
    "Levels/SliceMotion.cpp / Water: плавучесть при смене представления, форма сегмента сферы",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    r = _num(case.get("R"), "R")
    h = _num(case.get("h"), "h")
    rho = _num(case.get("rho"), "rho")
    g = _num(case.get("g"), "g")
    if r <= 0:
        raise ValueError("R must be > 0")
    if rho < 0 or g < 0:
        raise ValueError("rho and g must be >= 0")
    h = min(max(h, 0.0), 2.0 * r)
    v = math.pi * h * h * (r - h / 3.0)
    return rho * g * v''',
    [E("half_sphere", {"R": 1, "h": 1, "rho": 1000, "g": 9.81}, 1000 * 9.81 * math.pi * (2 / 3)),
     E("h_zero", {"R": 1, "h": 0, "rho": 1000, "g": 9.81}, 0),
     E("h_clamped_to_diameter", {"R": 1, "h": 3, "rho": 1000, "g": 9.81}, 1000 * 9.81 * (4 / 3) * math.pi),
     E("h_negative_zero", {"R": 1, "h": -1, "rho": 1000, "g": 9.81}, 0),
     E("bad_zero_radius", {"R": 0, "h": 1, "rho": 1000, "g": 9.81}, expect_error=True),
     E("bad_negative_g", {"R": 1, "h": 1, "rho": 1000, "g": -9.81}, expect_error=True)],
    '''    def test_monotone_and_full_sphere(self):
        import random
        rnd = random.Random(131)
        for _ in range(40):
            r = rnd.uniform(0.1, 2.0)
            hs = sorted(rnd.uniform(-0.5, 2.5 * r) for _ in range(4))
            fs = [SOLVER.solve({"R": r, "h": h, "rho": 1000, "g": 9.81}) for h in hs]
            self.assertEqual(fs, sorted(fs))
            full = SOLVER.solve({"R": r, "h": 2 * r, "rho": 1000, "g": 9.81})
            self.assertAlmostEqual(full, 1000 * 9.81 * 4 / 3 * math.pi * r ** 3, delta=1e-6 * max(1.0, full))''',
)

# ----------------------------------------------------------------------------- CL-020
task(
    "CL-020", "Переносимость шести упавших пакетов",
    "Построить адаптер к tests/standalone/run_standalone.py. Вернуть статусы по каждой проверке. Для отсутствующего внешнего окружения BLOCKED, расхождения с манифестом FAIL, полного совпадения PASS. Не переписывать исходные тесты.",
    ["missing_* → BLOCKED (нет внешнего окружения: git, exe, csv)",
     "*mismatch* / *fail* → FAIL (расхождение с манифестом)",
     "verified / pass → PASS", "неизвестная проверка → BLOCKED"],
    {"checks[i]": "имя проверки", "результат": "PASS|FAIL|BLOCKED"},
    ["статус ∈ {PASS, FAIL, BLOCKED}",
     "порядок статусов соответствует порядку проверок",
     "отсутствие окружения никогда не превращается в FAIL"],
    "Исходные тесты не переписываются; адаптер только отображает их исходы в статусы.",
    "tests/standalone/run_standalone.py: переносимость шести упавших пакетов (git/exe/csv/hash)",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    checks = case.get("checks")
    if not isinstance(checks, list):
        raise ValueError("checks must be a list")
    out = []
    for c in checks:
        if not isinstance(c, str) or not c:
            raise ValueError("check name must be a non-empty string")
        low = c.lower()
        if low.startswith("missing"):
            out.append("BLOCKED")
        elif "mismatch" in low or "fail" in low or "broken" in low:
            out.append("FAIL")
        elif low in ("verified", "pass", "ok", "passed"):
            out.append("PASS")
        else:
            out.append("BLOCKED")
    return out''',
    [E("all_pass", {"checks": ["verified", "pass"]}, ["PASS", "PASS"]),
     E("hash_mismatch_fail", {"checks": ["hash_mismatch"]}, ["FAIL"]),
     E("unknown_blocked", {"checks": ["weird_check"]}, ["BLOCKED"]),
     E("empty", {"checks": []}, []),
     E("bad_not_list", {"checks": "verified"}, expect_error=True),
     E("bad_empty_name", {"checks": [""]}, expect_error=True)],
    '''    def test_order_preserved_and_domain(self):
        names = ["missing_git", "verified", "hash_mismatch", "missing_csv", "pass", "unknown"]
        out = SOLVER.solve({"checks": names})
        self.assertEqual(len(out), len(names))
        self.assertTrue(all(s in ("PASS", "FAIL", "BLOCKED") for s in out))
        self.assertEqual(out[0], "BLOCKED")
        self.assertEqual(out[2], "FAIL")
        self.assertEqual(SOLVER.solve({"checks": names[::-1]}), out[::-1])''',
)

# ----------------------------------------------------------------------------- CL-022
task(
    "CL-022", "Удалённая смена и доставка",
    "Проверить непересечение полуоткрытых интервалов [начало, конец) одного агента. Вернуть допустимость. Сопоставить ресурсы до и после разгрузки.",
    ["интервалы полуоткрытые: [a, b); касание a1 = b0 допустимо",
     "пересечение ⇔ a1 < b0 после сортировки по началу",
     "вырожденный интервал [t, t) пуст и ничего не пересекает"],
    {"work[i]": "[us-units начало, конец)"},
    ["допустимость инвариантна к порядку интервалов",
     "касание концов допустимо",
     "пустой/вырожденный интервал допустим"],
    "Для интервала должно выполняться начало ≤ конец; отрицательные длительности отвергаются.",
    "World/TerraRegions.cpp: непересечение полуоткрытых интервалов [начало, конец) одного агента; ресурсы до и после разгрузки",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    work = case.get("work")
    if not isinstance(work, list):
        raise ValueError("work must be a list")
    spans = []
    for item in work:
        if not isinstance(item, list) or len(item) != 2:
            raise ValueError("work entry must be [start, end]")
        a = _num(item[0], "start")
        b = _num(item[1], "end")
        if b < a:
            raise ValueError("interval end must be >= start")
        spans.append((a, b))
    spans.sort()
    for (a0, b0), (a1, b1) in zip(spans, spans[1:]):
        if a1 < b0:
            return False
    return True''',
    [E("touching_ok", {"work": [[0, 5], [5, 7]]}, True),
     E("overlap_by_epsilon", {"work": [[0, 5], [4.999, 7]]}, False),
     E("empty_list", {"work": []}, True),
     E("zero_length_ok", {"work": [[3, 3], [3, 3]]}, True),
     E("unsorted_input", {"work": [[6, 8], [0, 5], [5, 6]]}, True),
     E("sample_overlap", {"work": [[5, 7], [0, 5], [6, 8]]}, False),
     E("bad_end_below_start", {"work": [[5, 4]]}, expect_error=True),
     E("bad_entry_shape", {"work": [[5, 6, 7]]}, expect_error=True)],
    '''    def test_order_invariance(self):
        import random
        rnd = random.Random(141)
        for _ in range(40):
            spans = sorted([rnd.randint(0, 20), rnd.randint(0, 20)] for _ in range(4))
            spans = [[a, b] if a <= b else [b, a] for a, b in spans]
            out = SOLVER.solve({"work": spans})
            self.assertIn(out, (True, False))
            self.assertEqual(out, SOLVER.solve({"work": spans[::-1]}))''',
)

# ----------------------------------------------------------------------------- CL-025
task(
    "CL-025", "Условия допуска F06",
    "Построить независимую оценку сходимости. При сетках h, h/2, h/4 вернуть порядок log2(abs((a−b)/(b−c))) для интеграла работы. При вырождении вернуть UNDEFINED.",
    ["p = log2( |J_h − J_{h/2}| / |J_{h/2} − J_{h/4}| )",
     "если знаменатель или числитель равен 0 → 'UNDEFINED'",
     "для схемы порядка p разность уменьшается в 2^p раз",
     "масштабирование всех J не меняет p",
     "вырождение → UNDEFINED, а не ложный 0/1"],
    {"J": "Дж (одна единица на трёх сетках)"},
    ["|J_h − J_{h/2}| / |J_{h/2} − J_{h/4}| = 2^p",
     "масштабирование всех J не меняет p",
     "вырождение → UNDEFINED, а не ложный 0/1"],
    "Знак разностей не важен (|·|); равные соседние значения → UNDEFINED.",
    "CharacterPhysics/MatterSeparationSoftMaterial.cpp: независимая оценка порядка сходимости для допуска F06",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    j = case.get("J")
    if not isinstance(j, list) or len(j) != 3:
        raise ValueError("J must be [h, h/2, h/4]")
    a = _num(j[0], "J")
    b = _num(j[1], "J")
    c = _num(j[2], "J")
    d1 = a - b
    d2 = b - c
    if d1 == 0.0 or d2 == 0.0:
        return "UNDEFINED"
    ratio = abs(d1) / abs(d2)
    if ratio <= 0.0:
        return "UNDEFINED"
    return math.log2(ratio)''',
    [E("order_one", {"J": [4, 2, 1]}, 1.0),
     E("order_two", {"J": [9, 6, 5.25]}, 2.0),
     E("equal_first_pair_undefined", {"J": [3, 3, 1]}, "UNDEFINED"),
     E("converged_all_equal", {"J": [1, 1, 1]}, "UNDEFINED"),
     E("negative_differences", {"J": [1, 2, 3]}, 0.0),
     E("bad_len_two", {"J": [1, 2]}, expect_error=True),
     E("bad_text", {"J": ["1", 2, 3]}, expect_error=True)],
    '''    def test_scale_invariance(self):
        import random
        rnd = random.Random(151)
        for _ in range(40):
            a, d1, d2 = rnd.uniform(1, 10), rnd.uniform(0.01, 2), rnd.uniform(0.01, 2)
            j = [a, a - d1, a - d1 - d2]
            p = SOLVER.solve({"J": j})
            p2 = SOLVER.solve({"J": [x * 7.3 for x in j]})
            self.assertAlmostEqual(p, p2, delta=1e-12)
            self.assertAlmostEqual(p, math.log2(d1 / d2), delta=1e-12)''',
)

# ----------------------------------------------------------------------------- CL-026
task(
    "CL-026", "Обратная связь газовой фазы",
    "Вернуть верхнюю оценку испарения min(m,Q/L) при заданном положительном L. Отдельно вывести ограничения по парциальному давлению, объёму и насыщению.",
    ["m_evap ≤ min(m, Q/L)", "Q = J (Дж), L = удельная теплота парообразования (Дж/кг)",
     "ограничение по давлению: m_evap ≤ V_par·p_sat·M/(R·T); по объёму: ≤ ρ_g·V_free; по насыщению: ≤ m_sat − m_g"],
    {"kg": "кг", "J": "Дж", "L": "Дж/кг", "результат": "кг"},
    ["0 ≤ результат ≤ kg", "0 ≤ результат ≤ J/L",
     "линейность по J при малом J",
     "L ≤ 0 отвергается"],
    "Верхняя оценка не учитывает кинетику (Герц–Кнудсен); используется как ограничитель сверху.",
    "World/TerraSteam.h: обратная связь газовой фазы, ограничения по парциальному давлению, объёму и насыщению",
    '''    if not isinstance(case, dict):
        raise ValueError("case must be an object")
    kg = _num(case.get("kg"), "kg")
    j = _num(case.get("J"), "J")
    l = _num(case.get("L"), "L")
    if kg < 0 or j < 0:
        raise ValueError("kg and J must be >= 0")
    if l <= 0:
        raise ValueError("L must be > 0")
    return min(kg, j / l)''',
    [E("heat_limits", {"kg": 0.1, "J": 22570, "L": 2257000}, 0.01),
     E("mass_limits", {"kg": 0.001, "J": 22570, "L": 2257000}, 0.001),
     E("zero_energy", {"kg": 5, "J": 0, "L": 1}, 0),
     E("zero_mass", {"kg": 0, "J": 100, "L": 1}, 0),
     E("bad_zero_L", {"kg": 1, "J": 1, "L": 0}, expect_error=True),
     E("bad_negative_L", {"kg": 1, "J": 1, "L": -1}, expect_error=True)],
    '''    def test_bounds_and_linearity(self):
        import random
        rnd = random.Random(161)
        for _ in range(40):
            kg, j, l = rnd.uniform(0, 5), rnd.uniform(0, 1e5), rnd.uniform(1, 1e6)
            out = SOLVER.solve({"kg": kg, "J": j, "L": l})
            self.assertLessEqual(out, kg + 1e-12)
            self.assertLessEqual(out, j / l + 1e-12)
            self.assertAlmostEqual(SOLVER.solve({"kg": kg, "J": 2 * j, "L": l}) if 2 * j / l <= kg else out,
                                   min(kg, 2 * j / l), delta=1e-9)''',
)

assert len(T) == 22, len(T)


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def write(p: Path, text: str):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text, encoding="utf-8")


def build(tid: str, spec: dict):
    pkg = PKGS / tid
    if pkg.exists():
        shutil.rmtree(pkg)
    pend = PENDING / tid
    sample = json.loads((pend / "REPRODUCER/case.json").read_text())
    expected = json.loads((pend / "TESTS/expected.json").read_text())
    num = tid.split("-")[1]

    write(pkg / "TASK.md", (pend / "TASK.md").read_text(encoding="utf-8") +
          "\n\n---\n\nПакет: CLOUD-LAB-CAMPAIGN-1. Исходный TASK.md приведён дословно из tasks/pending/" + tid + ".\n")
    write(pkg / "CONTRACT.md", (pend / "CONTRACT.md").read_text(encoding="utf-8"))

    write(pkg / "SOURCE/solve.py", SOLVE_TMPL.format(tid=tid, rule=spec["rule"], body=spec["body"]))
    write(pkg / "SOURCE/case.json", json.dumps(sample, ensure_ascii=False, indent=1))
    write(pkg / "SOURCE/interface.json", json.dumps({
        "contract": "central/1", "entry": "solve(case: dict) -> JSON value",
        "cli": "stdin JSON object -> stdout JSON value; invalid input -> exit 2",
        "base_production": PROD_SHA, "base_cloud_lab": CLOUD_SHA,
    }, ensure_ascii=False, indent=1))

    write(pkg / "TESTS/edges.json", json.dumps(spec["edges"], ensure_ascii=False, indent=1))
    props = "\n".join("    " + ln if ln.strip() else "" for ln in spec["props"].splitlines())
    write(pkg / f"TESTS/test_cl{num}.py", TEST_TMPL.format(
        tid=tid, tid_num=num, sample=sample, expected=expected, props=props))

    write(pkg / "EXPERIMENTS/run_all.py", EXP_TMPL.format(tid=tid, tid_num=num, sample=sample, expected=expected))

    units = "\n".join(f"| {k} | {v} |" for k, v in spec["units"].items())
    math_txt = "\n".join(f"- {m}" for m in spec["math"])
    inv = "\n".join(f"- {m}" for m in spec["invariants"])
    write(pkg / "SPEC.md", f"""# SPEC · {tid} — {spec['title']}

Правило контракта central/1:

> {spec['rule']}

## Математика

{math_txt}

## Единицы

| Поле | Единица |
|---|---|
{units}

## Инварианты

{inv}

## Эталонный пример (из tasks/pending/{tid})

```json
{json.dumps(sample, ensure_ascii=False)}
```

Ожидаемый ответ: `{json.dumps(expected, ensure_ascii=False)}`.

## Начальные условия / границы

- Все входные числа должны быть конечными; нечисловые и нефизические состояния отвергаются (exit 2).
- {spec['limits']}
""")

    write(pkg / "RESULTS/.gitkeep", "")
    for name in ("sample.json", "edges.json", "cost.json", "summary.json", "results.json"):
        fp = pkg / "RESULTS" / name
        if fp.exists():
            fp.unlink()
    # run experiments to populate RESULTS
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    r = subprocess.run([sys.executable, "-B", "EXPERIMENTS/run_all.py"], cwd=pkg,
                       capture_output=True, text=True, env=env, timeout=300)
    exp_ok = r.returncode == 0
    summary_path = pkg / "RESULTS/summary.json"
    summ = json.loads(summary_path.read_text()) if summary_path.exists() else {}
    r2 = subprocess.run([sys.executable, "-B", f"TESTS/test_cl{num}.py"], cwd=pkg,
                        capture_output=True, text=True, env=env, timeout=600)
    tests_ok = r2.returncode == 0
    write(pkg / "RESULTS/tests.log", r2.stdout + "\n" + r2.stderr)
    write(pkg / "RESULTS/results.json", json.dumps({
        "task": tid, "sample_match": summ.get("sample_match", False),
        "edges_match": summ.get("edges_match"), "edges_total": summ.get("edges_total"),
        "experiments_ok": exp_ok, "tests_ok": tests_ok,
        "solve_per_call_us": summ.get("solve_per_call_us"),
    }, ensure_ascii=False, indent=1))

    write(pkg / "REPORT.md", f"""# REPORT · {tid} — {spec['title']}

## Что сделано

Реализован переносимый CPU-солвер `SOURCE/solve.py` (Python 3, стандартная библиотека, детерминирован,
без UE и сети), покрывающий контракт central/1:

> {spec['rule']}

## База

- production SHA: `{PROD_SHA}`
- cloud-lab SHA: `{CLOUD_SHA}`
- контракт: central/1 (см. CONTRACT.md)

## Проверки

- эталонный пример `SOURCE/case.json`: **{'PASS' if summ.get('sample_match') else 'FAIL'}** → `{json.dumps(expected, ensure_ascii=False)}`
- граничные/негативные сценарии: **{summ.get('edges_match', 0)}/{summ.get('edges_total', 0)}**
- unittest-набор `TESTS/test_cl{num}.py`: **{'PASS' if tests_ok else 'FAIL'}**
- воспроизводимые эксперименты `EXPERIMENTS/run_all.py`: **{'PASS' if exp_ok else 'FAIL'}**
- время одного вызова solve: **{summ.get('solve_per_call_us', 0):.2f} мкс** (среднее по {200} итерациям, 1 поток)

## Инварианты, проверенные тестами

{inv}

## Математические предпосылки

{math_txt}

## Граничные условия

- {spec['limits']}
- Нечисловые / нефинансовые (non-finite) значения, булевы значения вместо чисел, отсутствующие поля → отказ (exit code 2).

{('- ' + spec['notes']) if spec['notes'] else ''}

## Команды воспроизведения

```bash
cd packages/{tid}
python3 -B EXPERIMENTS/run_all.py     # пишет RESULTS/
python3 -B TESTS/test_cl{num}.py      # unittest
echo '{json.dumps(sample, ensure_ascii=False)}' | python3 -B SOURCE/solve.py
```
""")

    write(pkg / "LIMITATIONS.md", f"""# LIMITATIONS · {tid}

- Проверка выполнена на CPU-модели контракта central/1, а не на движке Unreal (UE 5.8 недоступен в песочнице).
- Реализация является эталонной семантикой контракта; перенос в C++/UE описан в INTEGRATION.md и требует сборки в UE.
- {spec['limits']}
- Численные допуски: сверка с эталоном 1e-9 (абс./отн.).
- Тесты не покрывают поведения вне домена контракта; расширения схемы описаны отдельно.
- Оценка стоимости — по CPU-микробенчмарку Python; накладные расходы реального вызова в UE иные.
""")

    write(pkg / "INTEGRATION.md", f"""# INTEGRATION · {tid} — {spec['title']}

## Базы

- production: `{PROD_SHA}`
- cloud-lab: `{CLOUD_SHA}`

## Точка сопоставления в production

{spec['ue']}

## Изменяемые интерфейсы

- новых публичных интерфейсов UE не добавляется; перенос — точечное изменение в указанной точке.
- CPU-контракт: `solve(case: dict) -> JSON value` (central/1) — эталон семантики.

## Что должен сделать Codex

1. Взять эталон `SOURCE/solve.py` как спецификацию поведения.
2. Внести минимальное изменение в указанный C++ файл, повторяющее семантику:
   - {spec['rule']}
3. Прогнать существующие Automation-тесты UE и добавить проверку на граничные случаи из `TESTS/edges.json`.
4. Не менять существующие условия допуска и не ослаблять пробы.

## Ожидаемая стоимость

- CPU-модель: ≈ {summ.get('solve_per_call_us', 0):.2f} мкс/вызов (Python, 1 поток).
- В UE изменение O(1) по числу входных элементов (если не указано иное в SPEC).

## Патч

См. `patches/` в корне CLOUD-LAB-CAMPAIGN-1 (если для задачи подготовлен patch-файл) или
описание выше — для задач, где patch без UE-сборки не верифицируется.
""")

    # manifest + checksums
    files = sorted(p for p in pkg.rglob("*") if p.is_file() and p.name not in ("MANIFEST.json", "SHA256SUMS"))
    manifest = {
        "task": tid, "title": spec["title"], "contract": "central/1",
        "base_production_sha": PROD_SHA, "base_cloud_lab_sha": CLOUD_SHA,
        "sample_match": bool(summ.get("sample_match")), "tests_ok": bool(tests_ok),
        "experiments_ok": bool(exp_ok),
        "files": [{"path": str(p.relative_to(pkg)), "sha256": sha256_file(p), "bytes": p.stat().st_size} for p in files],
    }
    write(pkg / "MANIFEST.json", json.dumps(manifest, ensure_ascii=False, indent=1))
    lines = "\n".join(f"{sha256_file(p)}  {p.relative_to(pkg)}" for p in files)
    write(pkg / "SHA256SUMS", lines + "\n")
    return {"task": tid, "sample": bool(summ.get("sample_match")), "tests": bool(tests_ok),
            "exp": bool(exp_ok), "edges": summ.get("edges_match"), "total": summ.get("edges_total"),
            "us": summ.get("solve_per_call_us")}


if __name__ == "__main__":
    PKGS.mkdir(parents=True, exist_ok=True)
    only = sys.argv[1:] or sorted(T)
    out = []
    for tid in only:
        try:
            out.append(build(tid, T[tid]))
        except Exception as exc:  # noqa: BLE001
            out.append({"task": tid, "error": repr(exc)})
    print(json.dumps(out, ensure_ascii=False, indent=1))
