# CHECKPOINT — TL-RD C1

- Status: MODEL_ONLY (TL-RD-BASE.zip / profile A absent in sandbox; BASE.txt not available).
- Base reused: none. Reconstruction headers in include/ are labelled MODEL_ONLY.
- Done:
  - contracts fixed: event tie rule (grant before flow at T), integer units, exact rational time
  - stepped_sim vs event_sim (nearest-event closed form, incl. capacity hit and exhaustion instants)
  - horizons 1, 30, 365, event boundary H==T, exhaustion, exhaustion+1 tick
  - hand integer expectations vs C++: 0 mismatches
  - independent Python reference vs C++: 26/26 vectors, 0 mismatches
  - negative control on a copy: 6/7 cases detect injected defects (exit 0)
  - benchmark: event ~40-90x faster than stepped (same inputs, warmup 50, reps 300)
  - memory peak 8.4 MiB RSS; single process; one compile at a time
- First physical divergence (stock/spilled/unmet/depleted/dep_time): NONE up to 365 d
- First ANY divergence: `steps` only (S1 H=2: 2 vs 1; S2/S3 H=1: 2 vs 1)
- Artifacts: REPORT.md, results.json, run.log, SHA256SUMS, src/, include/, ref/, scripts/, tests/, RESULTS/
- Next (if base arrives): swap include/world_econ.hpp (+ optionally world_step.hpp) with profile A
  keeping RegionState/Params/stepped_sim/event_sim interface; rerun scripts/run_all.sh.
