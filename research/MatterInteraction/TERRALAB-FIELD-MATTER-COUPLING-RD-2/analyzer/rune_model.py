#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""TERRALAB-RUNE-EMERGENCE-RD-1 offline combinatorial analyzer.

Deterministic research model of the rune chain evaluator and effect package
builder. NOT a production artifact; NOT a runtime oracle. It ports, 1:1 in
structure and constants, the following verified sources at commit b2f8c868:

  Game/Source/Game/Runes/RuneMatrix.cpp        ApplyChainInternal (4 phases),
                                               ApplyPairInteraction,
                                               ApplyTripleInteraction
  Game/Source/Game/Runes/RuneEffects.cpp       ApplyRuneById asset-first path
                                               (RuneEffectsAsset::ApplyAssetScalars)
  Game/docs/data/runes.csv                     authored solo scalars (44 rows)
  Game/Source/Game/Runes/RuneEffects.h         RuneTuning pair/triple constants
  Game/Source/Game/Runes/RuneEffectSolver.cpp  ValidateChain, BuildEffectPackage
  Game/Source/Game/Runes/RunePhysicsTypes.h    RunePhysicsTuning caps/coefficients
  Game/Source/Game/Runes/FieldState.h          FFieldState defaults + Clamp(),
                                               FEnvironmentState, EnvNorm
  Game/Source/Game/Physics/PhysicalUnits.h     StandardGravity = 9.81
  Game/Source/Game/Physics/EMTuning.h          ElectricPotentialLimit = 1000

Known deliberate simplifications (documented, not hidden):
  * Perthro random factor is PINNED to 1.0 (the mean of [1-Shift, 1+Shift]).
    Gameplay draws FMath::FRand per cast (never seeded); the CI seam
    SetPerthroTestSeed exists only in WITH_DEV_AUTOMATION_TESTS builds.
    Every result touching Perthro is flagged STOCHASTIC.
  * Float32 rounding is not emulated; Python floats are double. Comparisons
    use tolerance 1e-6 (field) / 1e-9 (package). Source uses float; parity
    gates pin asset==RuneTuning, not this model.
  * The model stops at FRuneEffectPackage. Application to bodies (impulse,
    enthalpy AddHeatEnergy, statuses, fracture) is NOT simulated; it is
    described in FIELD-COMPOSITION.md / INTEGRATION-MAP.md with file:line.
  * No UE, no Chaos, no GPU. Pure stdlib Python 3.

Reproduce:
  python rune_emergence.py --selftest          # parity self-tests
  python rune_emergence.py --analyze           # full analysis -> results/
  python rune_emergence.py --inventory         # rune inventory -> results/

