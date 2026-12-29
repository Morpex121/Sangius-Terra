# Gate B — minimal reproducible scenes (OFFLINE_MODEL_ONLY)

Run: `python -B Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/tools/gate_b_scenarios.py --outdir Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/evidence`
(exit 0; 9 scenarios; all offline assertion blocks pass). Artifacts: `evidence/gate-b-scenarios.json`,
`evidence/gate-b-column-trace.csv`, `evidence/gate-b-run.log`. Units: cm/cm-s/cm-s^2, kg, kg/m^3, Pa,
J; seeds fixed (`11`); `dt=1/60 s` unless stated. **Not UE runtime acceptance: LEASE_BLOCKED.**
Model is the float32-field mirror in `tools/offline_sph_model.py`; it reproduces documented
production numbers exactly for the D2 pair (`8.517316335498617 m/s^2`), the mixed E-rest central
acceleration (`82.272308` vs documented `82.27 m/s^2`) and SPF-free-surface density
(`1009.775085` center, offset `0.009775085`).

## Scenarios / measurements

| ID | Initial conditions (fixed) | Measured (offline) | Assertions / verdict |
|---|---|---|---|
| S1 two particles diff mass/radius | r=2/8 cm, m=0.008/0.512 kg, d=3 cm, rho=1050/970, P=700/350 Pa, v=+5/-5 cm/s, dt=1/240 s, g=0 | a0=1.32149503, a1=0.02064836 m/s^2; SI oracle a0=1.32149493 (rel 7.70e-8); net internal force rel 0.0 | force central/antisymmetric <=1e-12, SI error <=5e-6, finite: pass |
| S1b step sensitivity | same pair, same 16×(1/240) s horizon at dt=1/240,1/960,1/3840 s -> steps 16/64/256 | dK = -1.6547e-4, -1.6036e-4, -1.5907e-4 J; momentum drift 0 / 0 / 6.9e-17 | finite, momentum bounded; explicit kick-drift Euler not an exact-energy integrator |
| S2 resting liquid free surface | 3x3x3 lattice dx=2 cm, zero velocity, g=0, no boundary, dt=2.5e-4 s, 16 steps | rho 520.187..1009.775 kg/m^3; P -1979.39..140.93 Pa; 26 negative-P grains unclamped; K 0 -> 0.056939 J; mass 0.216000010 kg; |dP|=5.1e-18, |dL|=5.1e-19 | negative P reported not clamped; spontaneous KE (free-surface deficit); momentum/mass drift <=1e-12: pass |
| S2b hydrostatic bath (scaled known-red) | 3x3x3 dx=2 cm in basin [-100,-100,0]..[100,100,100] cm, g=980 cm/s^2, 600 frames dt=1/60, seed 11 | remaining active 26/27; vmax 11.2937 cm/s; volume mass 4000.008 kg; global mass closure <=1e-6; heat delta 7.45e-9 J; 1 SleepToVolume entry; elapsed_offline_s 3.194762 (host-dependent; rerun ~3.35 s) | non-settling reproduces known-red pattern; mass/heat closed: pass. Historical UE 512-grain run remains 497/512 active (run-20261215-173338); scaled 27-grain result is not a claim for the 512 test |
| S3 moving water->ice->water | Transfer: 1 grain dx=2 at (0,0,20) cm v=(100,0,0); Counter: 2 grains (10,0,20)/(−10,0,20) v=(±100,0,0); Volume 8 kg at Tm=273.15 K; latents | Transfer: M=0.008, P.x=0.008 kg m/s, L.y=0.0016, K=0.004 J, U=0.01568 J, H=2800.128133 J (liquid; ice H=0; after thaw H=2800.128133); freeze/thaw count 1/1; latent +2800.128133 / -2800.128133 J; cycle error 0. Counter: M=0.016, K=0.008, H=5600.256266 J; 4096 freeze/thaw cycles max error 0 J | motion/M/P/L/K/U preserved <=1e-9; latent cycle sum 0 <=1e-6; heat liquid->ice->liquid exact: pass |
| S3b REST latent cycle | 0.125 kg cell dx=5 cm at Tm, volume empty; freeze via forced sleep (bFrozen=true), thaw via SetVolume + WakeFromVolume(1) | liquid H=43752 J; ice mass 0.125 kg; latent +43752 / -43752 J; thawed T=273.15 K | freeze/thaw latent matches <=1e-6, T carried: pass |
| S4 ACTIVE<->REST | hysteresis: cooldown 5/frames 10; thermal mix: volume 0.016 kg 290 K + grain 320 K; spatial front bWellMixed=false; residual: 0.5 cm/s external push, 64 cycles; thaw locality: 3.0 kg requested at dx=2 | cooldown blocks at 4 frames, sleeps after 12; mix T=300.0000003 K, heat 1012.080048 J conserved; spatial front remains active (T 290); residual slept 2 cycles, loss 2.0000001e-7 J, sum|P|=8.000e-5 kg cm/s, 1 grain stays active; thaw spawns 375 grains, drained 3.0000001425 kg (volume 800000 -> 799996.99999986) | all pass; residual bounds are conservative numerical approximations, not dissipation proof |
| S5 merge/split | Merge two dx=2 grains m=0.008 each, v=(10,0,0)/(0,20,0), T=290/320 K; Split seed 13 | merge: m 0.016000001 preserved, impulse exactly preserved, V=16.00000076 cm^3 (additive), rho=1000, r=2.519842 cm, T=305 K; split returns 2 x 0.008, equal velocity; ledger deltaE=0 | mass/impulse/T weighted pass; split direction RNG differs from UE FRandomStream, so split Uc not compared to UE value |
| S5 resolution boundary | `Block(L,R,1.0)`: fine 2/2 (512), coarse 4/4 (64), mixed 2/4 (288), g=0, one force evaluation | fine: central max accel 0.0, rho max 1009.775; coarse: central max 36.323; mixed: rho max 1154.594, P max 3470.60 Pa, central max accel 82.2723 m/s^2 (doc 82.27), all max 272.41 m/s^2 | mixed-resolution jump/spurious acceleration reproduced; unsupported by SPF C2 policy; no physics change |
| S5 topology Uc | coarse block 4/4; merge(0,1); split seed 13 | Uc 2.25364968 -> 2.27503284 J (delta +0.0213832); split(dir np seed) -> 2.26043269 J | merge delta matches SPH-SI-1 doc 2.253649 -> 2.275032; split change direction-dependent and uncompensated |
| S5 determinism | fine 512, 20 steps dt=1/240, seed 11, two independent runs | position/velocity/density bitwise equal | pass |

