# ADAPTIVE-WATER-CONTRACT-CANDIDATE — proposed water representation/ownership contract

Status: **CANDIDATE / PROPOSED_ADAPTER — NOT RATIFIED, NOT PRODUCTION INTEGRATION**.
Mock/persistence prototype only; native WMS persistence is `NOT_RUN/BLOCKED`.
No WMS files, WMS tree fragment IDs, WGS files, ARS files, SAR files or production
source were modified. `SPF-AM-UNIFIED-MATTER-CORE-1` is not touched; FCore contract is
used as-is.

## 1. Roles and non-claims

- **WGS**: owns world geometry/water shape. Water shape is **NOT ratified**:
  current code only maps chunk water descriptors (`StTerrainWaterBridge::
  BuildWaterBodies`) to one hydrostatic REST volume (largest body applied, skipped
  counted). Candidate below is a proposal; blocker `WGS-WATER-SHAPE-UNRATIFIED`.
- **WMS**: durable storage authority, currently **copper-only v1**. No water provider
  exists; this prototype's snapshot schema is a mock schema
  (`awc.water.snapshot.v1`), not WMS native persistence. Do not expand copper scope
  silently; do not alter WMS tree fragment IDs.
- **ARS**: render/visual layer only; mutated/tombstoned state is rejected there; ARS
  never computes or changes physics/mass/ownership.
- **SAR**: observe-only telemetry/budget proposals; current scope is MEMORY/MB only;
  no actuator grant; the prototype emits measured bytes/RAM as a proposal shape only
  and never writes FCore caps/CFL/REST thresholds or deletes matter.
- **SMS**: structural/load authority; ice load/contact contract is **BLOCKED**;
  phase enum change is not structural ice and no SMS fracture PASS is claimed.

## 2. Stable identity (candidate)

```text
volume_id        # stable, opaque, never an array index/pointer (e.g. "vol-water-1")
body_id          # stable lake/river/stream body identity (WGS side)
zone_id          # spatial ownership zone inside a body, stable across reload
parcel_id        # stable lineage id for active/coarse parcels; retired ids are tombstoned
revision         # monotonically increasing integer per volume/body
epoch            # ownership/lease generation; stale epoch is rejected
boundary_rev     # revision of geometry/boundary shape used for collision/containment
material_ref     # catalog row id (e.g. "Water") + schema revision, not a copy
```

Rules: an entity is owned by exactly one representation at any revision; transfers
are transactions (same `tx_id` + same canonical payload is idempotent, same `tx_id`
different payload is rejected, wrong expected owner is rejected); restoring an older
revision is rejected (`STALE_REVISION`); a cold restore never resurrects retired IDs
or creates water from nothing.

## 3. State per representation

Canonical invariants carried across every representation: `mass_kg`, `volume_m3`
(reference cell volume), linear `momentum`, `COM`, total enthalpy `H`, temperature/T,
phase, stable IDs, `revision/epoch`. Units SI in the candidate; production adapter
converts to cm/Pa/J/K.

| Representation | Stored state | Explicitly NOT stored / lost DOF |
|---|---|---|
| `REST` (volume proxy) | aggregate mass/volume/H/T/COM, bounds, hydrostatic surface | no particles, no velocity field (activation requires quiescence; residual KE below threshold is ledgered as thermalized), no microstate |
| `ACTIVE_SPH` | particles: pos, vel, mass, reference volume, h_spec, id | no hidden copy; particle radii from cell volume; surface tension/heat conduction not modeled |
| `COARSE_SPH` | merged particles (same fields, larger reference volume) | lost sub-grain velocity variance is the measured KE dissipation ledger; micro positions/densities not reconstructed |
| `SWE` (1-D shallow water, candidate) | cell h, q, dx, width, h_spec | vertical structure, vertical momentum/KE, 3-D vortices; hydrostatic/shallow assumption only |
| `ICE` (phase) | mass/H/T/COM/P; structural load contract missing | no strength/fracture/load transfer until SMS contract; motion is not physical ice pack |
| `GAS` (phase, limited) | 0-D mass/H/T/P or ideal-gas piston scope | explicitly not SPH liquid water; no spatial gas transport |

## 4. Transfers (proposed adapter; all invariants checked)

1. **SPH -> coarse (merge pairs):** `m=ma+mb`, `V=Va+Vb`, `P=pa+pb`,
   `COM=(ma ra+mb rb)/m`, `H` mass-weighted; `ΔKE=KE_before-KE_after >=0` written to
   dissipation ledger; survives id `a`, retires `b`.
2. **Coarse -> SPH (split):** two equal children, `m/2`, `V/2`, same velocity, same
   `h_spec`; deterministic symmetric offsets preserve COM; no invented micro-velocity.
   Microstate is not reconstructible: position error bounded by cell scale; velocity
   variance lost is declared unobservable (test-only shadow reference measures it).
