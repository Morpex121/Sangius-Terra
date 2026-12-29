# MODEL_COMPARISON — hierarchy of electromagnetic models (Gate C)

Selection principle: one authoritative solver per regime, graph-first + local field patches, no full
Maxwell over the whole world. `GAMEPLAY_ABSTRACT` and `FICTIONAL_LAW` are kept separate from
physical models. All thresholds frozen in SPEC.json; results in raw/experiment_results.json.

## 1. Model ladder

| Regime | Model | Equations (SI) | Validity (characteristic size / frequency / material) | Key dimensionless | Cost per step | Boundary to next regime | Experiments |
|---|---|---|---|---|---|---|---|
| Lumped circuit | MNA (R,C,L,V,I sources) | KCL/KVL, DAE companion BE/trap | compact conductors, lambda >> size; skin depth >> conductor | circuit small | O(N_nodes + branches) sparse/banded | when geometry field/current density needed -> EQS patch | E03, E04a, E07a, E08 |
| Electrostatics | Poisson `-div(eps grad phi)=rho` | Gauss law, Dirichlet/Neumann | quasistatic, size << wavelength, no free current | c/fL << 1 | O(N) 1D / O(N^1.5) 2D sparse, CG | when conduction current matters -> EQS | E01 |
| Electroquasistatic (DC/EQS) conduction | `-div(sigma grad phi)=0`, Joule `J^2/sigma` | conservative FVM/FEM + electrothermal coupling | charge relaxation tau=eps/sigma << process time; ~DC..low kHz | omega*eps/sigma << 1 | O(N) banded/PCG; diffusion time step | when induction/MQS matters: size ~ delta -> MQS | E02, E04, E13, E14 |
| Magnetostatics | Biot-Savart / vector potential A, curl A = B, div B=0 | linear mu (no saturation) | steady currents; no retardation; rho >> size; no B-H data => linear only | beta=v/c <<1; Rm<<1 or steady | O(N_src*N_obs) direct or Poisson A; dipole far field | time-varying flux -> MQS induction | E05 |
| Magnetoquasistatic (MQS) induction / diffusion | Faraday `curl E = -dB/dt`, `dB/dt = D d2B/dx2`, RL networks | skin depth delta=sqrt(2/(omega mu sigma)) | L >> delta or low-freq circuit; neglect displacement current omega*eps/sigma<<1 | Rm=mu0 sigma v L; omega*eps/sigma | implicit CN 1D O(N), circuit O(N) | when wave propagation needed: size ~ c/f -> FDTD | E07 |
| Particle Lorentz | Boris pusher | m dv/dt=q(E+v×B), dx/dt=v | test/kinetic particles in prescribed fields; fixed external field is open momentum reservoir | omega_c dt << 1; v << c | O(N_particles * steps) | self-consistent fields -> PIC/kinetic (DEFERRED) | E06 |
| Electromechanics | energy/coenergy transducer, back-EMF | F=+dW'/dx|_I, e=-d(LI)/dt | lumped magnetic circuit, linear L(x) | lumped | O(steps) | distributed field/force -> MQS + mechanics | E08 |
| Electrochemistry | Nernst-Planck / SG flux + electroneutral | J=-D(grad c + z c grad phi), c_t=-div J | dilute electrolyte, electroneutral bulk, no explicit double layer | Debye length << cell; Pe, Da | O(N) implicit 1D; species count | kinetics/reactions -> MatterReactionCore adapter | E09 |
| Breakdown/plasma | threshold channel GAMEPLAY_ABSTRACT | hysteresis switch insulator<->conductor + energy reservoir | NOT validated ionization physics; gameplay abstraction | E/E_bd | O(cells) cheap | validated PIC/fluid plasma -> DEFERRED | E10 |
| MHD | low magnetic Reynolds (`Rm<<1`) Hartmann/Couette | NS + sigma(E+u×B)×B, Joule J^2/sigma, net current constraint | liquid metal/electrolyte channels Rm<<1; not plasma | Ha=B h sqrt(sigma/(mu rho nu)); Rm | 1D implicit / coupled solver | high Rm compressible -> MHD/PIC DEFERRED | E11 |
| Wave mode | 1D Yee FDTD / CN-FDTD reference | Maxwell 1D: dE/dt=c dH/dx etc. | local short wavepackets; production alpha DEFERRED | CFL=c dt/dx <=1 (explicit), S=0.9 | O(N) explicit; memory 2 fields | 3D/optics -> DEFERRED | E12 |
| Adaptive representation | conservative FEM/patch equidistribution | cell/patch refinement with energy-preserving remap | when local gradients dominate and uniform cost too high | error indicator | remesh cadence | handoff/backlog when cap reached | E13, E14 |

