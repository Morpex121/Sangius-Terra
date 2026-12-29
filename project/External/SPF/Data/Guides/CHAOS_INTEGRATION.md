# CHAOS_INTEGRATION

Authority split:
- SPF: material data, laws, state, thermal energy/enthalpy/phase transitions/composition, fields, adaptive representation, geometry transforms, state preservation, specialized solvers.
- Unreal/Chaos: native contacts/collisions/friction, supported rigid body dynamics, native sleep/wake, physics scene, rendering, characters, animation, Niagara, audio.
- Integration layer: units, geometry/collision publication, physical effect transfer, state sync, representation lifecycle, engine-limit diagnostics.

Do not:
- create two independent solvers controlling the same body motion;
- create a second source of material mass or energy;
- rewrite Chaos without proven need;
- assume Chaos wake semantics are universal across versions/APIs.

Verified Chaos finding in source (UE 5.8 / Chaos, tested terrain collider-swap fixture only):
- Removing or replacing a terrain collider woke a dormant body (sleepBefore=1, sleepAfter=0, awakeSeen=1).
- Both orders failed: disable old collider then create proxy (run-20261215-205931) and create proxy then disable old collider (run-20261215-210243; transient 41/40 collision chunks).
- Anti-loop: no third variation attempted. Candidates A1/A2/B are unaccepted, unimplemented hypotheses.

SPF UE plugin status is recorded in `SPF-STATUS.md`; do not treat `.uplugin` existence as working runtime integration.
