# Matter Separation Backend Boundary Probe Provenance

This directory contains optional, OFF-by-default research probes for `SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1`.
No third-party source is vendored into the default SPF build or linked into `spf_core` / `spf-core` / production code.
Default Core CMake build and `Tools/build_core.ps1` do not reference this directory and require no network/new dependency.

## Manifold (Priority A, optional isolated probe)

- Upstream: Manifold, https://github.com/elalish/manifold
- Pinned tag: `v4.0.0`
- Pinned commit: `2800e3b453e4c16b4c28530d8cdaa6451d423369`
- Pinned tree: `d0f9067ffb298dfb82011a3a3be3f884946cfabf`
- Archive URL: https://github.com/elalish/manifold/archive/refs/tags/v4.0.0.tar.gz
- Archive SHA-256: `9de660d74004d2fd0ee13f5c05638069130e3ca9afc4ef75d2089283788ab13e`
- License: Apache License 2.0; canonical archive/git blob `LICENSE` SHA-256 `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` (copy in `LICENSE-manifold-Apache-2.0.txt`)
- Canonical archive/git blob `AUTHORS` SHA-256: `074a43d4b1626a34a0a14a036d00100524dd463604b2570c4d76c7baa63608f3`
- Provenance note: the first exploratory Windows git checkout materialized CRLF text with hashes `1eb85f...`/`9e6e21...`; the build script verifies the fetched archive/git canonical LF hashes above. The predeclared spec's exploratory `license_file_sha256` values are preserved immutable; see gate evidence provenance note.
- Transitive provenance for the isolated build: CMake options `MANIFOLD_TEST=OFF`, `MANIFOLD_CBIND=OFF`, `MANIFOLD_PYBIND=OFF`, `MANIFOLD_PAR=OFF`, `MANIFOLD_DOWNLOADS=OFF`, `BUILD_SHARED_LIBS=OFF`, `TRACY_ENABLE=OFF`; upstream tree contains no bundled third-party source directory and no external library is linked in this configuration (optional TBB/nanobind/Tracy disabled). Build uses existing local CMake/MSVC toolchain; no global install/download package manager; pinned archive extracted into temp cache only.
- Reproducible build: `python Tools/build_manifold_backend_probe.py --out Evidence/matter-separation-backend-manifold-build.json` (downloads/uses cache, verifies archive/license/AUTHORS hashes, configures/builds static `manifold.lib` and `Experiments/MatterSeparationBackend/manifold_probe.cpp` separately in Release and Debug via its own CMakeLists, copies probe executables into temp cache `bin/`, records compiler warning counts/samples without hiding the observed upstream header C4244 warning, writes build evidence). Network/cache failure is recorded as `BLOCKED_UPSTREAM_UNAVAILABLE`/NOT_RUN; default SPF build remains offline.
- Upstream is a geometry library, not a physics solver; vertex properties are float surface properties and `faceID`/`runOriginalID` are triangle/surface provenance, not volumetric material-region state. See Evidence/report for measured results and scope limits.

## Shewchuk robust predicates (Priority B, optional isolated probe)

- Upstream page: https://www.cs.cmu.edu/~quake/robust.html
- Original source URL: https://www.cs.cmu.edu/afs/cs/project/quake/public/code/predicates.c
- Source SHA-256: `f8662c3f407d1c1c5dcd4dd49ea8b8ddd801a71827d65734206ddc3741792029` (171536 bytes)
- Provenance: source header states May 18, 1996, placed in the public domain by Jonathan Richard Shewchuk, Carnegie Mellon University. Public-domain notice retained in `LICENSE-shewchuk-public-domain.txt`.
- Portability adjustments for the isolated Windows build: empty `sys/time.h` shim for unused timing/random helper include, `/Drandom=rand` for Windows CRT, compiled by `clang-cl` as C (`/TC`) with `/O2 /fp:precise`; no fast-math, no FMA-contraction flags; no global toolchain install, source fetched to temp cache only.
- Reproducible build: `python Tools/build_shewchuk_backend_probe.py --out Evidence/matter-separation-backend-shewchuk-build.json`.
- Exact predicates prove exact orientation signs only, not exact intersection construction, cap topology, volume/mass integrals or physical transfer.

## Comparative / future candidates

- CGAL: https://www.cgal.org/license.html — comparative review only. Components are GPL/LGPL/commercial depending on package; no CGAL code copied, linked, built or embedded in this gate. Any future use requires owner/legal license decision and separate gate.
- OpenVDB: documented future sparse-volume option only; not installed, not measured, no dependency/download/adoption in this gate.
- No paid SDK, no GPL/LGPL code, no binary blob copied.

## Scope

All probe code here is pure computation/proposal for local reference experiments; no authority, actuator, UE/Game/SAR/WMS modification, or production integration. `GENERAL_MESH_BACKEND` remains `EXPERIMENTAL` regardless of probe outcome until separate owner ratification.
