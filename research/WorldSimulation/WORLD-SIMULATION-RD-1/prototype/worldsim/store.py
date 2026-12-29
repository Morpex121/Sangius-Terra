"""Crash-safe test-only storage (separate OS temp directory, never production Saved)."""
from __future__ import annotations

import copy
import json
import os
import shutil
import tempfile
from typing import Any

from .canonical import canonical_bytes, sha256_hex
from . import faults

CRASH_POINTS = ("before_temp", "mid_temp", "after_temp_fsync", "after_gen_replace", "mid_manifest", "after_manifest")


class SimulatedCrash(RuntimeError):
    def __init__(self, point: str):
        super().__init__(f"simulated crash at {point}")
        self.point = point


class StoreCorrupt(RuntimeError):
    pass


def make_test_root() -> str:
    """Create an isolated test store root under the OS temp directory."""
    root = tempfile.mkdtemp(prefix="worldsim-rd-store-")
    return root


def _fsync_dir(path: str) -> None:
    try:
        fd = os.open(path, os.O_RDONLY)
    except OSError:
        return
    try:
        os.fsync(fd)
    except OSError:
        pass
    finally:
        os.close(fd)


def _write_temp(directory: str, temp_path: str, data: bytes, crash_point: str | None) -> None:
    with open(temp_path, "wb") as f:
        if crash_point == "mid_temp":
            f.write(data[: max(1, len(data) // 2)])
            f.flush()
            os.fsync(f.fileno())
            raise SimulatedCrash("mid_temp")
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    if crash_point == "after_temp_fsync":
        raise SimulatedCrash("after_temp_fsync")


def _atomic_write(temp_path: str, final_path: str, data: bytes, crash_point: str | None = None,
                  crash_point_on_replace: str | None = None) -> None:
    if crash_point == "before_temp":
        raise SimulatedCrash("before_temp")
    if os.path.exists(temp_path):
        os.remove(temp_path)
    if crash_point == "mid_manifest":
        try:
            _write_temp(os.path.dirname(final_path), temp_path, data, "mid_temp")
        except SimulatedCrash as exc:
            raise SimulatedCrash("mid_manifest") from exc
    else:
        _write_temp(os.path.dirname(final_path), temp_path, data, crash_point)
    os.replace(temp_path, final_path)
    if crash_point_on_replace is not None:
        raise SimulatedCrash(crash_point_on_replace)
    _fsync_dir(os.path.dirname(final_path))


class TestStore:
    def __init__(self, root: str):
        self.root = os.path.abspath(root)
        os.makedirs(self.root, exist_ok=True)
        self.manifest_path = os.path.join(self.root, "manifest.json")
        self.prev_manifest_path = os.path.join(self.root, "manifest.prev.json")

    def _gen_path(self, gen: int) -> str:
        return os.path.join(self.root, f"gen_{gen:06d}.json")

    def _current_manifest(self) -> dict | None:
        if not os.path.exists(self.manifest_path):
            return None
        try:
            with open(self.manifest_path, "rb") as f:
                return json.loads(f.read().decode("utf-8"))
        except Exception:
            return None

    def _next_gen(self) -> int:
        gens = [0]
        for name in os.listdir(self.root):
            if name.startswith("gen_") and name.endswith(".json"):
                try:
                    gens.append(int(name[4:-5]))
                except ValueError:
                    pass
        m = self._current_manifest()
        if isinstance(m, dict) and isinstance(m.get("generation"), int):
            gens.append(m["generation"])
        return max(gens) + 1

    def _make_manifest(self, gen: int, data: bytes, payload: Any) -> bytes:
        manifest = {
            "format": "worldsim-store/v1",
            "generation": gen,
            "size": len(data),
            "payload_sha256": sha256_hex(data),
            "state_hash": payload.get("state_hash") if isinstance(payload, dict) else None,
        }
        return canonical_bytes(manifest)

    def commit(self, payload: Any, crash_at: str | None = None) -> dict:
        if crash_at is not None and crash_at not in CRASH_POINTS:
            raise ValueError(f"unknown crash point {crash_at!r}")
        data = canonical_bytes(payload)
        gen = self._next_gen()
        gen_path = self._gen_path(gen)
        if faults.is_fault("store_nonatomic_no_checksum"):
            # Mutant: manifest first, then direct non-atomic write to the final gen path.
            manifest_bytes = self._make_manifest(gen, data, payload)
            with open(self.manifest_path, "wb") as f:
                f.write(manifest_bytes)
                f.flush()
                os.fsync(f.fileno())
            with open(gen_path, "wb") as f:
                if crash_at in ("mid_temp", "after_temp_fsync"):
                    f.write(data[: max(1, len(data) // 2)])
                    f.flush()
                    raise SimulatedCrash(crash_at)
                f.write(data)
                f.flush()
            if crash_at is not None:
                raise SimulatedCrash(crash_at)
            return {"generation": gen, "path": gen_path, "payload_sha256": sha256_hex(data)}

        # 1) gen file: temp -> fsync -> replace
        try:
            _atomic_write(gen_path + ".tmp", gen_path, data, crash_at,
                          "after_gen_replace" if crash_at == "after_gen_replace" else None)
        except SimulatedCrash:
            raise
        # 2) retain previous manifest
        if os.path.exists(self.manifest_path):
            with open(self.manifest_path, "rb") as f:
                prev_bytes = f.read()
            _atomic_write(self.prev_manifest_path + ".tmp", self.prev_manifest_path, prev_bytes)
        # 3) new manifest: temp -> fsync -> replace
        new_manifest = self._make_manifest(gen, data, payload)
        try:
            _atomic_write(self.manifest_path + ".tmp", self.manifest_path, new_manifest,
                          "mid_manifest" if crash_at == "mid_manifest" else None,
                          "after_manifest" if crash_at == "after_manifest" else None)
        except SimulatedCrash:
            raise
        return {"generation": gen, "path": gen_path, "payload_sha256": sha256_hex(data)}

    def _read_generation(self, manifest: dict) -> dict:
        gen = manifest.get("generation")
        digest = manifest.get("payload_sha256")
        if not isinstance(gen, int) or gen < 1 or not isinstance(digest, str):
            raise StoreCorrupt("manifest fields invalid")
        path = self._gen_path(gen)
        if not os.path.exists(path):
            raise StoreCorrupt(f"generation file missing: {path}")
        with open(path, "rb") as f:
            data = f.read()
        if not faults.is_fault("store_nonatomic_no_checksum"):
            if sha256_hex(data) != digest:
                raise StoreCorrupt(f"checksum mismatch for generation {gen}")
        try:
            payload = json.loads(data.decode("utf-8"))
        except Exception as exc:
            raise StoreCorrupt(f"payload JSON invalid for generation {gen}: {exc}") from exc
        if isinstance(payload, dict) and manifest.get("state_hash") is not None:
            if payload.get("state_hash") != manifest.get("state_hash") and not faults.is_fault("store_nonatomic_no_checksum"):
                raise StoreCorrupt("manifest state_hash mismatch")
        return {"generation": gen, "payload": payload, "manifest": manifest}

    def recover(self) -> dict:
        """Return latest valid committed generation, else previous valid manifest, else fail closed."""
        errors = []
        for label, path in (("current", self.manifest_path), ("previous", self.prev_manifest_path)):
            if not os.path.exists(path):
                errors.append(f"{label}: missing")
                continue
            try:
                with open(path, "rb") as f:
                    manifest = json.loads(f.read().decode("utf-8"))
                return self._read_generation(manifest)
            except Exception as exc:
                errors.append(f"{label}: {exc}")
        raise StoreCorrupt("no valid committed generation: " + "; ".join(errors))

    def cleanup(self) -> None:
        if os.path.isdir(self.root):
            shutil.rmtree(self.root, ignore_errors=True)
