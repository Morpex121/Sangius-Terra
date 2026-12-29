# LICENSE_NOTICES — RD-3

## SPlisHSPlasH (MIT)
- https://github.com/InteractiveComputerGraphics/SPlisHSPlasH
- SHA `043c373094728d599f4b3999a043fe6520bae662`
- `LICENSE`: The MIT License, Copyright (c) 2016 Jan Bender.
- Used as algorithm reference (clean-room port of equations from `TimeStepDFSPH.cpp`,
  `SPHKernels.h`, `BoundaryModel_Akinci2012.cpp`, `Simulation.cpp`, `FluidModel.cpp`)
  for `scripts/rd2_lab.py` (inherited via RD-2), `scripts/rd3_lab.py`,
  `src/cpp/WaterDfsphR3.{h,cpp}`, `src/hlsl/WaterDfsphR3.hlsl`.
- MIT notice/copyright retained; no verbatim code copied.

## Other MIT references (read-only, not copied)
- CompactNSearch `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51` (neighbor grid pattern).
- cuNSearch `9575b429e4f51ff2b706f09ef062681247799089` (GPU CSR/sort pattern).
- splashsurf `47b64cc841ed4793b64c22e00051c07b53d78c63` (surface approach).
- fluid-engine-dev `94c300ff5ad8a2f588e5e27e8e9746a424b29863`.
- CubbyFlow `aac2e6ac21e6affaa46856eb434c95e6bca4a04a`.

## LGPL
- DualSPHysics `92c27e03c0fdcd082c306915934cf25194886f67` — LGPL-2.1. Algorithms only
  (cell division/boundary reference); no LGPL code copied into this package.

## Project-owned read-only branches
- AM Numerical Core `72763a86…`, Matter Interaction `e781300f…`, Character Physics
  `5d6dea12…`, Structural Matter `6f23e8ea…`, World Simulation `acce7359…` —
  own project code, not modified; referenced for contracts/algorithms only.

## RD-1/RD-2 packages
- RD-1 `40eb6a52` and RD-2 `021b0929` retained unchanged; RD-3 imports RD-2 scripts
  read-only from the same repository tree (base commit 021b0929). No third-party code
  added by RD-3.
