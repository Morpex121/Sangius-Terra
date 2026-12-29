# Gate A — formulas, SI/UE units and SPF oracle comparison

Classification: **OFFLINE_MODEL_ONLY** + committed-source audit. No production code changed;
production SPH stepping remains OFF. Reproduce:
`python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_a_audit.py --out Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence/gate-a-audit.json`
(exit 0; 10 offline checks, 10 pass; raw JSON `evidence/gate-a-audit.json`).

## 1. Recheck of SPH-PRESSURE-SI-1 (previously reported BLOCKED 38ceba62)

- `38ceba62` is an ancestor of base HEAD `9058f15d`; `git diff 38ceba62 HEAD` over all seven SPH
  source files is empty (only later terrain/docs/visual changes exist). `SPH-PRESSURE-SI-1` in
  `water-gates.json` is still `blocked`; `SPH-PRESSURE-SI-1.md` remains the latest SPH evidence
  (75/79 run-20261215-173338; repeat 13/13 run-20261215-173818; known-red REST 3 tests).
- The former D2 defect (pressure acceleration ratio `9.99999914963e-9` to SI) is **fixed at HEAD**:
  `WaterSphCore.cpp:321-323` defines `M5ToCm5 = 100^5`; pressure pair coefficient is
  `(P_i+P_j)/(rho_i*rho_j)*100^5`. Offline float32 mirror gives `actualMS2=8.517316335498617` vs
  independent SI oracle `8.5173163093` (relative `3.07e-9`, threshold `1e-6`); this matches the
  documented production actual `8.5173163355 m/s^2` at `67abae18`. The historical `1e-8` ratio is
  **not present**. Mixed-radius pair `r=2/8 cm, d=3 cm` gives `a0=1.3214950326`, `a1=0.0206483599
  m/s^2` vs SI oracle `1.3214949308`, `0.0206483583` (relative `7.7e-8`), momentum/force consistent.
- No new UE re-run: **LEASE_BLOCKED** (foreign cl/MSBuild/dotnet active, no exclusive slot). The
  historical run is evidence at a byte-identical SPH code state, not a fresh run.

## 2. Dimensional chain (current source)

| Stage | Source | Formula / units |
|---|---|---|
| support | `WaterSphCore.h:34,89; .cpp:264,270` | `H_i=2*r_i` cm (Poly6 support radius); `m=rho0*dx^3*1e-6` kg, `r=dx` cm (`:235-243`) |
| density | `.cpp:264-277` | `rho_i = m_i W(0,H_i)+sum_{j!=i} m_j W(r_ij,H_j)`; `W` cm^-3, `m` kg, `rho_cm3`; `Density = rho_cm3*1e6` kg/m^3 |
| EOS | `.cpp:245-250` | Tait `P = B*((rho/rho0)^gamma-1)`, B=2000 Pa, gamma=7, rho0=1000 kg/m^3 |
| gradient | `.cpp:16-31` | W `315/(64*pi*H^9)(H^2-r^2)^3` cm^-3; grad `-945/(32*pi*H^9)(H^2-r^2)^2*diff` cm^-4; 3D integral = 1 (quadrature `0.9999999454`) |
| pressure force | `.cpp:319-338` | `P/rho^2` has m^5/(kg*s^2); multiply `100^5` -> cm^5/(kg*s^2); `m_i*m_j*...*grad / m` -> cm/s^2; `*0.01` = m/s^2 |
| viscosity | `.cpp:345-366` | `Damp = mu*10*W*Rel`, `accel += Damp/m`: tuned lump, not physical Laplacian; unit-converted empirically |
| merge/split | `.cpp:386-484` | additive reference volume `V=M/(rho*1e-6)` cm^3, `r=V^(1/3)`, mass/impulse conserved; kinetic-only energy ledger, potential term omitted in EAfter |
| CFL | `.cpp:211-233` | `c0=100*sqrt(B*gamma/rho0)=374.1657 cm/s`, `c=c0*(rho/rho0)^3`, `N=ceil(dt/min(0.4H/c,0.4H/v,0.125H^2/nu))` with **HMax**, N chosen once from pre-step state |
| energy | `.cpp:378-379` | `E=0.5*m*|v|^2*1e-4 + m*g*max(z,0)*1e-4` J; potential truncated at world z=0 |
| sleep residual | `.cpp:629-645` | K<=1e-6 J, |P|<=1e-4 kg*m/s, |L|<=1e-4 kg*m^2/s per cell; lifetime bound *PeakSleepCells (approximation, not dissipation proof) |

Additional offline checks: Poly6 gradient vs central FD relative error `<1e-5`; uniform 3x3x3
lattice center density offset `0.009775085` (SPF double control `0.0097751669`; float32 mirror
difference); merge of two dx=2cm grains gives V=`16.00000076` cm^3, rho=`1000` (AM-01 additive
volume; historical overlap V=5.528/rho=2894 no longer in code).

## 3. Comparison with exact SPF version / reference oracle