Physics vs abstraction labels:
- Physical models: MNA, Poisson, DC/EQS conduction, magnetostatics linear, MQS induction/diffusion,
  Boris Lorentz, electromechanical coenergy, Nernst-Planck, low-Rm Hartmann MHD, 1D wave (reference).
- GAMEPLAY_ABSTRACT: E10 breakdown channel threshold/hysteresis; game-scale conductivity mapping;
  rune charge units and arc heat tuning (existing production); "ground" as ideal sink.
- FICTIONAL_LAW: explicitly none introduced in this package; rune fields remain authored forces with
  ledger (RUNE_FIELD_MAPPING.md) and are not claimed to be physical electromagnetism.

## 2. Architecture alternatives (Gate F/H comparison)

| Approach | Ownership | Strengths | Weaknesses | Cost | Fit |
|---|---|---|---|---|---|
| A. Graph-first + local field patches | graph (circuit/contact) owns currents & lumped charge; field patch owns local phi/B on refined subregion | conservative interface current/energy; cheap; matches existing contact graph; clear circuit<->field seam (E13a/b) | field distribution only local/coarse far field; requires patch management/hysteresis | low-medium | RECOMMENDED first slice (EQS conduction + Joule + dipole/coil B + simple induction) |
| B. Field-first (global grid Poisson/EM) | global grid solver owns all | uniform physics, fields everywhere | expensive for 1 km open world; sparse graph contacts awkward; no need for alpha | high | DEFERRED; optional local patch only |
| C. Gameplay-only | rune scalar formulas, no fields | cheapest | no conservation, no measurable physical effects; conflicts with adaptive matter goals | trivial | rejected for new modules; keep existing default-OFF |

## 3. Acceleration / representation switching (Gate F)

- 1D/chain conduction: structure-aware banded Thomas vs general sparse direct vs PCG (raw/benchmarks.json).
  Production-like 8-sweep Gauss-Seidel fails tolerance (~0.027 scaled residual) and should not be used
  for new contracts.
- Poisson 2D variable-coefficient: sparse direct vs PCG-Jacobi (17/30/43 iterations for n=16/24/32) vs
  stationary Jacobi (1137/2566/4566 iterations; measured p50 76 ms at n=32 vs direct 1.74 ms vs PCG 0.12 ms).
- MNA ladder: sparse LU pre-factor 0.80 ms vs banded Thomas 3.40 ms vs dense per-step 6.40 ms (total per
  100 steps, Python); differences roundoff only.
- Particle Boris: numpy SoA 10.5 ms vs scalar list AoS 670 ms for 20000 particles x 50 steps (Python).
- Active/dirty regions: adaptive E13 uses 90 cells vs uniform 192 cells at same-or-better error; cap
  defers refinement (backlog) rather than dropping state; refinement/coarsening history recorded;
  energy-preserving remap residual ~7e-15 relative.
- Mixed precision: field buffers can be float32 on GPU with FP64 CPU ledger; CPU experiments stay FP64.
  Error bounds/hysteresis: refinement threshold hi_rel, coarsening lo_rel=1e-4, cap guard; if cap hit,
  deferred count increments and state is preserved.
- SIMD via AM Numerical Core is a future adapter (no code borrowed; no C++ build here).
