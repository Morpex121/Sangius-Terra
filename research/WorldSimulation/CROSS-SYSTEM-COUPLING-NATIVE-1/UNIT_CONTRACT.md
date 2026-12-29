# UNIT_CONTRACT — CROSS-SYSTEM-COUPLING-NATIVE-1

Authoritative boundary is SI double. UE cm/float is only an explicit adapter
applied once; no mixed unit arithmetic inside contracts.

| Quantity | SI unit | Example contract | Notes |
|---|---|---|---|
| length | m | `FVec3d`, portal transforms | `cm_to_m(x)=x*0.01`, `m_to_cm(x)=x*100`; mutation x100 must fail E01 |
| time / dt | s | `validate_dt`, `ValidateDt` | finite, `dt > 0`, bounded; rate 0 domain stopped |
| mass | kg | ledger, patches, crafting | double accumulator |
| velocity / momentum | m/s, kg·m/s | contact, water, gravity | vector in world frame |
| angular velocity / momentum | rad/s, kg·m²/s | point contact | angular momentum about explicit origin point |
| inertia | kg·m² | contact fixture | scalar sphere/isotropic fixture only |
| force / impulse | N, N·s | contact, Lorentz, buoyancy | impulse applied once |
| energy / enthalpy / work / heat | J | ledger, phase, circuit | separate source/sink/physical/numerical/unresolved buckets |
| power | W | EM | magnetic power zero for point charge fixture |
| temperature | K | phase/thermal | 273.15/373.15 K is owner proposal, not migration |
| specific heat / latent | J/(kg·K), J/kg | phase fixture | no second material table |
| electrical charge / current / voltage / resistance | C, A, V, Ohm | RC circuit, Joule event | charge recorded in ledger |
| electric/magnetic field | V/m, T | Lorentz | advanced EM models NOT_RUN |
| chemical amount / species | mol | patch species, crafting | element/species keyed map |
| work units / bytes | integer units / bytes | ARS/SAR budget | advisory only, not timing |
| ids / generation / epoch | strings / uint64 | `FIdGeneration` | stable ids, canonical sort, no pointers |

Precision policy: finite check at entry and after arithmetic; overflow reject;
no silent clamp; explicit `EStatus`/`ContractError` code; relative/absolute
tolerances are per scenario in `SPEC.json`. Missing material data fails closed
(`UNKNOWN_MATERIAL` / unsupported operation) — no invented properties.
