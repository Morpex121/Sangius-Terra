# TerraLab Handoff — Units, Frames and Conversion Contract

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Rule:** SPF public/native API is SI double precision; conversions are explicit at the boundary, never implicit in SPF solvers. No physical algorithm was changed in Gate C to unify signatures.

## SPF SI units by model

| Model / symbol | Quantity and unit |
|---|---|
| `CoupledE2Session` | `EAvailableJ`, `ECapacityJ`, `WSource*`, `QInternal*`, `QCoil*`, `QLoad*`, `QJoule`, `DeltaWmag`, `DeltaK`, `ThermalCumulativeHeatJ` in J; `I` in A; `VocV`/`V` terminal/source voltages in V; `RintOhm`/`RcoilOhm`/`RloadOhm` in Ohm; `L0H`/`LqHPerM` in H and H/m (here q in m so `L(q)=L0+Lq*q` H); `Q` slider position in m; `V` slider velocity in m/s (`final_v_m_per_s`); `MassKg` kg; `ThermalMassKg` kg; `ThermalInitialK`/`ThermalValidMaxK`/`ThermalTemp` K; `time_s` s; `ImaxA` A; `PterminalMaxW` W; flux Wb. |
| `RlcTxSession` / `SimulateRlc` | `T` s; `Q` C; `I` A; `L` H; `C` F; `Rcoil`/`Rload` Ohm; `VSource` V; `flux` Wb; `Qcoil/Wsrc/Qload` J; thermal sink J/K/kg. |
| `MagneticTxSession` / `SimulateMagneticMaterial` | `HApplied`/`HInt`/`M` A/m; `B`/`Polarization` T; `moment` A*m^2; `volume` m^3; `N_demag` dimensionless [0,1]; `chi` dimensionless; `weights`/`thresholds` A/m per play element; energy/dissipation J; temperature K (fixed fixture range in transaction wrapper 280..400 K; no Curie claim). |
| `ConductionTxSession` / `SimulateThermalGraph` | `T` K; `C_JPerK` J/K; `G_WPerK` W/K; `U` J; `time_s`/`duration_s` s; explicit cell `mass_kg` kg, `volume_m3` m^3, conductivity W/(m*K), area m^2, length m, flux W/m^2, contact m^2*K/W. |
| Units not used in Gate C | No world-space transform/rotation state in facade sessions; slider/loop/cell coordinates are generalized/lumped scalars; no implicit cm/mm conversion inside SPF. |

## Coordinate frames and ownership

- **SPF standalone facade:** no world/body coordinate frame is stored or converted. `CoupledE2Session.Q` is a 1D translational generalized coordinate in meters along the caller's declared axis; `V` is its scalar velocity m/s; force is the scalar generalized force from `0.5*I^2*Lq` N. The caller/UE adapter owns the mapping from this generalized coordinate to a body/scene frame and axis orientation and must make the mapping explicit and documented.
- **Thermal graph:** cell indices and edges identify control volumes; no spatial vertex coordinates are stored in `ConductionTxSession`; spatial layout is caller/domain metadata.
- **Magnetic model:** scalar/collinear direction chosen by caller; no vector rotation/magnetization frame in the transaction; direction/frame mapping is adapter-owned and must refuse unsupported vector state transfer.
- **Matter separation/representation policy:** `Core/include/spf/RepresentationMapping.h` is a standalone policy prototype with its own documented cm/translation fixtures; it is not the UE runtime adapter and does not mutate physical state.

## UE/Unreal/Chaos conversion boundary (proposed, unverified in Gate C)

UE/Chaos normally uses centimeter-based coordinates and mass*cm^2 inertia units. The future isolated adapter must convert explicitly at its boundary and verify against a UE oracle:

| Physical quantity | SPF SI | UE/Chaos cm-based numeric conversion | Notes |
|---|---|---|---|
| Length / position / slider q | m | `cm = m * 100` | Explicit per-coordinate; no implicit conversion in SPF |
| Velocity | m/s | `cm/s = (m/s) * 100` | `final_v_m_per_s` -> cm/s |
| Acceleration | m/s^2 | `cm/s^2 = (m/s^2) * 100` | |
| Mass | kg | same numeric kg | Do not rescale mass to absorb geometry errors |
| Force | N = kg*m/s^2 | `kg*cm/s^2 numeric = N * 100` | 1 N = 100 kg*cm/s^2 |
| Torque / moment | N*m = kg*m^2/s^2 | `kg*cm^2/s^2 numeric = N*m * 10000` | |
| Inertia tensor | kg*m^2 | `kg*cm^2 numeric = value * 10000` | Tensor frame/principal axes must be verified separately (below) |
| Energy / work / heat | J = kg*m^2/s^2 | `kg*cm^2/s^2 numeric = J * 10000` | Ledger remains SI in SPF |
| Power | W = kg*m^2/s^3 | `kg*cm^2/s^3 numeric = W * 10000` | |
| Temperature | K | same numeric K | No Fahrenheit/Celsius implicit conversion |
| Angle | rad (where applicable) | explicit adapter mapping/verification | Do not assume rad/degree conventions; document per API |
| Electrical quantities | A, V, Ohm, C, Wb, H, F | no native UE unit; adapter maps to explicit SPF SI boundary | No implicit UE electrical conversion claimed |

- `UE_SPEEDUP=NOT_MEASURED`; RTX 3060 Laptop 6GB / i5 10th gen / 32GB is target context only, never a measured UE FPS guarantee.
- No UE/UBT/editor/GPU-heavy run or live Game integration was performed in Gate C; any UE adapter stage requires an explicit owner slot and isolated project (do not attach to original Game worktree).
- **Chaos inertia contract:** `CHAOS_INERTIA_MISMATCH_SOLVED=NOT_CLAIMED_DOCUMENTED_CONTRACT_ONLY`. Historical UE R1 evidence (`Evidence/spf-ue-runtime-validation-1-runtime.json`) recorded that exact full inertia tensor handoff via public Chaos setter was unavailable and measured readback differed from SPF (recorded, no fitting). Required future UE oracle: set/read full 3x3 inertia tensor, mass, COM, principal-axis orientation/frame (body-local vs world), unit conversion (`kg*m^2` -> `kg*cm^2`), rotation convention, and sleep/wake state through an isolated UE test; compare against SPF tensor within declared tolerances; refuse publication on mismatch; do not fit/clamp. This is **open**, not solved by this handoff.
