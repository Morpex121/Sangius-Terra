# REPRESENTATION_GUIDE

Representations are views/approximations over continuous matter, not physical law:
- REST / DORMANT: compact representation without active per-grain simulation.
- ACTIVE / INDIVIDUAL: local detailed physics (rigid body or local SPH patch).
- COLLECTIVE: physically justified aggregate dynamics (architecture NOT confirmed).
- REAGGREGATION: controlled return to compact representation preserving physical consequences.

Transition rules:
- Never silently discard mass, energy/enthalpy, charge, composition, geometry or lineage consequences.
- State authority must be explicit; do not let two independent solvers control one body's motion.
- Unreal/Chaos owns native contacts, collisions, friction, supported rigid dynamics, physics scene, rendering and native sleep/wake. SPF owns material data/laws/state, enthalpy, phase transitions, composition, fields, adaptive representation contracts, geometry transforms, persistence and specialized solvers.

Current SPF capability:
- `lumped_material_state` working in C++ thermal core;
- isolated C++ policy prototype SPF-REP-1 demonstrates stable Matter ID, Mechanical/Collision/Visual/Thermal representation slots, visual-change decoupling from physical support collider identity, Required/Predictive/Persistent/Visual residency regions, hard budget refusal and dirty-volume localization. It is **PROTOTYPED**, not a physics solver and not UE/Chaos runtime verified; Chaos collider-swap wake remains engine-level risk.
- `rigid_body_material_state`, `rest_volume`, `active_sph_patch`, `terrain_chunk`, `field_region`, `persistent_zone` are reference-only or blocked. See `SPF-REPRESENTATION-MAPPING.md` and `SPF-PHYSICAL-RESIDENCY.md`.
