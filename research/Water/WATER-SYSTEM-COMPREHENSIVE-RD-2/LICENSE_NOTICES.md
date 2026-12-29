# LICENSE_NOTICES — RD-2

## SPlisHSPlasH (MIT)
- Repository: https://github.com/InteractiveComputerGraphics/SPlisHSPlasH
- SHA: `043c373094728d599f4b3999a043fe6520bae662`
- License file: `LICENSE` — The MIT License, Copyright (c) 2016 Jan Bender.
- Used as algorithm reference (clean-room port of published equations) for:
  DFSPH (`SPlisHSPlasH/Pressure/DFSPH/TimeStepDFSPH.cpp`), cubic B-spline kernel
  (`SPHKernels.h`), Akinci2012 boundary volume idea (`BoundaryModel_Akinci2012.cpp`),
  simulation CFL defaults (`Simulation.cpp`).
- Code in `src/cpp/WaterDfsphCandidate.*`, `src/hlsl/WaterDfsph.hlsl` and
  `scripts/rd2_lab.py` is newly written for this research package, not copied verbatim.
- MIT notice retained here; any future port must keep the MIT copyright/license text.

## Other open-source references (read-only, not copied)
- CompactNSearch — MIT — `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51` (neighbor grid pattern).
- cuNSearch — MIT — `9575b429e4f51ff2b706f09ef062681247799089` (GPU CSR/sort pattern).
- splashsurf — MIT — `47b64cc841ed4793b64c22e00051c07b53d78c63` (anisotropic density /
  marching cubes algorithm reference).
- DualSPHysics — LGPL-2.1 — `92c27e03c0fdcd082c306915934cf25194886f67` — algorithm-only
  reference, no code copied.
- fluid-engine-dev — MIT — `94c300ff5ad8a2f588e5e27e8e9746a424b29863` — reference.
- CubbyFlow — MIT — `aac2e6ac21e6affaa46856eb434c95e6bca4a04a` — reference.

## Our project branches read-only
- `terralab/am-numerical-core-native-1` @ `72763a86...` (own project code, MIT-compatible
  internal reference).
- `terralab/matter-interaction-native-1` @ `e781300f...` (own project code).
No third-party code was copied into the repository by RD-2.