`evidence/gate-b-column-trace.csv` contains raw per-sample frames (n, vmax, substeps, volume mass,
K, Pz) for S2b; S1/S3/S4/S5 raw values are in `gate-b-scenarios.json`.

## S6 terrain contact — preserved reproducer, not run offline

FCore boundary is an `FBox`; real terrain/Chaos contact needs UE/RHI (LEASE_BLOCKED). Existing
reproducer preserved unchanged in `Game/Source/Game/Terrain/terrain-gates.json`:
`LAKE-CONTACT-TUNNEL-1` (50 cm cube at lake (500,−26000) z=+250 cm, vz=-800 cm/s at 30 fps tunnels
to finalZ=-15789.3 below bed -595.7; slow vz=-100 at 60 fps settles -570.7 on bed) and
`LAKE-CONTACT-1A` blocked (Near-LOD collision readiness interval, outside-Near support release;
RHI log/CSV cited there). No terrain or Chaos change was made. Offline scenario status:
`NOT_RUN_OFFLINE / EXISTING_REPRODUCER_PRESERVED`.

## Limits

- Offline mirror is not a compiled UE binary; vectorised reductions can differ in the last float
  ulps, though documented production fixtures above match closely. UE re-run of
  `Game.Water.PressureSI.*`, `Game.Water.Energy.*`, `Game.Water.RestThermal.*`,
  `Game.Water.Sph*` requires the exclusive slot.
- S2b 27-grain scaled bath demonstrates the non-settling class; the exact 512-grain
  `SphSleepFullPath` / `LakeSleepReturnsMass` / `SphLedgerThawLatticeStep` stay known-red per
  historical UE run `run-20261215-173338` until re-run.
- No evidence of energy conservation for open systems without boundary flux; S3 includes only
  external latent/source transactions as defined by AM-03-ENERGY-1.