SPF repo pin `d737d47a310926d629fcc4bb116c65addcd1e052` (committed blobs only; dirty EM working
tree ignored). Pinned blob SHA-256 recorded in `evidence/gate-a-audit.json -> spf_pin`.
Relevant SPF gates: `SPF-SPH-PRESSURE-ENERGY-REFERENCE-1` (`9d61d19`),
`SPF-SPH-MIXED-RESOLUTION-1` (`09c25ba`), `SPF-SPH-UNIFORM-PATCH-POLICY-1` (`b5b0c35`).

- **Game law == SPF R0 legacy/common-H**: `rho_i=m_i W(0,H_i)+sum m_j W(r_ij,H_j)`,
  `F_i=-sum m_i m_j ((P_i+P_j)/(rho_i rho_j)) grad W(r_ij, max(H_i,H_j))`. SPF proves R0 is **not**
  the exact gradient of the discrete barotropic energy `U=sum m_i u(rho_i)` when densities vary:
  documented legacy FD mismatch `0.2676` and free-expansion energy error `1.332e-3 J` at dt finest;
  SPF candidate C1 (symmetric pair support) has FD `1.42e-8`, energy error `1.157e-6 J`, exact
  power identity. Offline check on a two-particle mixed-radius state: Game-law instantaneous
  power defect `-171.4 W` vs SPF C1 `0.0 W` (exact within double rounding). **Formulation choice
  is owner decision `SPH-PRESSURE-ENERGY-1`; not changed here.**
- **SPF C1 is not accepted either**: mixed-interface density max `0.5128 rho0`, pressure
  `17.137 B`, spurious interface acceleration `~218 m/s^2`, evolution speed `0.0602 m/s` ->
  `CANDIDATE_ACCEPTANCE=NONE_ACCEPTED`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`.
  Safe reference policy C2 (`SPF-SPH-UNIFORM-PATCH-POLICY-1`): uniform-resolution interacting
  patch only; overlapping different-H pair refuses `MIXED_RESOLUTION_UNSUPPORTED` before any
  physics; split/merge M/P/L exact (<=1e-12) but pressure/energy jump reported
  (`delta_U~-0.171755 J`, jump `+20.591 Pa`, compensation=0), `safe_for_automatic_adaptation=false`.
- **SPF committed tests re-executed in isolated archive** (temp export of SPF HEAD, no SPF writes):
  `Tests.test_sph_pressure_energy.SphPressureEnergy*`, `Tests.test_sph_mixed_resolution`,
  `Tests.test_sph_uniform_patch_policy`: **Ran 24 tests, OK, exit 0** (`evidence/spf-pin-tests.log`).
  The extra `IntegrationAuditTests` requires compiled `Core/bin/spf-core.exe` (not built; not part
  of SPH math gates) and was excluded; documented, not hidden.
- **SPF preserves same blockers**: `SPH-PRESSURE-SI-1 BLOCKED`, `SPH-PRESSURE-ENERGY-1 OPEN`,
  `SPH-CFL-INSUFFICIENT OPEN`, `SPH-RESOLUTION-CONSISTENCY-1 OPEN`, `SPH-SLEEP-CRITERION KNOWN_RED`,
  `AM-03B BLOCKED`, production integration not started/off. Local PASS is not independent acceptance.

## 4. Error separation (model vs discretization vs integrator vs implementation)

- **Implementation bug fixed earlier, re-verified**: D2 unit scale (A-01) — fixed at HEAD and
  mirrored; AM-01 additive merge volume (re-verified by check).
- **Model / formulation (owner decision)**: R0 common-H pair force vs variational C1; Tait EOS is
  barotropic approximation; viscosity tuned lump; no thermal bridge between mechanical dissipation
  and enthalpy except ledger accounting. Cannot be "fixed" in preflight.
- **Discretization**: mixed-resolution density/pressure jump; free-surface support deficit
  (negative pressure reported unclamped); merge/split discrete energy jump (`Uc` +0.021/+0.068 J in
  SPH-SI-1); boundary position correction and restitution are reduced-model approximations.
- **Integrator / step control**: symplectic-unaware explicit Euler `v` then `x`, N fixed from
  initial state, CFL uses HMax instead of minimal support (mixed grid can be under-resolved by
  HMax/HMin; SPF documents ratios up to 6.207 acoustic / 1.313 convective / 2.065 acceleration);
  explicit viscosity stability not proven; REST non-termination after D2 fix (known-red tests).
- **Open implementation/contract gaps**: energy observable truncates potential at z=0; boundary
  and hydrostatic contact not proven; coupling/persistence/identity gaps are mapped in Gate D.

## 5. Status

Gate A deliverable: **complete offline audit, 10/10 scoped checks, SPF pin comparison executed.**
Fresh UE verification: **NOT_RUN / LEASE_BLOCKED**. Physics acceptance: not claimed; blockers
unchanged (`SPH-PRESSURE-SI-1 BLOCKED`, production stepping OFF).
