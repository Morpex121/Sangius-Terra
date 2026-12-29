# UNITS_AND_PRECISION

Source: `Reference/Game/Source/Game/Physics/PhysicalUnits.h` and `Data/PhysicalConstants/physical_constants.json`.

- UE boundary: centimetres; internal physics: SI (m, kg, s, J, K).
- Conversions: linear x100, area/energy/torque x10^4, volume x10^6, force/impulse x100.
- Constants are physical values, not balance/world-rule knobs: StandardGravity 9.81 m/s^2, G=6.67430e-11, c=299792458, StefanBoltzmann=5.670374419e-8, VacuumPermittivity=8.854e-12 (game-scale source value), R=8.314462618.

Public API units:
- mass kg, temperature K, energy J, density kg/m^3, specific heat J/(kg*K), latent heat J/kg, conductivity W/(m*K), impulse N*s, electric charge C.

Precision:
- Adapted thermal core mirrors source `float` arithmetic (not double) to avoid silently changing the algorithm during migration.
- Independent oracle uses double closed-form enthalpy inversion and compares with documented tolerances (temperature <= 0.05 K, energy relative <= 1e-4 unless stricter test says otherwise).
- Source known issue: whole-lake water Cast residual +4194304 J due float accumulation in a huge-volume ledger; no general precision claim beyond tested scope.
- Do not compare float quantities for bit equality across different compilers/architectures without an explicit evidence entry.
- Historical/research external docs and registry figures preserve their original units; SPF public API uses the units above. No external data table was imported into SPF in SPF-EXTERNAL-TECH-1.
