# TOPOLOGY_CONTRACT — Gate D (transaction, identity, ledger, geometry policy)

Status: **PROPOSED contract**, validated on CPU by F04/F05/F10/F11 and by static-only
C++ (`src/cpp/MatterSeparationTopology.*`, `MatterSeparationTypes.h`, BUILD=NOT_RUN).
Production code unchanged. See `raw/F04.json`, `raw/F05.json`, `raw/F10.json`.

## 1. Scope and explicit unsupported-geometry policy

Supported in the demonstrated scope:
- strictly closed, outward-oriented, **convex polyhedra** (F04: cube, regular
  tetrahedron, disjoint union as compound of convex parts, sequential cuts);
- zero kerf for physics-capability contract; kerf is a separate gameplay/spoil
  accounting channel (baseline SLICE), never silently folded into physical volume;
- closedness definition: every **directed** edge appears exactly once and its reverse
  (b,a) appears exactly once (oriented check; not only unoriented `IsWatertight`).

Unsupported and **fail-closed** (returns typed failure, outputs untouched):
open shells, non-manifold input, inconsistent winding, self-intersections, non-convex
polyhedra, degenerate/zero-volume solids, plane not splitting both sides beyond epsilon,
plane tangent at vertex/edge, plane coplanar with a face, capacity overflow, non-finite
coordinates. No silent repair, no "closest plane" fallback. In R3, arbitrary baked
non-convex/static meshes and open props remain refused (see audit §4.6); a future
backend (e.g., Apache-2.0 Manifold) would sit behind this same contract and still must
satisfy validation/ledger/refusal rules; it is NOT adopted here.

## 2. Units and DTO (SI, double)

SI only in the contract: m, kg, s, K, J, Pa, N, kg·m²/s, kg·m², J/K/kg·K. UE/Chaos cm
units are converted at the adapter boundary (`UEMetersPerCentimeter`, impulse ×0.01 or
N·s ×100 per CANON §4); no mixed cm/SI ledger. Proposed DTOs:
`FMatterMaterialId`, `FMatterMechanicalState`, `FStableId{Parent,Generation,Ordinal}`,
`FLedger` (`MassKg`, `MomentumKgMS`, `AngularMomentumKgM2S`, `EnthalpyJ`,
`FractureJ`, `ThermalJ`, `LossJ`, `ExternalJ`, `ResidualJ`).

## 3. Topology transaction

```
snapshot (parent geometry + state + ledger + hash, generation)
  -> plan (geometry split candidates; child states; predicted ledger)
  -> validate (closed/oriented, convexity, positive volume, mass/COM/p/L/H/composition/
               inertia/work residuals within tolerances; event id not duplicate; gen ok)
  -> commit (atomic: retire parent, publish children with stable IDs/lineage,
             emit single topology-change event)
  -> rollback on any validation/commit failure (parent snapshot untouched, no orphan
     child visible, no partial persistence)
```

- **Never destroy parent state before commit** (F10 crash fixtures: 4 crash points
  `pre_snapshot/post_plan/mid_write/pre_rename` reload last committed hash; rollback
  restores exact previous hash; F04 injected validation failure preserves snapshot).
- **Stable IDs**: child id derived deterministically from parent stable id + child
  generation (`parent.g{gen+1}.c{i}` or s{ordinal}); parent lineage recorded; retired
  parent remains as tombstone/lineage record; no dangling references
  (validated `validate_global` in F10; C++ `MrCommitSplit`).
- **Event dedup**: unique event id; duplicate application is idempotent no-op with
  unchanged final hash (F10 duplicate test; F11 duplicate contact proposal); separate
  from generation check (stale generation rejected, not treated as duplicate).
- **Generation**: monotonic; stale/out-of-order generation rejected with no mutation;
  F10 commutes independent allowed event orders (4 orders -> identical canonical hash);
  allowed order permutations must commute by state equality, not by log order.

## 4. State ledger and tolerances (frozen in SPEC V1; measured F05)

For a rigid parent split into children (exact convex polyhedron integrals):

