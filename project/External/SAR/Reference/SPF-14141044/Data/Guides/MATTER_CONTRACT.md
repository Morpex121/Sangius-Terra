# MATTER_CONTRACT

Core principles:
- MATTER EXISTS CONTINUOUSLY.
- SIMULATION IS ADAPTIVE.
- REPRESENTATION DOES NOT DEFINE PHYSICAL LAW.

Matter exists independently of Actor, UObject, visual mesh, active Chaos body, observer position, visual LOD or immediate simulation.

Representations: REST/DORMANT (compact), ACTIVE/INDIVIDUAL (local simulation), COLLECTIVE (physically justified collective), REAGGREGATION (controlled return to compact state). Transitions must not arbitrarily destroy physically significant properties or interaction consequences.

Truthfulness rules:
- No atom-level simulation is required; approximations must state their domain of applicability.
- Do not present unimplemented architecture as working capability.
- Absence of collision is not absence of matter (terrain/volume planet contract).
- SPF does not duplicate Chaos rigid-body/contact solving.

Current SPF implementation: only `lumped_material_state` in C++ core (mass/enthalpy/temperature/phase/solid fraction). REST/SPH/fields/collective/persistence are reference knowledge, not working SPF capabilities.
