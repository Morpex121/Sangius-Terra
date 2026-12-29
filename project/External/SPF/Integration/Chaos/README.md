# Chaos Integration Notes

SPF does not replace Chaos and does not own native contact/rigid-body simulation.

Recorded Chaos lifecycle finding (from Sangius Terra TERRAIN-SUPPORT-1, UE 5.8 test fixture):
- Swapping terrain colliders auto-woke a dormant body in both tested orders: (A) remove old collider then create proxy, (B) create proxy then remove old collider. `awakeSeen=1` in both.
- Scope: tested fixture only; do not assume universal for all Chaos versions or all collider mutation methods.
- Anti-loop: two failed attempts recorded; no third variation attempted.
- Candidate A1/A2/B are unimplemented/unaccepted hypotheses.
- 40 collision chunks / 45000 visual vertices are TerraLab project limits, not universal SPF laws; transient 41/40 was observed during synchronous swap.

See `Data/Knowledge/contracts.json` (`collision_lifecycle_chaos`, `physical_support_terrain`) and `Data/Knowledge/known_issues.json` for full reproduction/evidence fields.
