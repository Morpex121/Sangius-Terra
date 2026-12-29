# SPH-ADAPTIVE-WORLD-WATER-RD-1 — frozen SPEC (before experiments)

Status: **FROZEN_SPEC_V1** (written before any experiment code was executed).
Base: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1`
Branch: `terralab/sph-adaptive-world-water-rd-1`.

This file is the contract for every experiment in this package. Any change after the
first experimental run is appended to `SPEC-CHANGES.md`; previous FAIL/values are kept.

## 0. Scope, isolation, statuses

- CPU-only Python/NumPy prototype and independent oracles; no UE, UBT, editor, RHI, GPU,
  lease, production/config/asset edits, merge or push.
- Production SPH stepping remains OFF. This package proposes adapters only.
- `SPF-AM-UNIFIED-MATTER-CORE-1` is a foreign locked worktree and is never touched; the
  current FCore contract is used as-is and every new bridge is labelled `PROPOSED_ADAPTER`.
- Status vocabulary: `PASS_SCOPED`, `PARTIAL`, `FAIL`, `BLOCKED`, `NOT_RUN`,
  `REVIEW_PENDING`. Local PASS is not owner acceptance and not independent review.
- Units: oracles/prototype use SI (m, s, kg, Pa, J, K). The existing-law SPH mirror keeps
  cm internally exactly like `WaterSphCore.*` and converts observables to SI.
- No hidden full-copy particle storage in adaptive states; test-only shadow microstates
  are never part of a persisted/adaptive state and are explicitly marked `SHADOW_TEST`.
- GPU/RHI = `NOT_RUN`; no FPS claim.

## 1. Frozen source pins and properties

- Source pins (git blob hashes recorded in `manifest.json`): `WaterSphCore.{h,cpp}`,
  `WaterSphNeighbors.h`, `WaterSphCoarsen.cpp`, `WaterIceMotion.cpp`,
  `RuneShallowWaterSubsystem.{h,cpp}`, `StTerrainLakePatch.{h,cpp}`,
  `StTerrainLakeVolume.{h,cpp}`, `StTerrainWaterBridge.{h,cpp}`,
  `World/SimLoadGovernor.{h,cpp}`.
- Water properties: `Game/docs/data/materials.csv` (UTF-8, header row 1), record
  `id=Water` at line **3400** (logical row 3399), column values frozen in
  `catalog.py`: `density=1000 kg/m3`, `t_melt=273 K`, `t_boil=373 K`,
  `cp_solid=2217`, `cp_liquid=4217`, `cp_gas=2067`, `latent_fusion=350016 J/kg`,
  `latent_vaporization=2350080 J/kg`, `kth=0.6`.
  `MakeWaterProfile()` drift is documented, not silently used: this prototype reads the
  CSV row and fails closed if it is missing.
- Ice density for phase volume accounting is taken from a companion catalog row
  `GlacierIce` (density 917 kg/m3, line recorded in evidence), explicitly labelled
  `CATALOG_COMPANION_ICE`; no model tuning to game numbers.

## 2. Frozen model descriptions

### 2.1 Existing-law SPH mirror (`sph.py`)

Mirrors `WaterSphCore.cpp`: Poly6 W/grad, density `rho_i=m_i W(0,H_i)+sum_j m_j W(r_ij,H_j)`,
Tait `P=B((rho/rho0)^gamma-1)` with `B=2000 Pa`, `gamma=7`, `rho0=1000`,
pair pressure force `POverRho=(P_i+P_j)/(rho_i rho_j)*100^5`, pair support
`max(H_i,H_j)`, lumped viscosity `mu*10*W*(v_j-v_i)`, symplectic-Euler kick-drift,
gravity `980 cm/s^2`, box boundary position clamp + restitution `0.2` only when
normal closing speed `>= 100 cm/s` (otherwise normal speed zeroed), CFL substeps
`N=ceil(dt/min(0.4*HMax/c, 0.4*HMax/vmax, 0.125*HMax^2/nu))`,
`c=c0*(rho_max/rho0)^3`, `c0=100*sqrt(B*gamma/rho0) cm/s`.
Optional `PROPOSED_ADAPTER` flag `y_periodic` (period = lattice spacing) is used only
for the 2-D-channel vs shallow-water comparison and is marked in raw data. Default is
OFF (exact existing geometry). No clamp of rho/v is added.

### 2.2 Shallow-water candidate (`swe.py`)

1-D and 2-D depth-averaged Saint-Venant, finite volume, HLL interface flux with dry-bed
wave speeds, SSP-RK2/Euler at CFL <= 0.4, flat-bed hydrostatic reconstruction, blocked
cells as reflective walls (zero mass flux, wall pressure flux). No friction unless
explicitly tested. Conserves mass/momentum to round-off in closed basins.
Applicability: shallow, hydrostatic, depth-averaged flows; cannot resolve vertical
structure, 3-D vortices, or non-hydrostatic impacts.

### 2.3 Conservative volume reservoir (`volume.py`)

REST proxy: homogeneous liquid mass `m`, volume `V=m/rho`, area `A`, height `h=V/A`,
hydrostatic pressure `p(z)=rho*g*(h-z)` bottom `p=rho*g*h`; zero internal velocity by
activation criterion. Orifice outflow uses Torricelli `Q=Cd*A_h*sqrt(2*g*h)`
(sub-stepped RK4); inviscid dam break/waves are explicitly out of scope.
No particle copy is stored for REST.

### 2.4 Contact model (`contact.py`)

Rigid boundaries exchange impulse only with SPH particles: equal/opposite pair impulse,
body linear + angular momentum update, wall/plate impulse ledger; moving plate work is
`sum(J * V_plate)` from contact impulses only (never a scripted fluid push). Swept
normal collision is used for thin walls; a naive post-step clamp variant is kept for
the technical-limit measurement. Partition removal is synthetic wall-mask removal in
SWE (`NOT_SMS_FRACTURE`).

### 2.5 Adaptive representations (`adaptive.py`)

Zones own state exclusively (ownership table); no entity can be owned twice. Canonical
invariants: mass, volume (reference), linear momentum, COM, total enthalpy H, stable IDs.
- SPH->coarse: merge pairs conserving m, V (additive), P, COM, H; lost sub-grain KE is
  written to the dissipation ledger; kernel density/pressure are recomputed and the
  microstate difference is measured (shadow reference only in tests).
- coarse->SPH: deterministic split conserving m, V, P, COM, H; no micro-velocity is
  invented; lost microstate is declared unobservable and bounded by coarse radius.
- SPH<->SWE (1-D channel, periodic-y slab): mass/momentum/H transferred exactly per
  cell; x-COM error bounded by cell quantization `<= dx/2`; vertical momentum/KE not
  representable and recorded explicitly; no hidden copy.
- active/coarse->REST: only aggregate mass/volume/H/T/COM are stored; unload is refused
  while a zone is non-quiescent (so water is never silently lost); cold reload creates
  the same aggregate, never new water.
- activation: hysteresis thresholds frozen in `awlib/config.py` (activate on body
  speed >=50 cm/s, impact >=100 cm/s, field >=1000 J, or free-surface gradient /
  kinetic energy above `E_hi`; deactivate only below `E_lo` for N frames + cooldown;
  transition band adjacent to active zone = coarse, far = REST).

### 2.6 Phase model (`phase.py`)

Enthalpy method with catalog values: reference H=0 solid at 0 K;
`h_s(T)=cp_s*T`, `h_l(T)=cp_s*Tm+Lf+cp_l*(T-Tm)`,
`h_g(T)=cp_s*Tm+Lf+cp_l*(Tb-Tm)+Lv+cp_g*(T-Tb)`; phase from H with latent plateaus at
Tm (solid+liquid) and Tb (liquid+gas). Density: liquid from Water row, ice companion
row, gas from ideal gas `rho=p*M/(R*T)` with M=0.018015 kg/mol (explicit synthetic
steam scope). Pressure work tracked separately from enthalpy: gas piston closed-system
ledger `Q=deltaU+W`; liquid/ice phase volume work `p*deltaV` recorded; gas is NOT SPH
water. Moving phase boundary: 1-D enthalpy conduction vs independent Neumann analytic
solution on a synthetic material (explicitly not water game numbers). Ice structural
load contract is BLOCKED (SMS not ready). Runes: only implemented channels are heat,
impulse, gravity, time; resonance factor fixed at `1.0` in the adapter and marked
`PROPOSED_ADAPTER` (no R2 fitting).

### 2.7 Persistence prototype (`persistence.py`)

Mock only (proposed schema `awc.water.snapshot.v1`), not WMS native persistence; WMS
tree fragment IDs untouched. Canonical JSON + SHA-256, revision/epoch, stable volume/zone
IDs, single owner, transaction receipts idempotent by tx id (same payload => same
receipt, no reapply; different payload => reject), corrupt snapshot rejected, restore
from revision < current rejected, replay hash deterministic.

## 3. Oracles and scenario criteria (predeclared)

### B — free-surface/hydrostatic/flow

| ID | Scenario | Independent oracle / reference | PASS_SCOPED criterion |
|---|---|---|---|
| B1 | REST reservoir rest + hydrostatic | `p=rho*g*h`, exact mass/volume | pressure rel err <=1e-12, zero velocity/KE, flat surface |
| B2 | SPH resting bath | hydrostatic `p` and mass closure | mass drift <=1e-12 rel; interior pressure error reported; PASS only if vmax<1 cm/s and interior pressure err<=10% |
| B3 | SWE dam break dry bed | Ritter analytic in domain `-c0 t<=x<=2c0 t` + independent Lax-Friedrichs reference | finest-grid profile/front error <=5% vs Ritter, mass closure <=1e-12 |
| B4 | SPH dam break dry bed (periodic-y adapter) | SWE/Ritter front & shape | front timing error <=25%, mass closure <=1e-12, no leak; report energy defect |
| B5 | Orifice / tank drain | Torricelli analytic tank ODE | height/mass error <=0.5%, mass ledger exact <=1e-12 |
| B6 | Obstacle / partition gap (2-D SWE) | no-obstacle reference | no blocked-cell penetration, mass <=1e-12, meaningful flow delay |
| B7 | Dry bed robustness | positivity/conservation | min h>=0 (no mask), mass closure <=1e-12 |
| B8 | Gravity change | hydrostatic `rho*g_new*h` | uniform lake stays at rest <=1e-12 max speed for g=9.81,3.71,1.62 |
| B9 | Energy/external work | closed-system energy budget | SWE total energy non-increasing; orifice work/flux balance <=2%; SPH external work 0 and defect reported |
| B10 | dt and resolution sweep | 3 dt, 3 resolutions | report error/order; SWE convergence monotone; SPH stability classified |
| B11 | Viscosity/numerical dissipation | analytic viscous decay / KE budget | SPH KE decays monotone with mu; numerical dissipation measured at mu=0 |

### C — two-way contact

| ID | Scenario | Criterion |
|---|---|---|
| C1 | fixed wall | no mass leak; particle momentum change + wall impulse <=1e-9 |
| C2 | moving plate | impulse pairing <=1e-9; contact work vs mechanical-energy+contact-dissipation <=1e-6 |
| C3 | static Archimedes | pressure integral on submerged body = rho*g*V_sub rel <=1e-12 (volume proxy) |
| C4 | floating/submerged rigid body | dynamic reaction / torque closure <=1e-8, buoyancy sign/magnitude reported; PASS only if momentum/torque exact and buoyant state observed |
| C5 | synthetic partition removal | mass/momentum closure <=1e-9; labelled NOT_SMS_FRACTURE |
| C6 | thin wall / high speed | swept collision no tunnel through tested speeds; naive-clamp tunneling limit measured; no artificial cap |

### D — adaptation

| ID | Scenario | Criterion |
|---|---|---|
| D1 | 50 refine/coarsen cycles | mass/V/H/P/COM drift <=1e-12/1e-9 relative/abs; dissipation ledger exact; microstate error within declared bounds |
| D2 | boundary flux both ways | signed transfer ledger closes mass <=1e-12; positive transfer observed in both directions |
| D3 | wave + reflection | adaptive vs uniform SWE mass <=1e-12, surface L1 error reported/bounded |
| D4 | moving object activation | below threshold no wake; above wakes with hysteresis; no mass change |
| D5 | adjacent zones | exclusive ownership; coarse transition band; mass closure |
| D6 | unload/reload | refusal when active; quiescent unload exact mass/H/volume <=1e-12; no new water; COM error <= bound |
| D7 | RAM/bytes/CPU | actual peak RAM (tracemalloc), serialized bytes active vs rest, p50/p95 CPU; no hidden particle copy; worst-case/p95 neighbor count |
| D8 | active SPH<->SWE transfer | mass/P/H <=1e-9; x-COM <=dx/2; lost vertical DOF recorded; no hidden copy |

### E — phases and runes

| ID | Scenario | Criterion |
|---|---|---|
| E1 | freeze/thaw moving mass | P and KE preserved <=1e-9; latent ledger ±m*Lf exact <=1e-9; H cycle residual <=1e-9 |
| E2 | mixed phase / local freeze | T pinned on plateau, quality in [0,1], mass closure <=1e-12 |
| E3 | boiling/condensation | latent Lv exact, H/phase return closure <=1e-9; pressure work ledger |
| E4 | gas admissible model | piston isothermal + adiabatic work vs analytic <=1e-6; scope limited, NOT SPH |
| E5 | moving ice boundary | 1-D enthalpy front vs Neumann analytic: calibration case and holdout (different Ste/time); front error <=3 dx |
| E6 | rune channels AB/BA | order difference <=1e-12; sequential casts additive <=1e-12; latent not double-counted <=1e-9 |
| E7 | ice load contract | BLOCKED until SMS contract exists (not a failure of independent gates) |

### F — WGS/WMS/ARS

| ID | Scenario | Criterion |
|---|---|---|
| F1 | save/load + replay | deterministic state hash equal; aggregate exact |
| F2 | corrupted snapshot | rejected (checksum/schema) |
| F3 | repeated tx | idempotent same receipt, revision unchanged; conflicting tx rejected |
| F4 | stale revision restore | rejected |
| F5 | double ownership | rejected; no entity owned twice |
| F6 | WGS water shape | BLOCKED (unratified candidate described, not assumed) |
| F7 | native persistence | NOT_RUN / BLOCKED (mock is not WMS native) |

### G — mutations and evidence

Predeclared mutations (real prototype code toggles, never production):
M1 asymmetric pressure force (drop reaction) -> test must detect momentum defect;
M2 boundary leak (allow outside/remove mass) -> leak test detects;
M3 wrong latent heat (use 334000 or wrong sign) -> phase ledger detects;
M4 lost momentum at coarsen -> coarsen invariant detects;
M5 double owner -> ownership test detects;
M6 wrong dt (double step dt) -> oracle convergence/timing test detects;
M7 restore old revision -> stale-restore test detects;
M8 hidden full copy / serialized bytes inflation -> RAM/bytes test detects;
M9 no-op mutation (baseline) -> suite must stay PASS (mutation harness sanity).

Each scenario runs three repeats where stochastic/timing; deterministic physics checked
for bitwise repeatability. Tests must not hardcode PASS; verdicts come from oracle error
and thresholds. `BENCHMARKS.csv` contains scaling for >=3 N with identical physics,
wall p50/p95, peak RAM, serialized bytes, neighbors, errors.

## 4. Calibration / holdout

- No physics constant is fitted to game numbers. The only numerical calibration is the
  Stefan front solver grid/method choice evaluated for one Ste value; holdout uses a
  different Ste and time window and is not used to tune the solver.
- B dt/resolution holdout uses fixed grids `1/4`, `1/8`, `1/16` of domain (declared
  before running) after method implementation.
- Thresholds above are frozen before running; any later change goes to `SPEC-CHANGES.md`
  with old result preserved.

## 5. Integration sequence and rollback (proposed, not executed)

1. Isolated basin (REST + volume + oracle) — default OFF; rollback: delete docs dir.
2. Two-way rigid contact behind default-OFF flag; rollback flag+adapter.
3. Phase boundary with CSV property authority + latent ledger; rollback flag.
4. Adaptive flow with exclusive ownership and serialized invariants; rollback flag.
5. WGS/WMS provider after owner contract + native persistence; rollback never rolls
   WMS state over newer revision/tombstone.
