# TERRAIN_MATTER

Current reference terrain (Sangius Terra) is a temporary procedural heightfield/chunk representation:
- Deterministic 3-octave value noise in world coords, chunk mesh, FNV hash, water descriptors, LOD rings Near/Mid/Far, collision only Near historically; collision/support residency is blocked as described in PHYSICAL_SUPPORT.

Future SPF planet contract (design only, NOT implemented):
- Earth is a material volume, not merely a surface heightfield.
- Procedural generation; volumetric material chunks; geological layers; materials/compositions; underground cavities; local destruction; phase changes; adaptive matter refinement.
- Surface mesh is a representation of material boundary.
- Collision is a physical representation of necessary boundary and structural support.
- Absence of collision is NOT absence of matter.
- Negative Z is not a universal void; depth is relative to local material structure and geometry.
- Future gravity direction may differ from global -Z.
- Do not freeze current heightfield terrain limits as fundamental SPF limitations.
- Do not implement full volume planet in SPF-BOOTSTRAP-1.
