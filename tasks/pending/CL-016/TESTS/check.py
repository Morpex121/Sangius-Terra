"""Run against the proposed CLI. Without a candidate, only validate the fixture."""
from pathlib import Path
import math, json, subprocess, sys
p = Path(__file__).resolve().parent
sample = (p.parent / "REPRODUCER/case.json").read_bytes()
expected = json.loads((p / "expected.json").read_bytes())
def same(a, b):
    if isinstance(b, list):
        return isinstance(a, list) and len(a) == len(b) and all(same(x,y) for x,y in zip(a,b))
    if type(b) in (float, int):
        return type(a) in (float, int) and math.isclose(a,b,abs_tol=1e-9,rel_tol=1e-9)
    return type(a) is type(b) and a == b
if not isinstance(json.loads(sample), dict):
    sys.exit("invalid input")
if len(sys.argv) == 1:
    sys.exit("NOT_RUN: provide candidate solve.py")
if len(sys.argv) != 2:
    sys.exit("expected one candidate")
value = json.loads(subprocess.check_output([sys.executable, "-B", sys.argv[1]],input=sample,timeout=30))
if not same(value, expected):
    sys.exit(f"FAIL {value!r} vs {expected!r}")
print("PASS sample only")