| Channel | Contract tolerance (F05) | Measured F05 | Notes |
|---|---|---|---|
| mass sum | rel ≤ 1e-12 | 1.82e-16 | exact `rho*V` per child |
| linear momentum | abs ≤ 1e-9 kg·m/s | 1.02e-12 | child `v = v_parent + ω × r` |
| angular momentum (about declared origin) | abs ≤ 1e-9 kg·m²/s | 1.21e-13 | rigid field `v + ω×r`, inherited ω; conservation analytic |
| enthalpy | rel ≤ 1e-12 | 1.77e-16 | `H=m·cp·T`; phase/latent carried via state, not re-derived |
| composition | abs ≤ 1e-12 kg | 4.55e-13 | mass-fraction × mass |
| inertia (parallel-axis reconstruction about parent COM) | rel ≤ 1e-10 | 2.73e-16 | exact second-moment integral |
| external work / energy channels | rel ≤ 1e-9 | 1.38e-16 | rigid split conserves KE; `E_res` reported; no implicit loss |
| frame invariance (rotation + boost) | residuals ≤ 1e-11 (rel scale) | 0 | same split in transformed frame |
| bad transfer control | rejected | `MassMismatch`/`AngularMismatch` | 1% mass drop / flipped ω sign |

Channels are explicit (`FractureJ`, `ThermalJ`, `LossJ`, `ExternalJ`, `ConstraintJ`,
`ResidualJ`). Report residuals, **never** hide them; fail when residual exceeds the
declared contract. If a model cannot conserve a moment under a given approximation
(e.g., phase-field coarse projection, non-rigid child deformation), it must say which
channel carries the residual and refuse if above contract — no promise of exact
conservation for arbitrary approximations. Work of external fields and change in
surface/elastic energy must be recorded as channels; our F05 split has no elastic
strain energy (rigid bodies), so `E_res` is ~1e-12 J float noise; a deformable split
must add elastic energy release to the ledger.

## 5. Physical break vs geometry update vs visual

- Physical break creates/retires physical bodies and records ledger; mesh cut alone is
  NOT evidence of physical validity. The geometry service may return candidate meshes,
  caps, normals, UV/material-slot assignment, collision proxies; they are accepted only
  after plan validation by the structural owner.
- New faces/caps: closedness + outward orientation + stable material slot; collision
  proxy rebuilt (convex hull for convex children; scoped policy for others); visual
  read-only presentation (ARS) listens to committed event; no physics reads visual.
- Skinning weights/skeletal soft bodies: not solved in RD-1; for built-in synthetic
  organism layers, weights/mapping are proposed as deterministic barycentric binding
  owned by visual layer; open blocker.
- Grazing/partial cut: dominant-side ownership with zero kerf (baseline SLICE rule)
  must be declared in the plan and ledger; never fabricate a tiny-cap body.

## 6. Energy/material admissibility gate

Before commit the plan must check:
- mass/volume/COM/inertia/composition/enthalpy within tolerance;
- topology event carries `WorkOfExternalFieldJ`, `FractureDissipationJ`,
  `SurfaceEnergyDeltaJ`, `ElasticEnergyDeltaJ` (if deformable), `ResidualJ`;
- if `ResidualJ` beyond contract -> refuse/rollback and report typed `EnergyCreation`/
  `Conservation` failure (C++ `EFailure`; F05/F10 controls);
- heat/fracture ledgers are separate keys; applying heat never silently increments
  fracture energy and cutting never silently creates/loses thermal energy (F07/F05).

## 7. Failure/rollback ordering with persistence and ARS

Order: snapshot -> geometry plan -> physics/ledger validation -> WMS/event commit
(stable IDs, generation, hash) -> publish children/retire parent -> ARS/visual update
(read-only). If WMS commit fails, children are destroyed/rollback before parent retire
(modeled by baseline `SliceRouter::FinishCut` with `CommitCut` failure destroying spawned
children and returning false; our F10 crash fixtures). If visual update fails, physics
state remains authoritative.
