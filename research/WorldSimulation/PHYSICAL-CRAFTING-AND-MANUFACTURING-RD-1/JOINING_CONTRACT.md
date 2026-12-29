# JOINING_CONTRACT — Gate C/D (PROPOSED, default OFF)

## Interface model

A joined product is a physical composite body: components retain identity/mass/history; interfaces carry:
- area m², orientation/normal, location(s) in both component frames;
- connection type: mechanical contact/clamp/fastener, friction, adhesive/interlayer, cohesive bond/weld/solder;
- state: integrity/damage [0,1], stiffness N/m or Pa/m, peak traction Pa, fracture energy Gc J/m² (if calibrated),
  elastic energy stored J, dissipated energy J, residual stress/estimate flag, history/provenance;
- link to SMS structural graph when available (SMS is authoritative owner for bonds/deformation/fracture);
  absent in R3 baseline, so the first TerraLab slice uses rigid assembly + elastic spring/interface proxy labelled.

Joining is not an id merge:
- Merge of ids loses component provenance and interface state; forbidden for welding/soldering/gluing.
- Heterogeneous properties and residual stress are represented per component/interface; no global homogenization claimed.
- Detachable joints (fastener/clamp) and permanent joints (cohesive/weld) are distinct states; disassembly returns
  components with inventory/mass intact (E06).
- Repair/rebuild allowed through same operations; no hidden bonus.

## Laws and validated cases (CPU, E06)

- Springs in series `k = 1/(1/k1+1/k2)`, parallel `k1+k2`; displacement/force consistency exact.
- Bilinear cohesive traction-separation with linear unloading: `Gc = 0.5·σmax·δc` J/m²; work at partial opening
  `0.5·T·δ`; full separation work = Gc; dimension checked (J/m²). Quadrature matches analytic within tolerance.
- Rigid assembly: mass sum, COM mass-weighted, inertia via parallel-axis theorem (`I = Σ(I_own + m·r²)`), validated
  against independent quadrature (E08 mass <2%, Izz <3%) and analytic (E06 ±1e-12).
- Equal-and-opposite impulse: momentum residual <1e-9, energy non-increasing; separation/reassembly preserves mass.
- Interface energy ledger: input work = stored + dissipated; omitted interface energy is a killed mutation.

## Explicitly OPEN / not promised

- Fracture energy / mesh objectivity is E3-linked OPEN (`E06_MESH_OBJECTIVITY` status OPEN). Do not claim
  calibrated fracture or smeared-crack objectivity; interface strength is proxy until calibrated on a validated model.
- Residual stress evolution during welding/soldering/cooling is not modeled; mark ESTIMATE/Unsupported.
- General multiple-contact interface graph, damage coupling with SMS, and persistent interface DTO restore are
  PROPOSED (no baseline implementation, no WMS structural provider).

## Proposed integration points

- Reuse `URunePhysicsComponent`/Chaos contacts for mechanical contact and existing `Playable/PlayableYardJoint.cpp`
  pattern only as a demo constraint (not as material bond).
- `CraftInterfaceProposal.h` is the source-only experimental core (springs, cohesive, rigid assembly, explicit
  `EvaluateInterfaceFractureEnergy_BlockedE3()` returning BlockedPhysics). NOT compiled.
