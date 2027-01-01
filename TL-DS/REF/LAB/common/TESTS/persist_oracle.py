#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 · 06_PERSISTENCE · TESTS/persist_oracle.py

Independent Python parser/verifier for the model store files written by the C++
tests.  It does NOT call C++ code: it reads CURRENT, generation files, wrapper
header, SHA-256 (hashlib), canonical payload, resolves delta chains, applies
v1 migration and reproduces the recovery policy (CURRENT -> CURRENT.prev ->
fail closed).  It compares the reconciled state summary against the expected
summary recorded by the C++ in-memory state at capture time.

Usage: python3 TESTS/persist_oracle.py <oracle-dir> <out.json>
Exit 0 = all checks pass.
"""
import hashlib
import json
import math
import sys
from pathlib import Path

OWNER_COUNT = 5
MAX_PAYLOAD = 16 * 1024 * 1024
CURRENT_MAX = 4096
FILE_MAX = MAX_PAYLOAD + 4096


def sha256_hex(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def is_hex64(s: str) -> bool:
    return isinstance(s, str) and len(s) == 64 and all(c in "0123456789abcdef" for c in s)


def safe_token(s: str) -> bool:
    return bool(s) and len(s) <= 128 and all(c.isalnum() or c in "_-.@:" for c in s)


def parse_fhex(s: str) -> float:
    v = float.fromhex(s)
    if not math.isfinite(v):
        raise ValueError("non-finite")
    return v


def parse_current_file(path: Path):
    if not path.exists():
        return "ABSENT", {}
    b = path.read_bytes()
    if len(b) > CURRENT_MAX:
        return "INVALID", {"error": "current_too_large"}
    text = b.decode("utf-8", "replace")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines = lines[:-1]
    if len(lines) < 2 or lines[0] != "H6CURRENT 1":
        return "INVALID", {"error": "bad_current_magic"}
    fields = {}
    end = False
    for i, line in enumerate(lines[1:], 1):
        t = line.split(" ")
        if not t or t[0] == "":
            return "INVALID", {"error": "empty_current_line"}
        if t[0] == "END":
            if len(t) != 1 or i + 1 != len(lines):
                return "INVALID", {"error": "bad_current_end"}
            end = True
            break
        if len(t) != 2 or t[0] in fields:
            return "INVALID", {"error": "bad_or_duplicate_current_field"}
        fields[t[0]] = t[1]
    if not end:
        return "INVALID", {"error": "missing_current_end"}
    for k in ("epoch", "revision", "generation", "file", "sha256", "payload_sha256"):
        if k not in fields:
            return "INVALID", {"error": "missing_current_" + k}
    m = {
        "epoch": int(fields["epoch"]), "revision": int(fields["revision"]),
        "generation": int(fields["generation"]), "file": fields["file"],
        "file_sha256": fields["sha256"], "payload_sha256": fields["payload_sha256"],
    }
    f = m["file"]
    if f.startswith(".") or "/" in f or "\\" in f or not f.startswith("gen_") or not f.endswith(".pst"):
        return "INVALID", {"error": "bad_current_file_name"}
    if not is_hex64(m["file_sha256"]) or not is_hex64(m["payload_sha256"]):
        return "INVALID", {"error": "bad_current_sha"}
    if m["epoch"] < 1 or m["revision"] == 0 or m["generation"] == 0:
        return "INVALID", {"error": "bad_current_identity"}
    return "OK", m


def unwrap_file(b: bytes):
    if len(b) > FILE_MAX:
        raise ValueError("file_too_large")
    p1 = b.find(b"\n")
    if p1 < 0:
        raise ValueError("truncated_header")
    first = b[:p1].decode("ascii", "replace").split(" ")
    if len(first) != 2 or first[0] != "H6FILE":
        raise ValueError("bad_file_magic")
    try:
        fv = int(first[1])
    except ValueError:
        raise ValueError("bad_file_version")
    if fv < 1:
        raise ValueError("bad_file_version")
    if fv > 2:
        raise Unsupported("unsupported_file_version_%d" % fv)
    p2 = b.find(b"\n", p1 + 1)
    if p2 < 0:
        raise ValueError("truncated_length_line")
    l2 = b[p1 + 1:p2].decode("ascii", "replace").split(" ")
    if len(l2) != 2 or l2[0] != "length":
        raise ValueError("bad_length_line")
    length = int(l2[1])
    if length > MAX_PAYLOAD:
        raise ValueError("payload_too_large")
    p3 = b.find(b"\n", p2 + 1)
    if p3 < 0:
        raise ValueError("truncated_sha_line")
    l3 = b[p2 + 1:p3].decode("ascii", "replace").split(" ")
    if len(l3) != 2 or l3[0] != "sha256" or not is_hex64(l3[1]):
        raise ValueError("bad_sha_line")
    expected = l3[1]
    p4 = b.find(b"\n", p3 + 1)
    if p4 < 0:
        raise ValueError("truncated_separator")
    if b[p3 + 1:p4] != b"---":
        raise ValueError("bad_separator")
    off = p4 + 1
    rest = b[off:]
    if len(rest) < length:
        raise ValueError("truncated_payload")
    if len(rest) != length:
        raise ValueError("length_mismatch")
    payload = rest
    got = sha256_hex(payload)
    if got != expected:
        raise ValueError("checksum_mismatch")
    return fv, payload, got


class Unsupported(Exception):
    pass


def parse_payload(payload: bytes):
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload_too_large")
    text = payload.decode("utf-8")
    if "\r" in text:
        raise ValueError("carriage_return_not_canonical")
    if not text.endswith("\n"):
        raise ValueError("payload_not_newline_terminated")
    lines = text[:-1].split("\n")
    if len(lines) < 2 or lines[0] != "H6PAYLOAD":
        raise ValueError("bad_payload_magic")
    sv = lines[1].split(" ")
    if len(sv) != 2 or sv[0] != "schema":
        raise ValueError("missing_schema_line")
    schema = int(sv[1])
    if schema > 2:
        raise Unsupported("unsupported_schema_version_%d" % schema)
    if schema not in (1, 2):
        raise ValueError("bad_schema_version")
    d = {
        "schema": schema, "is_delta": False, "world_id": None, "zone_id": None,
        "epoch": None, "revision": None, "generation": None, "next_body_generation": None,
        "watermark": None, "base_revision": 0, "base_generation": 0, "base_checksum": "-",
        "clocks": None, "owner_rev": None, "owner_parts": [None] * OWNER_COUNT,
        "tombstones": {}, "replay": [], "bodies": {}, "removed": [], "migrated": False,
        "source_schema": schema,
    }
    seen_scalar = set()
    seen_owner = [False] * OWNER_COUNT
    seen_end = False
    for line in lines[2:]:
        if line == "":
            raise ValueError("empty_line")
        t = line.split(" ")
        if t[0] == "END":
            if len(t) != 1:
                raise ValueError("bad_END")
            seen_end = True
            break
        if schema == 1:
            if t[0] == "world" and len(t) == 2:
                d["world_id"] = t[1]
            elif t[0] == "zone" and len(t) == 2:
                d["zone_id"] = t[1]
            elif t[0] == "epoch" and len(t) == 2:
                d["epoch"] = int(t[1])
            elif t[0] == "revision" and len(t) == 2:
                d["revision"] = int(t[1])
            elif t[0] == "clock" and len(t) == 4:
                d["clocks"] = {"tick": int(t[1]), "debt_s": 0.0,
                               "accumulator_s": parse_fhex(t[2]), "last_dt_s": parse_fhex(t[3])}
            elif t[0] == "owner_rev" and len(t) == 1 + OWNER_COUNT:
                d["owner_rev"] = [int(x) for x in t[1:]]
            elif t[0] == "owner_part" and len(t) == 3:
                idx = int(t[1])
                if idx >= OWNER_COUNT or seen_owner[idx]:
                    raise ValueError("bad_owner_part")
                seen_owner[idx] = True
                d["owner_parts"][idx] = b"" if t[2] == "-" else bytes.fromhex(t[2])
            elif t[0] == "body_v1":
                if len(t) < 11:
                    raise ValueError("body_v1_short")
                b = {
                    "id": t[1], "owner": int(t[2]), "generation": int(t[3]), "revision": int(t[4]),
                    "mass_kg": parse_fhex(t[5]), "charge_C": parse_fhex(t[6]),
                    "internal_energy_J": parse_fhex(t[7]), "temperature_K": parse_fhex(t[8]),
                    "solid_fraction": parse_fhex(t[9]), "residency": 0, "fuel_s": 0.0,
                    "remaining_fuel_s": 0.0, "burning": False, "destroying": False,
                    "composition": [],
                }
                ncomp = int(t[10])
                if len(t) != 11 + ncomp * 2:
                    raise ValueError("body_v1_token_count")
                for i in range(ncomp):
                    b["composition"].append((t[11 + i * 2], parse_fhex(t[12 + i * 2])))
                if b["id"] in d["bodies"]:
                    raise ValueError("duplicate_body")
                d["bodies"][b["id"]] = b
            else:
                raise ValueError("unknown_legacy_key_" + t[0])
            continue
        # schema 2
        def once(key):
            if key in seen_scalar:
                raise ValueError("duplicate_" + key)
            seen_scalar.add(key)
        if t[0] == "kind" and len(t) == 2:
            once("kind")
            if t[1] not in ("full", "delta"):
                raise ValueError("bad_kind")
            d["is_delta"] = t[1] == "delta"
        elif t[0] == "world" and len(t) == 2:
            once("world"); d["world_id"] = t[1]
        elif t[0] == "zone" and len(t) == 2:
            once("zone"); d["zone_id"] = t[1]
        elif t[0] == "epoch" and len(t) == 2:
            once("epoch"); d["epoch"] = int(t[1])
        elif t[0] == "revision" and len(t) == 2:
            once("revision"); d["revision"] = int(t[1])
        elif t[0] == "generation" and len(t) == 2:
            once("generation"); d["generation"] = int(t[1])
        elif t[0] == "next_body_generation" and len(t) == 2:
            once("next_body_generation"); d["next_body_generation"] = int(t[1])
        elif t[0] == "watermark" and len(t) == 2:
            once("watermark"); d["watermark"] = int(t[1])
        elif t[0] == "base_revision" and len(t) == 2:
            once("base_revision"); d["base_revision"] = int(t[1])
        elif t[0] == "base_generation" and len(t) == 2:
            once("base_generation"); d["base_generation"] = int(t[1])
        elif t[0] == "base_checksum" and len(t) == 2:
            once("base_checksum"); d["base_checksum"] = t[1]
        elif t[0] == "clock" and len(t) == 5:
            once("clock")
            d["clocks"] = {"tick": int(t[1]), "debt_s": parse_fhex(t[2]),
                           "accumulator_s": parse_fhex(t[3]), "last_dt_s": parse_fhex(t[4])}
        elif t[0] == "owner_rev" and len(t) == 1 + OWNER_COUNT:
            once("owner_rev"); d["owner_rev"] = [int(x) for x in t[1:]]
        elif t[0] == "owner_part" and len(t) == 3:
            idx = int(t[1])
            if idx >= OWNER_COUNT or seen_owner[idx]:
                raise ValueError("bad_owner_part")
            seen_owner[idx] = True
            d["owner_parts"][idx] = b"" if t[2] == "-" else bytes.fromhex(t[2])
        elif t[0] == "tombstone" and len(t) == 3:
            gen = int(t[2])
            if not safe_token(t[1]) or gen == 0 or t[1] in d["tombstones"]:
                raise ValueError("bad_tombstone")
            d["tombstones"][t[1]] = gen
        elif t[0] == "replay" and len(t) == 3:
            d["replay"].append((int(t[1]), t[2]))
            if len(d["replay"]) > 256:
                raise ValueError("replay_window_too_large")
        elif t[0] == "removed" and len(t) == 2:
            d["removed"].append(t[1])
        elif t[0] == "body" and len(t) >= 16:
            if len(t) < 16:
                raise ValueError("body_line_short")
            b = {
                "id": t[1], "owner": int(t[2]), "residency": int(t[3]), "generation": int(t[4]),
                "revision": int(t[5]), "mass_kg": parse_fhex(t[6]), "charge_C": parse_fhex(t[7]),
                "internal_energy_J": parse_fhex(t[8]), "temperature_K": parse_fhex(t[9]),
                "solid_fraction": parse_fhex(t[10]), "fuel_s": parse_fhex(t[11]),
                "remaining_fuel_s": parse_fhex(t[12]), "burning": t[13] == "1",
                "destroying": t[14] == "1", "composition": [],
            }
            ncomp = int(t[15])
            if len(t) != 16 + ncomp * 2:
                raise ValueError("body_token_count")
            for i in range(ncomp):
                b["composition"].append((t[16 + i * 2], parse_fhex(t[17 + i * 2])))
            if b["id"] in d["bodies"]:
                raise ValueError("duplicate_body")
            d["bodies"][b["id"]] = b
        else:
            raise ValueError("unknown_key_" + t[0])
    if not seen_end:
        raise ValueError("missing_END")
    if schema == 1:
        # migrate v1 -> v2
        for k in ("world_id", "zone_id", "epoch", "revision", "clocks", "owner_rev"):
            if d[k] is None:
                raise ValueError("missing_legacy_" + k)
        if any(not seen_owner[i] for i in range(OWNER_COUNT)):
            raise ValueError("missing_legacy_owner_part")
        d["schema"] = 2
        d["is_delta"] = False
        d["generation"] = d["revision"]
        d["next_body_generation"] = 1
        d["watermark"] = 0
        d["base_revision"] = 0
        d["base_generation"] = 0
        d["base_checksum"] = "-"
        d["tombstones"] = {}
        d["replay"] = []
        d["migrated"] = True
        for b in d["bodies"].values():
            b["residency"] = 0
            b["fuel_s"] = 0.0
            b["remaining_fuel_s"] = 0.0
            b["burning"] = False
            b["destroying"] = False
            d["next_body_generation"] = max(d["next_body_generation"], b["generation"] + 1)
    else:
        for k in ("kind", "world", "zone", "epoch", "revision", "generation", "next_body_generation",
                  "watermark", "base_revision", "base_generation", "base_checksum", "clock", "owner_rev"):
            if k not in seen_scalar:
                raise ValueError("missing_" + k)
        if any(not seen_owner[i] for i in range(OWNER_COUNT)):
            raise ValueError("missing_owner_part")
    # structural validation independent of C++
    if d["owner_rev"] is None or any(x != d["revision"] for x in d["owner_rev"]):
        raise ValueError("owner_revision_mismatch")
    if not safe_token(d["world_id"]) or not safe_token(d["zone_id"]):
        raise ValueError("bad_ids")
    for bid, b in d["bodies"].items():
        if bid != b["id"] or not safe_token(bid):
            raise ValueError("bad_body_id")
        if bid in d["tombstones"]:
            raise ValueError("resurrection")
        if b["owner"] < 0 or b["owner"] >= OWNER_COUNT or b["residency"] not in (0, 1):
            raise ValueError("bad_body_enum")
        if b["mass_kg"] < 0 or b["temperature_K"] < 0 or b["solid_fraction"] < 0 or b["solid_fraction"] > 1:
            raise ValueError("bad_body_range")
        if b["fuel_s"] < 0 or b["remaining_fuel_s"] < 0 or b["remaining_fuel_s"] > b["fuel_s"] + 1e-9:
            raise ValueError("bad_fuel")
        s = sum(x for _, x in b["composition"])
        if b["composition"] and s > 1 + 1e-9:
            raise ValueError("bad_composition")
    if d["replay"]:
        seqs = [s for s, _ in d["replay"]]
        if seqs != sorted(seqs) or len(set(seqs)) != len(seqs) or max(seqs) > d["watermark"]:
            raise ValueError("bad_replay")
    maxgen = max([b["generation"] for b in d["bodies"].values()] + list(d["tombstones"].values()) + [0])
    if d["next_body_generation"] <= maxgen:
        raise ValueError("bad_next_body_generation")
    return d


def load_file(dir_path: Path, path: Path, depth=0):
    if depth > 32:
        raise ValueError("delta_chain_too_deep")
    b = path.read_bytes()
    fv, payload, payload_sha = unwrap_file(b)
    d = parse_payload(payload)
    out = {"data": d, "payload_sha": payload_sha, "file_sha": sha256_hex(b),
           "migrated": d["migrated"], "source_schema": d["source_schema"], "state": None}
    if not d["is_delta"]:
        out["state"] = reconcile(None, d)
        return out
    base_name = "gen_%d_%d_%d.pst" % (d["epoch"], d["base_revision"], d["base_generation"])
    base = load_file(dir_path, dir_path / base_name, depth + 1)
    if base["payload_sha"] != d["base_checksum"]:
        raise ValueError("delta_base_checksum_mismatch")
    bs = base["state"]
    if bs["revision"] != d["base_revision"] or bs["generation"] != d["base_generation"] or bs["epoch"] != d["epoch"]:
        raise ValueError("delta_base_identity_mismatch")
    out["state"] = reconcile(bs, d)
    return out


def reconcile(base, d):
    if not d["is_delta"]:
        if d["base_revision"] != 0 or d["base_generation"] != 0 or d["base_checksum"] != "-" or d["removed"]:
            raise ValueError("full_has_delta_fields")
        bodies = dict(d["bodies"])
    else:
        if base is None:
            raise ValueError("delta_without_base")
        if (base["world_id"] != d["world_id"] or base["zone_id"] != d["zone_id"] or base["epoch"] != d["epoch"]):
            raise ValueError("delta_identity_mismatch")
        if base["revision"] != d["base_revision"] or base["generation"] != d["base_generation"]:
            raise ValueError("delta_base_revision_mismatch")
        if d["revision"] <= base["revision"]:
            raise ValueError("delta_not_newer")
        bodies = dict(base["bodies"])
        for rid in d["removed"]:
            if rid not in bodies:
                raise ValueError("delta_removed_missing_" + rid)
            del bodies[rid]
        bodies.update(d["bodies"])
    state = {
        "world_id": d["world_id"], "zone_id": d["zone_id"], "epoch": d["epoch"],
        "revision": d["revision"], "generation": d["generation"],
        "next_body_generation": d["next_body_generation"], "watermark": d["watermark"],
        "clocks": dict(d["clocks"]), "owner_rev": list(d["owner_rev"]),
        "owner_parts": list(d["owner_parts"]), "tombstones": dict(d["tombstones"]),
        "replay": list(d["replay"]), "bodies": bodies,
    }
    return state


def load_store(dir_path: Path):
    st, cur = parse_current_file(dir_path / "CURRENT")
    result = {"status": "UNKNOWN", "migrated": False, "state": None}
    if st == "OK":
        path = dir_path / cur["file"]
        try:
            if not path.exists():
                raise ValueError("target_not_found")
            b = path.read_bytes()
            if sha256_hex(b) != cur["file_sha256"]:
                raise ValueError("file_sha_mismatch")
            fl = load_file(dir_path, path)
            state = fl["state"]
            if (state["epoch"], state["revision"], state["generation"]) != (cur["epoch"], cur["revision"], cur["generation"]):
                raise ValueError("current_meta_state_mismatch")
            if fl["payload_sha"] != cur["payload_sha256"]:
                raise ValueError("payload_sha_mismatch")
            result.update({"status": "OK", "migrated": fl["migrated"], "state": state,
                           "source_schema": fl["source_schema"], "payload_sha": fl["payload_sha"]})
            return result
        except Unsupported as e:
            result.update({"status": "UNSUPPORTED", "detail": str(e)})
            return result
        except Exception as e:
            result["detail"] = str(e)
            # fall through to CURRENT.prev
        st2, prev = parse_current_file(dir_path / "CURRENT.prev")
        if st2 == "OK":
            try:
                path2 = dir_path / prev["file"]
                b2 = path2.read_bytes()
                if sha256_hex(b2) != prev["file_sha256"]:
                    raise ValueError("prev_file_sha_mismatch")
                fl2 = load_file(dir_path, path2)
                stv = fl2["state"]
                if (stv["epoch"], stv["revision"], stv["generation"]) != (prev["epoch"], prev["revision"], prev["generation"]):
                    raise ValueError("prev_meta_state_mismatch")
                result.update({"status": "DEGRADED_PREVIOUS", "migrated": fl2["migrated"], "state": stv,
                               "payload_sha": fl2["payload_sha"]})
                return result
            except Exception as e:
                result["detail"] += "; prev=" + str(e)
        result["status"] = "CORRUPT_FAIL_CLOSED"
        return result
    if st == "INVALID":
        st2, prev = parse_current_file(dir_path / "CURRENT.prev")
        if st2 == "OK":
            try:
                path2 = dir_path / prev["file"]
                b2 = path2.read_bytes()
                if sha256_hex(b2) != prev["file_sha256"]:
                    raise ValueError("prev_file_sha_mismatch")
                fl2 = load_file(dir_path, path2)
                stv = fl2["state"]
                result.update({"status": "DEGRADED_PREVIOUS", "migrated": fl2["migrated"], "state": stv,
                               "payload_sha": fl2["payload_sha"]})
                return result
            except Exception as e:
                result["detail"] = str(e)
        result["status"] = "CORRUPT_FAIL_CLOSED"
        return result
    # CURRENT absent
    st2, prev = parse_current_file(dir_path / "CURRENT.prev")
    if st2 == "OK":
        try:
            path2 = dir_path / prev["file"]
            b2 = path2.read_bytes()
            if sha256_hex(b2) != prev["file_sha256"]:
                raise ValueError("prev_file_sha_mismatch")
            fl2 = load_file(dir_path, path2)
            result.update({"status": "DEGRADED_PREVIOUS", "migrated": fl2["migrated"], "state": fl2["state"]})
            return result
        except Exception:
            pass
    result["status"] = "NO_SNAPSHOT"
    return result


def summarize(state):
    bodies = state["bodies"]
    mass = charge = energy = 0.0
    temps = []
    destroying = burning = active = remote = comp = 0
    for bid in sorted(bodies):
        b = bodies[bid]
        mass += b["mass_kg"]
        charge += b["charge_C"]
        energy += b["internal_energy_J"]
        temps.append(b["temperature_K"])
        destroying += 1 if b["destroying"] else 0
        burning += 1 if b["burning"] else 0
        active += 1 if b["residency"] == 0 else 0
        remote += 1 if b["residency"] == 1 else 0
        comp += len(b["composition"])
    tmin = temps[0] if temps else 0.0
    tmax = temps[0] if temps else 0.0
    for t in temps[1:]:
        tmin = min(tmin, t)
        tmax = max(tmax, t)
    c = state["clocks"]
    return {
        "bodies": len(bodies), "tombstones": len(state["tombstones"]), "destroying": destroying,
        "burning": burning, "active": active, "remote": remote, "composition_entries": comp,
        "replay_recent": len(state["replay"]), "revision": state["revision"],
        "generation": state["generation"], "epoch": state["epoch"], "watermark": state["watermark"],
        "debt_s": c["debt_s"], "tick": c["tick"], "mass_sum": mass, "charge_sum": charge,
        "energy_sum": energy, "temp_min": tmin, "temp_max": tmax, "owner_parts": OWNER_COUNT,
    }


def main():
    if len(sys.argv) < 3:
        print("usage: persist_oracle.py <oracle-dir> <out.json>")
        return 2
    oracle_dir = Path(sys.argv[1])
    out_json = Path(sys.argv[2])
    checks = []

    def chk(case, name, ok, detail=""):
        checks.append({"case": case, "name": name, "ok": bool(ok), "detail": str(detail)})

    index = json.loads((oracle_dir / "index.json").read_text(encoding="utf-8"))
    cases = index.get("cases", [])
    chk("GLOBAL", "index_has_cases", len(cases) >= 8, "cases=%d" % len(cases))
    for c in cases:
        cid = c["id"]
        d = oracle_dir / c["dir"]
        lr = load_store(d)
        chk(cid, "status", lr["status"] == c["expect_status"], "%s vs %s" % (lr["status"], c["expect_status"]))
        chk(cid, "migrated_flag", bool(lr.get("migrated", False)) == bool(c.get("expect_migrated", False)),
            "got=%s expected=%s" % (lr.get("migrated", False), c.get("expect_migrated", False)))
        if c.get("expect_summary") is not None:
            if lr["state"] is None:
                chk(cid, "state_present", False, lr.get("detail", ""))
                continue
            s = summarize(lr["state"])
            exp = c["expect_summary"]
            int_keys = ["bodies", "tombstones", "destroying", "burning", "active", "remote",
                        "composition_entries", "replay_recent", "revision", "generation", "epoch",
                        "watermark", "tick", "owner_parts"]
            int_ok = all(int(s[k]) == int(exp[k]) for k in int_keys)
            diffs = {k: (s[k], exp[k]) for k in int_keys if int(s[k]) != int(exp[k])}
            chk(cid, "summary_integers", int_ok, "diffs=%s" % diffs)
            double_keys = ["debt_s", "mass_sum", "charge_sum", "energy_sum", "temp_min", "temp_max"]
            d_ok = True
            dd = {}
            for k in double_keys:
                a = float(s[k])
                b = float.fromhex(exp[k]) if isinstance(exp[k], str) and exp[k].startswith(("0x", "-0x", "+0x")) else float(exp[k])
                tolv = 1e-12 if k == "debt_s" else 1e-9
                if not math.isclose(a, b, rel_tol=1e-12, abs_tol=tolv):
                    d_ok = False
                    dd[k] = (a, b)
            chk(cid, "summary_doubles", d_ok, "diffs=%s" % dd)
            # independent invariant checks on parsed state
            st = lr["state"]
            chk(cid, "owners_consistent", all(x == st["revision"] for x in st["owner_rev"]),
                "rev=%d" % st["revision"])
            chk(cid, "no_resurrection", all(bid not in st["tombstones"] for bid in st["bodies"]),
                "tombstones=%d bodies=%d" % (len(st["tombstones"]), len(st["bodies"])))
            # arithmetic mass conservation check vs body sum already in summary; also composition sum
            comp_ok = True
            for b in st["bodies"].values():
                if b["composition"]:
                    ssum = sum(x for _, x in b["composition"])
                    if ssum > 1.0 + 1e-9:
                        comp_ok = False
            chk(cid, "composition_closed", comp_ok, "")
        # extra: crash_old_current must not use the newer orphan generation
        if cid == "crash_old_current":
            gens = sorted(p.name for p in d.glob("gen_*.pst"))
            used_ok = lr["status"] == "OK" and lr["state"]["revision"] == 1
            chk(cid, "orphan_generation_ignored", used_ok and len(gens) >= 2,
                "gens=%s used_rev=%s" % (gens, lr["state"]["revision"] if lr["state"] else None))
    passed = sum(1 for c in checks if c["ok"])
    failed = len(checks) - passed
    out = {"stage": "06_PERSISTENCE", "oracle": "persist_oracle.py", "level": "MODEL_ONLY independent Python parser",
           "checks": checks, "checks_pass": passed, "checks_fail": failed, "pass": passed, "fail": failed,
           "total": len(checks)}
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_json.write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")
    for c in checks:
        print("[%s] %s %s — %s" % ("PASS" if c["ok"] else "FAIL", c["case"], c["name"], c["detail"]))
    print("oracle: PASS %d FAIL %d" % (passed, failed))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