3. **SPH <-> SWE:** per x-cell mass and x-momentum exact, H exact; x-COM quantization
   `<= dx/2`; vertical momentum/KE explicitly recorded as lost DOF; no hidden particle
   copy in SWE state.
4. **Active/coarse -> REST:** refused while non-quiescent (`vmax > REST_SPEED`), so
   water is not silently lost; when quiescent only aggregate fields are stored;
   residual KE below threshold is ledgered; reload reconstructs coarse cells centered
   on stored COM -> mass/volume/H/COM exact, microstate synthetic.
5. **Phase transfers:** freeze/thaw preserves momentum/KE and writes latent
   `±m·Lf` (`Lf=350016 J/kg`, catalog Water line 3400) to ledger; gas/liquid
   boiling/condensation uses catalog `Lv=2350080 J/kg` with 0-D gas scope; pressure
   work `p·ΔV` tracked separately; H cycle closure asserted.
6. **Activation rule (hysteresis):** wake triggers are existing FCore thresholds
   (body speed `>=50 cm/s`, impact `>=100 cm/s`, field `>=1000 J`) OR free-surface
   gradient `>=0.05` OR KE `>=1e-3 J`; stay active while gradient `>=0.01` or
   KE `>=1e-5 J`; deactivate only after `5` consecutive below-threshold frames and
   cooldown `10` frames. Active zone's neighbours enter a `coarse` transition band;
   far quiescent zone is `REST`. A resting floating body, camera, presence or
   micro-oscillation never wakes.

## 5. Boundary revision, rigid-body links, transactions

- `boundary_rev` increments on any change to containment/free-surface shape; active
  zones using stale boundary are refused or rebuilt; no particle move against an old
  shape is silently accepted.
- Rigid bodies: candidate stores `rigid_link_id`, body mass/inertia, contact surfaces
  with version; two-way contact impulses are pairwise and work is contact-work only
  (no scripted fluid push). Contact ledger: fluid impulse = -body impulse,
  torque/angular momentum closure, moving-boundary work = contact work; thin-wall
  swept collision is required for high speed (naive post-step clamp tunnels measured).
- Partition removal is a synthetic wall-mask event labelled `NOT_SMS_FRACTURE`; it is
  not a claim about SMS fracture.
- Cold restore/replay: canonical JSON + SHA-256, revision/epoch, idempotent tx receipt,
  corrupt snapshot rejection (bit flip/truncation), duplicate-particle owner
  rejection, replay hash equality. Mock schema `awc.water.snapshot.v1` is a candidate
  for WMS provider extension, not native WMS.

## 6. WGS water-shape candidate (BLOCKED pending ratification)

Candidate `awc.water.shape.v1`: per body `body_id`, geometry reference (terrain chunk
ids + descriptor grid + free-surface reference + terrain height revision), catalog
material ref, `mass/H/p`, `boundary_rev`, active/rest representations, rigid-body
links, `revision/epoch`, stable zone partition. It must be ratified by WGS owner
before any WMS provider or production use; current code is descriptor-only and
`BuildWaterBodies` applies only one REST body in the core (other bodies skipped and
counted) — this is a documented limitation, not a ratified multi-body contract.

## 7. Integration sequence (proposed; not executed) and rollback

| Step | Entry criteria | Rollback |
|---|---|---|
| 0. Owner SPH model/CFL/REST decision (preflight OPT-M2/OPT-F1/CFL + property source authority) | owner decision; fresh UE slot; independent review | delete this docs dir; production unchanged |
| 1. Isolated basin: REST volume + hydrostatic/orifice oracle behind default-OFF flag | B1/B5 PASS_SCOPED re-run in UE; no production stepping | flag off/atomic revert |
| 2. Two-way rigid contact behind default-OFF adapter | C1–C6 offline + UE slot + thin-wall swept policy | flag off/atomic revert |
| 3. Phase boundary: CSV catalog authority (fix `MakeWaterProfile` drift), latent ledger, load contract from SMS or keep ice structural BLOCKED | E1–E6 + owner property decision + SMS contract | flag off; never drop ledger mass |
| 4. Adaptive flow: exclusive ownership, saved invariants, no hidden copy, activation hysteresis | D1–D8, RAM/bytes budget accepted; WMS provider contract | flag off; restore snapshot only to newer revision |
| 5. WGS/WMS: ratified water shape + native provider + cold restore/replay | WGS/WMS owner contracts; independent review | never roll WMS durable state back over newer revision/tombstone |

Statuses at this package: offline `PASS_SCOPED` for prototype/oracles where stated in
`evidence/`; `FAIL` for existing-law SPH B2/B4; `BLOCKED` E7/F6; `NOT_RUN` F7/GPU-RHI;
independent review `REVIEW_PENDING`. No production integration or owner acceptance is
claimed.
