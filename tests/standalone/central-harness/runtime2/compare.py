"""Verify independent UE process reports and both persisted TT5 bodies."""
from pathlib import Path
import sys, hashlib, json, re, struct

root = Path("Game/Saved")
def require(value, message):
    if not value:
        raise ValueError(message)

def read(run, phase, full):
    report = root / "Automation" / ("run-" + run) / "index.json"
    tests = json.loads(report.read_text(encoding="utf-8-sig"))["tests"]
    names = [t["fullTestPath"] for t in tests]
    expected = Path(__file__).with_name("genesis.txt").read_text().splitlines() if full else [
        "WMS.Runtime2.DryPair", "WMS.01C.ColdProcessRestorePhase" + phase]
    require(sorted(names) == sorted(expected), names)
    require(all(t["state"] == "Success" and not t["errors"] for t in tests), run)
    log = (root / "Logs" / ("Tests-" + run + ".log")).read_text(encoding="utf-8-sig")
    rows = re.findall(r"LogAutomationController: DRY_STATE (\w+) mass=(\S+) energy=(\S+) K=(\S+) volume=(\S+) vertices=(\d+) shape=([a-f0-9]{64})", log)
    require(sorted(r[0] for r in rows) == ["metal_lab_world","mixed_lab_world"], rows)
    return {r[0]:r[1:] for r in rows}, log

folder, first, second = sys.argv[1:4]
require(first != second, "same process report")
a, log = read(first, "1", "--full" in sys.argv)
b, coldlog = read(second, "2", False)
require(a == b and a["metal_lab_world"][-1] != a["mixed_lab_world"][-1], (a,b))
for world, values in a.items():
    path, = (root / "WmsCopperTests" / folder / world / "TT5_v1").glob("gen-*.wms")
    data = path.read_bytes()
    env = json.loads(data)
    require(env["generator"]["generator_id"] == world[:-6], world)
    body, = env["payload"]["bodies"]
    require(body["body_id"] == "TT5_Copper", world)
    for recorded, stored in zip(values, [body["mass_kg"], body["internal_energy_j"], body["state"]["temperature_k"]]):
        require(struct.pack("f", float(recorded)) == struct.pack("f", stored), (recorded, stored))
    heat, = re.findall(r"LogAutomationController: HEAT "+world+r" start=(\S+) heat=(\S+) end=(\S+)", log)
    start, delta, end = map(float, heat)
    require(delta > 0 and start + delta == end, heat)
    cast = 0.
    if "--fehu" in sys.argv:
        pattern = r"LogAutomationController: FEHU "+world+r" joules=(\S+)"
        first_j, = re.findall(pattern, log)
        last_j, = re.findall(pattern, coldlog)
        cast = struct.unpack("f",struct.pack("f",float(first_j)))[0]
        ledger = body["state"]["magic_injection_j_by_source"]
        require(first_j == last_j and cast > 0 and ledger["status"]=="VALUE", ledger)
        require(ledger["value"]["Cast"] == cast, ledger)
        stored = body["internal_energy_j"]
        bits, = struct.unpack("I",struct.pack("f",stored))
        following, = struct.unpack("f",struct.pack("I",bits+1))
        require(stored > end and abs(stored-end-cast)<=2*(following-stored), (stored,end,cast))
    else:
        require(end == float(values[1]), heat)
    ms, = re.findall(r"LogAutomationController: DRY_CLOSE "+world+r" ms=(\S+)", log)
    print(json.dumps(dict(path=path.as_posix(), bytes=len(data), sha256=hashlib.sha256(data).hexdigest(),
                          cast_j=cast, close_ms=float(ms), state=values, genesis=first, restore=second)))