Seed: none (fully deterministic given the pinned Perthro factor).
"""

import argparse
import csv
import itertools
import json
import math
import os
import sys
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
RUNES_CSV = os.path.normpath(os.path.join(HERE, "..", "..", "data", "runes.csv"))
RESULTS = os.path.join(HERE, "results")

KINDA_SMALL_NUMBER = 1e-4  # UE KINDA_SMALL_NUMBER
TOL_FIELD = 1e-6
TOL_PKG = 1e-9

# --- ERuneId order (RuneTypes.h:8-53) ----------------------------------------
RUNES = [
    "Fehu", "Isa", "Raidho", "Uruz", "Ansuz", "Gebo", "Wunjo", "Hagalaz",
    "Nauthiz", "Perthro", "Jera", "Eihwaz", "Algiz", "Sowilo", "Tiwaz",
    "Berkana", "Ehwaz", "Mannaz", "Laguz", "Inguz", "Dagaz", "Othala",
    "Wyrd", "Anaerobic", "Chronos", "Kairos", "Entropia", "Synthesis",
    "Aether", "Anima", "Physis", "Logos", "Chaos", "Cosmos", "Zoe",
    "Thanatos", "Balance", "Antagonia", "Akasha", "TheOne", "Spark",
    "Scale", "Claw", "Eye",
]
assert len(RUNES) == 44
FIRST10 = set(RUNES[:10])  # the only runes with pair interactions

# Canonical names (CANON.md section 6) vs enum spelling (RuneTypes.h).
CANON_NAME = {
    "Raidho": "Raido", "Berkana": "Berkano", "Wyrd": "Wird",
    "Anaerobic": "Anaerob", "Entropia": "Entropy",
}
LEVEL = {}
for _i, _r in enumerate(RUNES):
    LEVEL[_r] = (1 if _i < 3 else 2 if _i < 10 else 3 if _i < 20 else
                 4 if _i < 30 else 5 if _i < 38 else 6 if _i < 40 else "Dragon")

# School mapping: docs/data/assign_rune_schools.py SCHOOL dict (LOG-44 addendum).
SCHOOL = {
    'Fehu': 'Fire', 'Sowilo': 'Fire', 'Spark': 'Fire',
    'Isa': 'Ice',
    'Raidho': 'Motion', 'Claw': 'Motion',
    'Uruz': 'Life', 'Anima': 'Life', 'Zoe': 'Life',
    'Anaerobic': 'Death', 'Thanatos': 'Death',
    'Gebo': 'Gravity', 'Cosmos': 'Gravity', 'TheOne': 'Gravity',
    'Ansuz': 'Knowledge', 'Logos': 'Knowledge', 'Eye': 'Knowledge',
    'Ehwaz': 'Space', 'Aether': 'Space',
    'Hagalaz': 'Chaos', 'Entropia': 'Chaos', 'Chaos': 'Chaos', 'Antagonia': 'Chaos',
    'Wunjo': 'Order', 'Nauthiz': 'Order', 'Eihwaz': 'Order', 'Algiz': 'Order',
    'Tiwaz': 'Order', 'Synthesis': 'Order',
    'Jera': 'Time', 'Chronos': 'Time', 'Kairos': 'Time', 'Dagaz': 'Time', 'Scale': 'Time',
    'Perthro': 'Illusion', 'Wyrd': 'Illusion',
    'Balance': 'Blood',
    'Berkana': 'Nature', 'Inguz': 'Nature', 'Physis': 'Nature',
    'Mannaz': 'Memory', 'Othala': 'Memory', 'Akasha': 'Memory',
    'Laguz': 'Wind',
}

# --- FFieldState (FieldState.h) ----------------------------------------------
SCALAR_CHANNELS = [
    "Temperature", "ThermalShock", "Charge", "LightFlux", "Entropy",
    "LifeForce", "DeathForce", "Void", "TimeRate", "Resistance", "Memory",
    "SpaceDistortion", "ElectricPotential",
]
VECTOR_CHANNELS = ["Velocity", "Gravity", "Wind", "MagneticField"]
ALL_CHANNELS = SCALAR_CHANNELS + VECTOR_CHANNELS

DEFAULT_GRAVITY = (0.0, 0.0, -9.81)  # PhysicalUnits::StandardGravity


def default_field():
    S = {c: 0.0 for c in SCALAR_CHANNELS}
    S["Temperature"] = 293.15
    S["Entropy"] = 0.5
    S["LifeForce"] = 0.5
    S["DeathForce"] = 0.5
    S["TimeRate"] = 1.0
    for c in VECTOR_CHANNELS:
        S[c] = (0.0, 0.0, 0.0)
    S["Gravity"] = DEFAULT_GRAVITY
    S["_shock_requested"] = False
    S["_shock_mult"] = 1.0
    return S


def clone_field(S):
    return dict(S)


def clamp_field(S):
    """FFieldState::Clamp (FieldState.h:101-115). Returns list of clamped channels.
    NOTE: TimeRate, Charge, Velocity, LightFlux, Gravity are NOT clamped here."""
    events = []
    for c in ("Entropy", "LifeForce", "DeathForce", "Resistance", "Memory", "SpaceDistortion"):
        v = S[c]
        w = min(1.0, max(0.0, v))
        if w != v:
            events.append(c)
        S[c] = w
    if S["Temperature"] < 0.0:
        events.append("Temperature")
        S["Temperature"] = 0.0
    lim = 1000.0  # EMTuning::ElectricPotentialLimit
    if abs(S["ElectricPotential"]) > lim:
        events.append("ElectricPotential")
        S["ElectricPotential"] = min(lim, max(-lim, S["ElectricPotential"]))
    if not (0.0 <= S["Void"] <= 1000.0):
        events.append("Void")
        S["Void"] = min(1000.0, max(0.0, S["Void"]))
    return events


# --- EnvNorm (FieldState.h:30-95) ---------------------------------------------
SI_REF = {
    "Stone": (2700.0, 769.0, 2.5),
    "Wood": (873.0, 1502.0, 0.175),
    "Metal": (7874.0, 518.0, 80.0),
    "Water": (1000.0, 4217.0, 0.6),
    "Flesh": (1000.0, 3349.0, 0.4),
    "Crystal": (2650.0, 479.0, 6.5),
    "Air": (1.2, 1005.0, 0.026),
    "Soil": (1350.0, 1177.0, 0.5),
    "Fiber": (1550.0, 1386.0, 0.04),
    "Food": (250.0, 2140.0, 0.06),
}
_STONE_VOL_HC = 2700.0 * 769.0


def env_heat_capacity(material):
    rho, cp, _ = SI_REF[material]
    return rho * cp / _STONE_VOL_HC


def env_conductivity(material):
    _, _, k = SI_REF[material]
    return 0.1 * k / 2.5


# FEnvironmentState::ApplyMaterialDefaults (FieldState.h)
MATERIAL_DEFAULTS = {
    "Wood": (30.0, 0.3), "Stone": (50.0, 0.8),
    "Metal": (120.0, 0.6), "Water": (999.0, 0.0),
}


def default_env(material="Stone", humidity=0.0, magic_background=0.0,
                hc_override=-1.0, brittleness=None, threshold=None):
    thr, brit = MATERIAL_DEFAULTS.get(material, (50.0, 0.8))
    return {
        "Material": material,
        "Humidity": humidity,
        "MagicBackground": magic_background,
        "HeatCapacityOverride": hc_override,
        "MaterialBrittleness": brit if brittleness is None else brittleness,
        "FractureThreshold": thr if threshold is None else threshold,
    }


# --- Solo scalars: authored source docs/data/runes.csv ------------------------
CSV_COLUMN_TO_CHANNEL = {
    "temperature": "Temperature", "light_flux": "LightFlux", "entropy": "Entropy",
    "velocity": "Velocity", "life_force": "LifeForce", "memory": "Memory",
    "gravity_z": "GravityZ", "resistance": "Resistance", "time_rate": "TimeRate",
    "space_distortion": "SpaceDistortion", "void": "Void", "charge": "Charge",
    "death_force": "DeathForce",
}


def load_solo_scalars():
    solo = {}
    with open(RUNES_CSV, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            rid = row["rune_id"]
            d = {}
            for col, ch in CSV_COLUMN_TO_CHANNEL.items():
                v = float(row[col])
                if v != 0.0:
                    d[ch] = v
            if float(row["random_shift"]) != 0.0:
                d["RandomShift"] = float(row["random_shift"])
            if float(row["normal_target"]) != 0.0:
                d["NormalTarget"] = float(row["normal_target"])
            solo[rid] = d
    missing = [r for r in RUNES if r not in solo]
    if missing:
        raise SystemExit("runes.csv missing runes: %s" % missing)
    return solo


SOLO = load_solo_scalars()


def _vel_add(S, delta):
    """Velocity runes add along current velocity direction, +X when zero
    (RuneEffects.cpp ApplyRaidho etc.)."""
    vx, vy, vz = S["Velocity"]
    n = math.sqrt(vx * vx + vy * vy + vz * vz)
    if n == 0.0:
        dx, dy, dz = 1.0, 0.0, 0.0
    else:
        dx, dy, dz = vx / n, vy / n, vz / n
    S["Velocity"] = (vx + dx * delta, vy + dy * delta, vz + dz * delta)


def apply_solo(S, rid, magnitude, perthro_factor=1.0):
    d = SOLO[rid]
    if rid == "Balance":
        t = d.get("NormalTarget", 0.5)
        for ch in ("LifeForce", "DeathForce", "Entropy"):
            S[ch] += (t - S[ch]) * d.get(ch, 0.0) * magnitude
        return
    if rid == "Perthro":
        S["Memory"] += d.get("Memory", 0.0) * magnitude * perthro_factor
        return
    for ch, v in d.items():
        if ch == "GravityZ":
            gx, gy, gz = S["Gravity"]
            S["Gravity"] = (gx, gy, gz - v * magnitude)
        elif ch == "Velocity":
            _vel_add(S, v * magnitude)
        elif ch in ("RandomShift", "NormalTarget"):
            continue
        else:
            S[ch] += v * magnitude


# --- Pair interactions (RuneMatrix.cpp ApplyPairInteraction + RuneTuning) -----
# Symmetric pairs: keyed by sorted tuple. Deltas applied once per adjacency.
# Channels: T=Temperature, LF=LifeForce, Ent=Entropy, Mem=Memory, Res=Resistance,
# Gz=Gravity.Z, Vx=Velocity.X, Light=LightFlux.
_P = {
    ("Fehu", "Uruz"): {"T": 40, "LF": 0.24},
    ("Ansuz", "Fehu"): {"T": 20, "Mem": 0.24},
    ("Fehu", "Gebo"): {"T": 15, "LF": 0.16, "Ent": -0.08},
    ("Fehu", "Wunjo"): {"T": 25, "LF": 0.20, "Ent": -0.12},
    ("Fehu", "Hagalaz"): {"T": 50, "Ent": 0.28, "Mem": -0.08},
    ("Fehu", "Nauthiz"): {"T": 30, "LF": -0.08, "Ent": -0.16},
    ("Fehu", "Perthro"): {"T": 20, "Ent": 0.12, "Mem": 0.20},
    ("Isa", "Uruz"): {"T": -30, "LF": 0.16, "Ent": -0.08},
    ("Ansuz", "Isa"): {"T": -20, "Ent": -0.08, "Mem": 0.32},
    ("Gebo", "Isa"): {"T": -15, "LF": 0.12, "Ent": -0.16},
    ("Isa", "Wunjo"): {"T": -20, "LF": 0.16, "Ent": -0.20},
    ("Hagalaz", "Isa"): {"T": -50, "LF": -0.12, "Ent": 0.24},
    ("Isa", "Nauthiz"): {"T": -35, "LF": -0.08, "Ent": -0.24, "Mem": 0.08},
    ("Isa", "Perthro"): {"T": -25, "Ent": 0.08, "Mem": 0.28},
    ("Raidho", "Uruz"): {"T": 10, "LF": 0.28, "Ent": -0.08},
    ("Ansuz", "Raidho"): {"Ent": -0.08, "Mem": 0.28},
    ("Gebo", "Raidho"): {"LF": 0.20, "Ent": -0.12, "Mem": 0.12},
    ("Raidho", "Wunjo"): {"LF": 0.24, "Ent": -0.20, "Mem": 0.08},
    ("Hagalaz", "Raidho"): {"T": 15, "LF": -0.08, "Ent": 0.32, "Mem": -0.12},
    ("Nauthiz", "Raidho"): {"LF": -0.08, "Ent": -0.20, "Mem": 0.16},
    ("Perthro", "Raidho"): {"LF": 0.08, "Ent": 0.16, "Mem": 0.24},
    ("Fehu", "Fehu"): {"T": 50, "Light": 25},
    ("Isa", "Isa"): {"T": -50, "Ent": 0.02},
    ("Uruz", "Uruz"): {"LF": 0.15},
    ("Ansuz", "Uruz"): {"LF": 0.05, "Mem": 0.15},
    ("Gebo", "Uruz"): {"LF": 0.05, "Res": 0.10, "Gz": -2},
    ("Uruz", "Wunjo"): {"LF": 0.10, "Ent": -0.05},
    ("Hagalaz", "Uruz"): {"LF": -0.15, "Ent": 0.15},
    ("Nauthiz", "Uruz"): {"Res": 0.15, "LF": 0.05},
    ("Perthro", "Uruz"): {"LF": 0.05, "Ent": 0.08, "Mem": 0.08},
    ("Ansuz", "Ansuz"): {"Mem": 0.20},
    ("Ansuz", "Gebo"): {"Mem": 0.15, "Gz": -2},
    ("Ansuz", "Wunjo"): {"Mem": 0.15, "Ent": -0.05},
    ("Ansuz", "Hagalaz"): {"Mem": 0.10, "Ent": 0.05},
    ("Ansuz", "Nauthiz"): {"Mem": 0.15, "Res": 0.05},
    ("Ansuz", "Perthro"): {"Mem": 0.20, "Ent": 0.05},
    ("Gebo", "Gebo"): {"Gz": -10},
    ("Gebo", "Wunjo"): {"Gz": -2, "Ent": -0.05},
    ("Gebo", "Hagalaz"): {"Gz": -5, "Vx": 10, "Ent": 0.10},
    ("Gebo", "Nauthiz"): {"Gz": -3, "Res": 0.15},
    ("Gebo", "Perthro"): {"Gz": -3, "Ent": 0.08, "Mem": 0.05},
    ("Wunjo", "Wunjo"): {"Ent": -0.10, "Light": 30},
    ("Hagalaz", "Wunjo"): {"Ent": -0.05, "Light": 15},
    ("Nauthiz", "Wunjo"): {"Ent": -0.05, "Res": 0.10},
    ("Perthro", "Wunjo"): {"Ent": -0.03, "Mem": 0.10},
    ("Hagalaz", "Hagalaz"): {"Ent": 0.15, "Vx": 20},
    ("Hagalaz", "Nauthiz"): {"Ent": -0.05, "Res": 0.10},
    ("Hagalaz", "Perthro"): {"Ent": 0.15, "Vx": 10, "Mem": 0.05},
    ("Nauthiz", "Nauthiz"): {"Res": 0.20},
    ("Nauthiz", "Perthro"): {"Res": 0.10, "Ent": 0.05, "Mem": 0.05},
    ("Perthro", "Perthro"): {"Mem": 0.15, "Ent": 0.10},
}
PAIRS = {tuple(sorted(k)): v for k, v in _P.items()}
assert len(PAIRS) == len(_P), "duplicate sorted pair key in _P"

# Asymmetric switch pairs (RuneMatrix.cpp tail switch).
ASYM_PAIRS = {
    ("Fehu", "Raidho"): {"T": 50, "Vx": 50},
    ("Raidho", "Fehu"): {"T": 30, "Vx": 30},
    ("Isa", "Raidho"): {"T": -30, "Vx": 30},
    ("Raidho", "Isa"): {"T": -20, "Vx": 20},
    ("Raidho", "Raidho"): {"Vx": 20},
}
SHOCK_PAIRS = {("Fehu", "Isa"), ("Isa", "Fehu")}

# Coverage check: all 55 unordered pairs-with-repetition of the first 10 runes
# must be handled by exactly one of PAIRS / ASYM_PAIRS / SHOCK_PAIRS.
_covered = set(PAIRS.keys())
_covered |= {tuple(sorted(k)) for k in ASYM_PAIRS}
_covered |= {tuple(sorted(k)) for k in SHOCK_PAIRS}
_expected = {tuple(sorted(p)) for p in itertools.combinations_with_replacement(sorted(FIRST10), 2)}
assert _covered == _expected, "pair coverage mismatch: missing=%s extra=%s" % (
    _expected - _covered, _covered - _expected)


def _apply_delta(S, d):
    for ch, v in d.items():
        if ch == "T":
            S["Temperature"] += v
        elif ch == "LF":
            S["LifeForce"] += v
        elif ch == "Ent":
            S["Entropy"] += v
        elif ch == "Mem":
            S["Memory"] += v
        elif ch == "Res":
            S["Resistance"] += v
        elif ch == "Light":
            S["LightFlux"] += v
        elif ch == "Gz":
            gx, gy, gz = S["Gravity"]
            S["Gravity"] = (gx, gy, gz + v)
        elif ch == "Vx":
            vx, vy, vz = S["Velocity"]
            S["Velocity"] = (vx + v, vy, vz)


def apply_pair(S, a, b):
    if (a, b) in SHOCK_PAIRS:
        S["_shock_requested"] = True
        return
    if (a, b) in ASYM_PAIRS:
        _apply_delta(S, ASYM_PAIRS[(a, b)])
        return
    key = tuple(sorted((a, b)))
    if key in PAIRS and a in FIRST10 and b in FIRST10:
        _apply_delta(S, PAIRS[key])


# --- Triple interactions (RuneMatrix.cpp ApplyTripleInteraction) --------------
TRIPLES = {
    ("Fehu", "Fehu", "Isa"): {"T": 200},
    ("Fehu", "Isa", "Fehu"): {"T": 150, "Mult": 1.5},
    ("Fehu", "Raidho", "Fehu"): {"Vx": 100, "Light": 100},
    ("Isa", "Fehu", "Isa"): {"T": -150, "Mult": 1.5},
    ("Isa", "Isa", "Fehu"): {"T": -200},
    ("Isa", "Raidho", "Isa"): {"Vx": 80, "T": -50},
    ("Raidho", "Fehu", "Raidho"): {"Vx": 60, "T": 40},
    ("Raidho", "Isa", "Raidho"): {"Vx": 60, "T": -40},
    ("Raidho", "Raidho", "Fehu"): {"Vx": 120, "T": 30},
    ("Raidho", "Raidho", "Isa"): {"Vx": 120, "T": -30},
}


def apply_triple(S, a, b, c):
    d = TRIPLES.get((a, b, c))
    if not d:
        return
    for ch, v in d.items():
        if ch == "Mult":
            S["_shock_mult"] = v  # assignment, last triple wins
        else:
            _apply_delta(S, {ch: v})


# --- ApplyChainInternal (RuneMatrix.cpp:30-72) --------------------------------
def apply_chain(chain, initial=None, env=None, perthro_factor=1.0):
    """chain: list of (rune_id, magnitude). Returns (state, meta)."""
    if not (1 <= len(chain) <= 15):
        return clone_field(initial or default_field()), {"valid": False}
    env = env or default_env()
    S = clone_field(initial or default_field())
    peak = S["Temperature"]
    trough = S["Temperature"]

    def track():
        nonlocal peak, trough
        peak = max(peak, S["Temperature"])
        trough = min(trough, S["Temperature"])

    for rid, m in chain:
        apply_solo(S, rid, m, perthro_factor)
        track()
    for i in range(len(chain) - 1):
        apply_pair(S, chain[i][0], chain[i + 1][0])
        track()
    for i in range(len(chain) - 2):
        apply_triple(S, chain[i][0], chain[i + 1][0], chain[i + 2][0])
        track()
    shock = 0.0
    if S["_shock_requested"]:
        shock = (peak - trough) * env["MaterialBrittleness"] * S["_shock_mult"]
        S["ThermalShock"] = shock
        S["_shock_requested"] = False
        S["_shock_mult"] = 1.0
    clamp_events = clamp_field(S)
    return S, {"valid": True, "peak": peak, "trough": trough,
               "shock": shock, "clamp_events": clamp_events}


# --- BuildEffectPackage (RuneEffectSolver.cpp:73-200) --------------------------
def validate_chain(chain):
    if not (1 <= len(chain) <= 15):
        return False
    for rid, m in chain:
        if rid not in RUNES:
            return False
        if not math.isfinite(m) or m < 0.1 or m > 10.0:
            return False
    return True


def _cast_basis(cast_dir):
    fx, fy, fz = cast_dir
    n = math.sqrt(fx * fx + fy * fy + fz * fz)
    if n < KINDA_SMALL_NUMBER:
        fx, fy, fz, n = 1.0, 0.0, 0.0, 1.0
    fx, fy, fz = fx / n, fy / n, fz / n
    ref = (0.0, 1.0, 0.0) if abs(fz) > 0.99 else (0.0, 0.0, 1.0)
    dot = fx * ref[0] + fy * ref[1] + fz * ref[2]
    ux, uy, uz = ref[0] - fx * dot, ref[1] - fy * dot, ref[2] - fz * dot
    un = math.sqrt(ux * ux + uy * uy + uz * uz)
    if un * un < 1e-8:
        ux, uy, uz, un = 0.0, 1.0, 0.0, 1.0
    ux, uy, uz = ux / un, uy / un, uz / un
    # Right = Up x Forward
    rx = uy * fz - uz * fy
    ry = uz * fx - ux * fz
    rz = ux * fy - uy * fx
    return (fx, fy, fz), (rx, ry, rz), (ux, uy, uz)


def build_package(chain, env=None, cast_dir=(1.0, 0.0, 0.0), resistance=0.0,
                  perthro_factor=1.0):
    if not validate_chain(chain):
        return {"bValid": False, "reason": "invalid chain"}
    env = env or default_env()
    factor = 1.0 - min(0.8, max(0.0, resistance))
    S, meta = apply_chain(chain, None, env, perthro_factor)
    I = default_field()
    fwd, right, up = _cast_basis(cast_dir)

    def orient(v):
        return tuple(fwd[i] * v[0] + right[i] * v[1] + up[i] * v[2] for i in range(3))

    def cap(v, lim):
        n = math.sqrt(sum(x * x for x in v))
        if n > lim:
            return tuple(x / n * lim for x in v)
        return v

    wv = orient(tuple(S["Velocity"][i] - I["Velocity"][i] for i in range(3)))
    wv = tuple(x * factor for x in wv)
    wv = cap(wv, 30.0)  # MaxVelocityDeltaMs
    gd = tuple((S["Gravity"][i] - I["Gravity"][i]) * factor for i in range(3))
    gd = cap(gd, 30.0)  # MaxGravityDeltaMs2
    mb = min(1.0, max(0.0, env["MagicBackground"]))
    magic_weight = 1.0 / max(1.0 - 0.5 * mb, 0.25)
    hc = env["HeatCapacityOverride"]
    if hc < 0.0:
        hc = env_heat_capacity(env["Material"])
    eff_hc = max(0.1, hc * (1.0 + min(1.0, max(0.0, env["Humidity"]))))

    pkg = {
        "bValid": True,
        "ThermalShock": S["ThermalShock"] * factor,
        "HealAmount": max(0.0, S["LifeForce"] - I["LifeForce"]) * 100.0,
        "VelocityDelta": wv,
        "GravityDelta": gd,
        "TemperatureDelta": (S["Temperature"] - I["Temperature"]) * factor * magic_weight / eff_hc,
        "ChargeDelta": (S["Charge"] - I["Charge"]) * factor * magic_weight,
        "ResistanceGain": min(0.8, max(0.0, S["Resistance"] - I["Resistance"])),
        "DeathDamage": max(0.0, S["DeathForce"] - I["DeathForce"]) * 100.0 * factor,
        "SpaceBlinkDistanceCm": max(0.0, S["SpaceDistortion"] - I["SpaceDistortion"]) * 1000.0 * factor,
        "ChaosIntensity": max(0.0, S["Entropy"] - I["Entropy"]) * factor,
        "TimeRateDelta": (S["TimeRate"] - I["TimeRate"]) * factor,
        "MemoryDelta": max(0.0, S["Memory"] - I["Memory"]) * factor,
        "bFractured": S["ThermalShock"] * factor > env["FractureThreshold"] + KINDA_SMALL_NUMBER,
        "_field": S, "_meta": meta,
    }
    return pkg


def package_channels(pkg):
    """Names of nonzero outcome channels (the bHas* family)."""
    out = []
    if abs(pkg["ThermalShock"]) > KINDA_SMALL_NUMBER:
        out.append("ThermalShock")
    if pkg["HealAmount"] > KINDA_SMALL_NUMBER:
        out.append("Heal")
    if sum(x * x for x in pkg["VelocityDelta"]) > KINDA_SMALL_NUMBER ** 2:
        out.append("Kinetics")
    if sum(x * x for x in pkg["GravityDelta"]) > KINDA_SMALL_NUMBER ** 2:
        out.append("Gravity")
    if abs(pkg["TemperatureDelta"]) > KINDA_SMALL_NUMBER:
        out.append("Heat")
    if abs(pkg["ChargeDelta"]) > KINDA_SMALL_NUMBER:
        out.append("Charge")
    if pkg["ResistanceGain"] > KINDA_SMALL_NUMBER:
        out.append("Resistance")
    if pkg["DeathDamage"] > KINDA_SMALL_NUMBER:
        out.append("Death")
    if pkg["SpaceBlinkDistanceCm"] > KINDA_SMALL_NUMBER:
        out.append("Space")
    if pkg["ChaosIntensity"] > KINDA_SMALL_NUMBER:
        out.append("Chaos")
    if abs(pkg["TimeRateDelta"]) > KINDA_SMALL_NUMBER:
        out.append("Time")
    if pkg["MemoryDelta"] > KINDA_SMALL_NUMBER:
        out.append("Memory")
    return out


def field_delta(S, base=None):
    base = base or default_field()
    d = {}
    for c in SCALAR_CHANNELS:
        v = S[c] - base[c]
        if abs(v) > TOL_FIELD:
            d[c] = v
    for c in VECTOR_CHANNELS:
        v = tuple(S[c][i] - base[c][i] for i in range(3))
        if any(abs(x) > TOL_FIELD for x in v):
            d[c] = v
    return d


def fields_equal(A, B, tol=TOL_FIELD):
    for c in SCALAR_CHANNELS:
        if abs(A[c] - B[c]) > tol:
            return False
    for c in VECTOR_CHANNELS:
        if any(abs(A[c][i] - B[c][i]) > tol for i in range(3)):
            return False
    return True


# --- Self-tests: hand-computed parity against source --------------------------
def selftest():
    failures = []
    total = 0

    def check(name, cond, detail=""):
        nonlocal total
        total += 1
        if not cond:
            failures.append((name, detail))
        print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  " + detail))

    # 1. Fehu solo (runes.csv row Fehu; RuneEffects.cpp ApplyFehu)
    S, _ = apply_chain([("Fehu", 1.0)])
    check("fehu_solo_T", abs(S["Temperature"] - 393.15) < 1e-9, str(S["Temperature"]))
    check("fehu_solo_light", abs(S["LightFlux"] - 50.0) < 1e-9)

    # 2. Isa solo
    S, _ = apply_chain([("Isa", 1.0)])
    check("isa_solo_T", abs(S["Temperature"] - 193.15) < 1e-9)
    check("isa_solo_entropy", abs(S["Entropy"] - 0.52) < 1e-9)

    # 3. [Fehu,Isa] stone fracture: peak 393.15 trough 293.15 -> 100*0.8 = 80 > 50
    S, meta = apply_chain([("Fehu", 1.0), ("Isa", 1.0)])
    check("fehu_isa_shock80", abs(S["ThermalShock"] - 80.0) < 1e-9, str(S["ThermalShock"]))
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0)])
    check("fehu_isa_fractures_stone", pkg["bFractured"])
    check("fehu_isa_final_T", abs(S["Temperature"] - 293.15) < 1e-9)

    # 4. [Isa,Fehu] same shock (symmetric request), order-independent here
    S2, _ = apply_chain([("Isa", 1.0), ("Fehu", 1.0)])
    check("isa_fehu_shock80", abs(S2["ThermalShock"] - 80.0) < 1e-9)

    # 5. FehuIsaFehu triple: solo +100, triple +150 -> T 543.15;
    #    peak 543.15 trough 293.15 -> 250*0.8*1.5 = 300
    S, _ = apply_chain([("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)])
    check("fif_T", abs(S["Temperature"] - 543.15) < 1e-9, str(S["Temperature"]))
    check("fif_shock300", abs(S["ThermalShock"] - 300.0) < 1e-9, str(S["ThermalShock"]))

    # 6. Asymmetric pair Fehu->Raidho (+50T/+50Vx) vs Raidho->Fehu (+30/+30)
    S, _ = apply_chain([("Fehu", 1.0), ("Raidho", 1.0)])
    check("fehu_raidho_V60", abs(S["Velocity"][0] - 60.0) < 1e-9, str(S["Velocity"]))
    S, _ = apply_chain([("Raidho", 1.0), ("Fehu", 1.0)])
    check("raidho_fehu_V40", abs(S["Velocity"][0] - 40.0) < 1e-9, str(S["Velocity"]))

    # 7. Velocity direction feedback: Raidho amplifies along existing velocity.
    S = default_field()
    S["Velocity"] = (0.0, 10.0, 0.0)
    S, _ = apply_chain([("Raidho", 1.0)], initial=S)
    check("raidho_along_existing", abs(S["Velocity"][1] - 20.0) < 1e-9 and abs(S["Velocity"][0]) < 1e-9,
          str(S["Velocity"]))

    # 8. Balance relaxation toward 0.5 (RuneEffects.cpp ApplyBalance)
    S = default_field()
    S["LifeForce"] = 0.9
    S, _ = apply_chain([("Balance", 1.0)], initial=S)
    check("balance_relax", abs(S["LifeForce"] - 0.7) < 1e-9, str(S["LifeForce"]))
    S, _ = apply_chain([("Balance", 1.0)])
    check("balance_fixed_point", abs(S["LifeForce"] - 0.5) < 1e-9)

    # 9. Perthro pinned factor 1.0 -> Memory +0.08
    S, _ = apply_chain([("Perthro", 1.0)])
    check("perthro_pinned", abs(S["Memory"] - 0.08) < 1e-9)

    # 10. Resistance attenuation: shock halved, heal NOT attenuated
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0)], resistance=0.5)
    check("resist_shock_half", abs(pkg["ThermalShock"] - 40.0) < 1e-9)
    pkg = build_package([("Uruz", 1.0)], resistance=0.5)
    check("heal_not_attenuated", abs(pkg["HealAmount"] - 10.0) < 1e-9, str(pkg["HealAmount"]))

    # 11. Humidity divides temperature delta (Stone HC=1.0, humidity=1 -> /2)
    pkg = build_package([("Fehu", 1.0)], env=default_env(humidity=1.0))
    check("humidity_halves_heat", abs(pkg["TemperatureDelta"] - 50.0) < 1e-9,
          str(pkg["TemperatureDelta"]))

    # 12. Velocity cap 30 m/s: 15 Claw M10 -> 4500 field -> capped
    pkg = build_package([("Claw", 10.0)] * 15)
    check("velocity_cap30", abs(math.sqrt(sum(x * x for x in pkg["VelocityDelta"])) - 30.0) < 1e-6)

    # 13. Gravity cap 30 m/s^2: 15 Gebo M10 -> 750 -> capped
    pkg = build_package([("Gebo", 10.0)] * 15)
    check("gravity_cap30", abs(math.sqrt(sum(x * x for x in pkg["GravityDelta"])) - 30.0) < 1e-6)

    # 14. LifeForce clamp at 1: Uruz x15 M10
    S, meta = apply_chain([("Uruz", 10.0)] * 15)
    check("lifeforce_clamp", abs(S["LifeForce"] - 1.0) < 1e-9 and "LifeForce" in meta["clamp_events"])

    # 15. Temperature floor 0: Isa x5 M10 -> 293.15-500 -> clamped 0
    S, meta = apply_chain([("Isa", 10.0)] * 5)
    check("temp_floor0", S["Temperature"] == 0.0 and "Temperature" in meta["clamp_events"])

    # 16. TimeRate NOT clamped by FFieldState::Clamp (application clamps later)
    S, _ = apply_chain([("Chronos", 10.0)] * 15)
    check("timerate_unclamped_field", abs(S["TimeRate"] - 76.0) < 1e-9, str(S["TimeRate"]))

    # 17. MagicBackground weight: MB=1 -> W=2 on heat/charge only
    pkg = build_package([("Fehu", 1.0)], env=default_env(magic_background=1.0))
    check("mb1_heat_double", abs(pkg["TemperatureDelta"] - 200.0) < 1e-9)
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0)], env=default_env(magic_background=1.0))
    check("mb1_shock_unchanged", abs(pkg["ThermalShock"] - 80.0) < 1e-9)

    # 18. Metal fracture threshold 120: [Fehu,Isa] shock 80 does NOT fracture metal
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0)], env=default_env("Metal"))
    check("metal_survives80", not pkg["bFractured"])
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)], env=default_env("Metal"))
    check("metal_fif300_fractures", pkg["bFractured"])

    # 19. Water never fractures via shock (brittleness 0)
    pkg = build_package([("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)], env=default_env("Water"))
    check("water_no_shock_fracture", not pkg["bFractured"] and abs(pkg["ThermalShock"]) < 1e-9)

    # 20. Positive-part channels: Synthesis lowers Entropy -> no Chaos outcome
    pkg = build_package([("Synthesis", 1.0)])
    check("negative_entropy_no_chaos", pkg["ChaosIntensity"] == 0.0)
    check("synthesis_no_channels", package_channels(pkg) == [])

    # 21. Pair bonus surplus: [Fehu,Uruz] T = 100(solo)+40(pair) = 140
    S, _ = apply_chain([("Fehu", 1.0), ("Uruz", 1.0)])
    check("pair_fehu_uruz_T140", abs(S["Temperature"] - 433.15) < 1e-9)

    # 22. Triple last-wins multiplier: FehuIsaFehu then IsaFehuIsa -> mult 1.5 (same),
    #     chain Fehu Isa Fehu Isa: triples (F,I,F) mult 1.5 then (I,F,I) mult 1.5.
    S, _ = apply_chain([("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0), ("Isa", 1.0)])
    check("fifi_chain_shock", S["ThermalShock"] > 0.0)

    # 23. Void channel: Wyrd +0.3, clamp 1000
    S, _ = apply_chain([("Wyrd", 10.0)] * 15)
    check("wyrd_void45", abs(S["Void"] - 45.0) < 1e-9)

    # 24. Gravity sign: Gebo ADDS downward acceleration (Gravity.Z -= 5 ->
    #     -14.81). No rune produces an upward gravity delta: levitation via
    #     the gravity channel is UNSUPPORTED (magnitudes are positive 0.1..10).
    S, _ = apply_chain([("Gebo", 1.0)])
    check("gebo_gravity_down5", abs(S["Gravity"][2] - (-14.81)) < 1e-9, str(S["Gravity"]))
    pkg = build_package([("Gebo", 1.0)])
    check("gebo_package_down", abs(pkg["GravityDelta"][2] - (-5.0)) < 1e-9)

    # 25. Invalid chain returns initial unchanged
    S, meta = apply_chain([])
    check("empty_chain_invalid", not meta["valid"])

    print("\n%d/%d self-tests passed" % (total - len(failures), total))
    return failures


# --- Analysis -----------------------------------------------------------------
def analyze_pairs():
    rows = []
    commutative = 0
    order_dep = 0
    inverse = 0
    degenerate = 0
    saturated = 0
    stochastic = 0
    sig_classes = defaultdict(list)
    for a, b in itertools.product(RUNES, repeat=2):
        chain = [(a, 1.0), (b, 1.0)]
        S, meta = apply_chain(chain)
        pkg = build_package(chain)
        Sba, _ = apply_chain([(b, 1.0), (a, 1.0)])
        comm = fields_equal(S, Sba)
        d = field_delta(S)
        chans = package_channels(pkg)
        is_inv = (not d) and abs(S["ThermalShock"]) < TOL_FIELD
        is_deg = (not chans) and not pkg["bFractured"]
        sat = bool(meta["clamp_events"])
        stoch = "Perthro" in (a, b)
        # interaction surplus vs independent solos
        Sa, _ = apply_chain([(a, 1.0)])
        Sb, _ = apply_chain([(b, 1.0)])
        surplus = {}
        for c in SCALAR_CHANNELS:
            v = S[c] - (Sa[c] + Sb[c] - default_field()[c])
            if abs(v) > TOL_FIELD:
                surplus[c] = round(v, 6)
        reason = []
        if not comm:
            if (a, b) in ASYM_PAIRS or (b, a) in ASYM_PAIRS:
                reason.append("asymmetric_pair")
            if a in ("Raidho", "Hagalaz", "Tiwaz", "Laguz", "Antagonia", "Claw", "TheOne") or \
               b in ("Raidho", "Hagalaz", "Tiwaz", "Laguz", "Antagonia", "Claw", "TheOne"):
                reason.append("velocity_feedback")
            if sat:
                reason.append("clamp")
            if not reason:
                reason.append("other")
        sig = tuple(sorted(chans)) + (pkg["bFractured"],)
        sig_classes[sig].append(a + "+" + b)
        rows.append({
            "a": a, "b": b, "channels": chans, "fractures_stone": pkg["bFractured"],
            "commutative": comm, "order_reason": reason,
            "inverse": is_inv, "degenerate": is_deg, "saturated": sat,
            "stochastic": stoch, "surplus": surplus,
            "delta": {k: (list(v) if isinstance(v, tuple) else round(v, 6)) for k, v in d.items()},
        })
        commutative += comm
        order_dep += (not comm)
        inverse += is_inv
        degenerate += is_deg
        saturated += sat
        stochastic += stoch
    summary = {
        "total_ordered_pairs": len(rows),
        "commutative": commutative, "order_dependent": order_dep,
        "inverse_pairs": inverse, "degenerate_no_outcome": degenerate,
        "saturated_clamp": saturated, "stochastic_perthro": stochastic,
        "signature_classes": len(sig_classes),
    }
    return rows, summary, {str(k): v for k, v in sig_classes.items()}


def analyze_triples():
    total = 0
    with_pattern = 0
    with_pair = 0
    interacting = 0
    order_sensitive_groups = 0
    order_sensitive_examples = []
    inverse = 0
    degenerate = 0
    saturated = 0
    groups = defaultdict(list)
    notable = []
    for a, b, c in itertools.product(RUNES, repeat=3):
        total += 1
        chain = [(a, 1.0), (b, 1.0), (c, 1.0)]
        S, meta = apply_chain(chain)
        has_pat = (a, b, c) in TRIPLES
        has_pair = (a in FIRST10 and b in FIRST10) or (b in FIRST10 and c in FIRST10)
        with_pattern += has_pat
        with_pair += has_pair
        inter = has_pat or has_pair
        interacting += inter
        d = field_delta(S)
        if not d and abs(S["ThermalShock"]) < TOL_FIELD:
            inverse += 1
        pkg_chans = package_channels(build_package(chain))
        if not pkg_chans:
            degenerate += 1
        saturated += bool(meta["clamp_events"])
        key = tuple(sorted((a, b, c)))
        sig = tuple(round(S[ch], 6) for ch in SCALAR_CHANNELS) + \
              tuple(round(x, 6) for ch in VECTOR_CHANNELS for x in S[ch])
        groups[key].append((a, b, c, sig))
        if has_pat:
            notable.append({"chain": [a, b, c], "pattern": True,
                            "shock": round(S["ThermalShock"], 6),
                            "delta_T": round(S["Temperature"] - 293.15, 6)})
    for key, entries in groups.items():
        sigs = {e[3] for e in entries}
        if len(sigs) > 1:
            order_sensitive_groups += 1
            if len(order_sensitive_examples) < 40:
                perms = sorted({e[:3] for e in entries})
                order_sensitive_examples.append({"runes": list(key), "orders": [list(p) for p in perms]})
    summary = {
        "total_ordered_triples": total,
        "with_known_triple_pattern": with_pattern,
        "with_interacting_adjacent_pair": with_pair,
        "interacting_any": interacting,
        "noninteracting": total - interacting,
        "multiset_groups": len(groups),
        "order_sensitive_groups": order_sensitive_groups,
        "inverse_triples": inverse,
        "degenerate_no_outcome": degenerate,
        "saturated_clamp": saturated,
    }
    return summary, notable, order_sensitive_examples


CURATED_CHAINS = [
    ("fire_ladder", [("Fehu", 1.0)] * 15, "Stone"),
    ("ice_ladder", [("Isa", 1.0)] * 15, "Stone"),
    ("ice_overdrive", [("Isa", 10.0)] * 5, "Stone"),
    ("motion_stack", [("Raidho", 1.0)] * 15, "Stone"),
    ("claw_overdrive", [("Claw", 10.0)] * 15, "Stone"),
    ("gravity_ladder", [("Gebo", 1.0)] * 15, "Stone"),
    ("gravity_overdrive", [("Gebo", 10.0)] * 6, "Stone"),
    ("life_saturate", [("Uruz", 1.0)] * 15, "Stone"),
    ("life_overdrive", [("Zoe", 10.0)] * 3, "Stone"),
    # Balance at the default field (LF=DF=Ent=0.5) is the fixed point: no-op.
    # The relaxation from a perturbed state is covered by selftest balance_relax.
    ("balance_attractor_idle", [("Balance", 1.0)] * 10, "Stone"),
    ("shock_amplifier", [("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)] * 5, "Stone"),
    ("shock_amplifier_metal", [("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)] * 5, "Metal"),
    ("cold_shock", [("Isa", 1.0), ("Fehu", 1.0), ("Isa", 1.0)] * 5, "Stone"),
    ("rocket", [("Raidho", 1.0), ("Raidho", 1.0), ("Fehu", 1.0)] * 5, "Stone"),
    ("entropy_engine", [("Hagalaz", 1.0), ("Entropia", 1.0)] * 7 + [("Hagalaz", 1.0)], "Stone"),
    ("order_engine", [("Synthesis", 1.0), ("Cosmos", 1.0)] * 7 + [("Synthesis", 1.0)], "Stone"),
    ("memory_stack", [("Akasha", 1.0)] * 15, "Stone"),
    ("time_stop", [("Kairos", 10.0)] * 4, "Stone"),
    ("time_overdrive", [("Chronos", 10.0)] * 15, "Stone"),
    ("void_price", [("Wyrd", 10.0)] * 15, "Stone"),
    ("charge_stack", [("Spark", 10.0)] * 15, "Stone"),
    ("blink_stack", [("Aether", 10.0)] * 15, "Stone"),
    ("death_stack", [("Thanatos", 10.0)] * 15, "Stone"),
    ("theone_stack", [("TheOne", 10.0)] * 15, "Stone"),
    ("water_heat", [("Fehu", 10.0)] * 15, "Water"),
    ("metal_heat", [("Fehu", 10.0)] * 15, "Metal"),
    ("wood_heat", [("Fehu", 10.0)] * 15, "Wood"),
    ("mixed_ritual", [("Gebo", 1.0)] * 5 + [("Fehu", 1.0), ("Isa", 1.0), ("Fehu", 1.0)] * 3 + [("Raidho", 1.0)], "Stone"),
]


def analyze_chains():
    out = []
    for name, chain, mat in CURATED_CHAINS:
        env = default_env(mat)
        S, meta = apply_chain(chain, env=env)
        pkg = build_package(chain, env=env)
        out.append({
            "name": name, "material": mat, "length": len(chain),
            "chain": [[r, m] for r, m in chain],
            "channels": package_channels(pkg),
            "fractures": pkg["bFractured"],
            "thermal_shock": round(pkg["ThermalShock"], 6),
            "temperature_delta_K": round(pkg["TemperatureDelta"], 6),
            "velocity_delta_ms": [round(x, 6) for x in pkg["VelocityDelta"]],
            "gravity_delta_ms2": [round(x, 6) for x in pkg["GravityDelta"]],
            "heal_hp": round(pkg["HealAmount"], 6),
            "death_hp": round(pkg["DeathDamage"], 6),
            "blink_cm": round(pkg["SpaceBlinkDistanceCm"], 6),
            "chaos_intensity": round(pkg["ChaosIntensity"], 6),
            "time_rate_delta": round(pkg["TimeRateDelta"], 6),
            "memory_delta": round(pkg["MemoryDelta"], 6),
            "charge_delta": round(pkg["ChargeDelta"], 6),
            "clamp_events": meta["clamp_events"],
            "final_T_K": round(S["Temperature"], 6),
            "void_field": round(S["Void"], 6),
        })
    return out


# Runtime evidence map: specific aspects with gate/test evidence, and their scope.
# status stays IMPLEMENTED_SOURCE for all 44 (code + asset parity pinned);
# VERIFIED_RUNTIME is claimed ONLY for aspects with explicit acceptance, never
# for a declaration. Unsupported aspects are listed honestly.
VERIFIED_ASPECTS = {
    "Fehu": ["термошоковый fracture [Fehu,Isa] ломает камень (CANON §13, room gates); нагрев через энтальпию (ApplyCast)"],
    "Isa": ["термошоковый fracture [Fehu,Isa] (CANON §13); охлаждение/заморозка через энтальпию (WaterFreezeTextureSwap known-red S5)"],
    "Claw": ["production-рез ведущей руной (RuneCutMapping, owner decision SLICE; SLICE-5 pass level-gates.json); визуал RHI blocked (TREE-VIS)"],
    "Gebo": ["гравитационный статус через RuneFieldChaos (ApplyGravityStatus); ритуал H2 chainLength*3; Stellar H1 run-20261123-001333 (частично)"],
    "TheOne": ["Star-фаза (TriggerCosmicFromRune, Stellar H1 run-20261123-001333); Stellar island не принят целиком"],
    "Chaos": ["Supernova-фаза (Stellar H1); Chaos-импульс SchoolChaosUnstable тест; Stellar island не принят целиком"],
    "Cosmos": ["BlackHole-фаза + self-force cancel (Stellar H1-fix); Stellar island не принят целиком"],
}
SCHOOL_TESTS = {
    "Death": "Game.Levels.SchoolDeathNecrosis (PlayRoomSchoolTests.cpp:68)",
    "Space": "Game.Levels.SchoolSpaceBlink (PlayRoomSchoolTests.cpp:110)",
    "Chaos": "Game.Levels.SchoolChaosUnstable (PlayRoomSchoolTests.cpp:139)",
    "Time": "Game.Levels.SchoolTimeDilation (PlayRoomSchool4Tests.cpp:92)",
    "Memory": "Game.Levels.SchoolMemoryEcho (PlayRoomSchool4Tests.cpp:129, только запись)",
    "Nature": "Game.Levels.SchoolNatureRegen (PlayRoomSchool4Tests.cpp:154)",
    "Blood": "Game.Levels.SchoolBloodLifesteal (PlayRoomSchool4Tests.cpp:190)",
}
UNSUPPORTED_ASPECTS = {
    "Gebo": ["левитация/восходящая гравитация (дельта только вниз)"],
    "Mannaz": ["воспроизведение эха памяти (replay UNSUPPORTED, только запись)"],
    "Othala": ["воспроизведение эха памяти (replay UNSUPPORTED)"],
    "Akasha": ["воспроизведение эха памяти (replay UNSUPPORTED)"],
    "Wunjo": ["прямой пакетный исход (positive-part; LightFlux не канал пакета)"],
    "Synthesis": ["прямой пакетный исход (отрицательная энтропия сбрасывается)"],
    "Cosmos": ["прямой пакетный исход от энтропии (но BlackHole-триггер есть)"],
    "Wyrd": ["прямой пакетный исход (Void поля не канал пакета; Void-цена кастера отдельно)"],
}


def build_inventory():
    inv = []
    for rid in RUNES:
        d = SOLO[rid]
        chans = {}
        for ch, v in d.items():
            if ch in ("RandomShift", "NormalTarget"):
                continue
            chans[ch] = v
        # All 55 unordered pairs-with-repetition among the first 10 runes exist
        # (including every self-pair), so each first-10 rune interacts with all
        # first-10 runes, itself included.
        pairs_with = sorted(FIRST10) if rid in FIRST10 else []
        triples_with = sorted({t for t in TRIPLES if rid in t})
        special = []
        if rid == "Perthro":
            special.append("STOCHASTIC: per-cast random factor [0.75,1.25] on Memory (RuneEffects.cpp DrawPerthroRandom); pinned to 1.0 in this analysis")
        if rid == "Balance":
            special.append("RELAXATION: pulls LifeForce/DeathForce/Entropy toward NormalTarget=0.5, rate 0.5*M; nonlinear, order-dependent, fixed point 0.5")
        if "Velocity" in chans:
            special.append("VELOCITY_FEEDBACK: adds along current field velocity direction (+X when zero); amplifies existing motion, order-sensitive with direction changes")
        if rid == "Claw":
            special.append("CUT_RUNE: lead position routes production cast to FractureGC source-mesh cutting (RuneTypes.h RuneCutMapping::IsCutRune); no thermal shock required")
        if rid in ("TheOne", "Chaos", "Cosmos"):
            special.append("COSMIC_TRIGGER: seeds stellar phase Star/Supernova/BlackHole (RunePhysicsComponent.cpp TriggerCosmicFromRune ~line 660)")
        if rid == "Gebo":
            special.append("GRAVITY_STATUS: adds DOWNWARD acceleration (Gravity.Z -= 5*M; no upward/levitation delta exists for any rune); granted via RuneFieldChaos uniform field controller, 3 s (ApplyGravityStatus); ritual Gebo x5 counts chainLength*3 stellar casts (H2)")
        inv.append({
            "id": rid,
            "canon_name": CANON_NAME.get(rid, rid),
            "enum": "ERuneId::" + rid,
            "level": LEVEL[rid],
            "school": SCHOOL[rid],
            "solo_channels_per_magnitude": chans,
            "special_semantics": special,
            "pair_partners_first10": pairs_with if rid in FIRST10 else [],
            "triple_patterns": [list(t) for t in triples_with],
            "status": "IMPLEMENTED_SOURCE",
            "status_rationale": "соло-эффект в коде + asset==RuneTuning parity закреплён (Game.Data.RuneEffectParity); декларация не считается реализацией",
            "verified_runtime_aspects": VERIFIED_ASPECTS.get(rid, []),
            "school_test_coverage": SCHOOL_TESTS.get(SCHOOL[rid], ""),
            "school_test_note": "покрытие S5 batch C2 (2026-12-06); индивидуальный per-test результат не верифицирован в этом RD",
            "unsupported_aspects": UNSUPPORTED_ASPECTS.get(rid, []),
            "stochastic": rid == "Perthro",
            "sources": {
                "enum": "Game/Source/Game/Runes/RuneTypes.h",
                "solo_csv": "Game/docs/data/runes.csv",
                "solo_code": "Game/Source/Game/Runes/RuneEffects.cpp (ApplyRuneById asset-first; Apply%s fallback)" % rid,
                "pairs": "Game/Source/Game/Runes/RuneMatrix.cpp ApplyPairInteraction",
                "triples": "Game/Source/Game/Runes/RuneMatrix.cpp ApplyTripleInteraction",
                "package": "Game/Source/Game/Runes/RuneEffectSolver.cpp BuildEffectPackage",
                "application": "Game/Source/Game/Runes/RunePhysicsComponent.cpp ApplyCast (line 124)",
                "school": "Game/docs/data/assign_rune_schools.py SCHOOL",
                "parity_gate": "Game.Data.RuneEffectParity / RuneParity, run-20261122-210556 (Data/data-gates.json DATA-1-F1-Runes)",
            },
        })
    return inv


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--analyze", action="store_true")
    ap.add_argument("--inventory", action="store_true")
    args = ap.parse_args()
    os.makedirs(RESULTS, exist_ok=True)
    rc = 0
    if args.selftest:
        failures = selftest()
        with open(os.path.join(RESULTS, "selftest.json"), "w", encoding="utf-8") as f:
            json.dump({"failures": failures, "passed": not failures}, f, indent=2)
        rc = 1 if failures else 0
    if args.inventory:
        inv = build_inventory()
        payload = {"commit": "b2f8c86889e02de101a673810c7593bc092ac0cb",
                   "count": len(inv), "runes": inv}
        with open(os.path.join(RESULTS, "rune_inventory.json"), "w", encoding="utf-8") as f:
            json.dump(payload, f, indent=2, ensure_ascii=False)
        root_inv = os.path.normpath(os.path.join(HERE, "..", "RUNE-INVENTORY.json"))
        with open(root_inv, "w", encoding="utf-8") as f:
            json.dump(payload, f, indent=2, ensure_ascii=False)
        print("inventory: %d runes -> results/rune_inventory.json + ../RUNE-INVENTORY.json" % len(inv))
    if args.analyze:
        pairs, psum, classes = analyze_pairs()
        with open(os.path.join(RESULTS, "pairs.json"), "w", encoding="utf-8") as f:
            json.dump({"summary": psum, "pairs": pairs}, f, indent=1)
        with open(os.path.join(RESULTS, "pair_signature_classes.json"), "w", encoding="utf-8") as f:
            json.dump(classes, f, indent=1)
        tsum, notable, order_ex = analyze_triples()
        with open(os.path.join(RESULTS, "triples_summary.json"), "w", encoding="utf-8") as f:
            json.dump({"summary": tsum, "pattern_triples": notable,
                       "order_sensitive_examples": order_ex}, f, indent=1)
        chains = analyze_chains()
        with open(os.path.join(RESULTS, "chains.json"), "w", encoding="utf-8") as f:
            json.dump(chains, f, indent=2)
        summary = {"pairs": psum, "triples": tsum, "curated_chains": len(chains),
                   "perthro": "pinned factor 1.0 (stochastic in gameplay)",
                   "model_scope": "field + package only; body application not simulated"}
        with open(os.path.join(RESULTS, "summary.json"), "w", encoding="utf-8") as f:
            json.dump(summary, f, indent=2)
        print(json.dumps(summary, indent=2))
    if not (args.selftest or args.analyze or args.inventory):
        ap.print_help()
    return rc


if __name__ == "__main__":
    sys.exit(main())
