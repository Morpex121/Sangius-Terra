# ENERGY_CONTRACT

Current SPF thermal core (`thermal_enthalpy`, `thermal_phase_change` contracts):
- Internal energy is extensible enthalpy anchored at 0 K; `InternalEnergy_J` is total energy J of the lumped body.
- `AddHeatEnergy(HeatJoules, MassKg)` adds heat, clamps total internal energy at zero, converts `h = InternalEnergy_J / MassKg` back to `Temperature_K`, `Phase`, `SolidFraction`, and returns actual applied energy delta.
- Enthalpy anchors: `cp_solid * T_melt`; `+ latent_fusion`; `+ cp_liquid * (T_boil - T_melt)`; `+ latent_vaporization`; then gas cp. Missing melt/boil anchor omits that plateau with a diagnostic warning.
- Plateau reporting follows source: fusion plateau keeps Phase=Solid while SolidFraction falls 1->0; boiling plateau keeps Phase=Liquid; decomposing materials never enter Liquid.
- Energy check: before + requested = after (or before + applied = after if clamp at zero occurs). `applied_heat_J` reports actual delta; `residual_J` reports unapplied/clamped difference.
- No spatial heat transfer, radiation, combustion, pressure work or electric Joule heating in SPF core yet.
- Historical SPH energetic inconsistency (`SPH-PRESSURE-ENERGY-1`) and REST scoping (`REST-THERMAL-SCOPE`) are documented blockers, not available capabilities.
