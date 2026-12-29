# COLLISION_LIFECYCLE

Collision is a physical representation of necessary boundary/structural support, not the definition of matter existence.

Known lifecycle constraints from source:
- Native collision/sleep/wake belongs to Unreal/Chaos; SPF must publish geometry/state without duplicating solvers.
- In TERRAIN-SUPPORT-1 tests, replacing terrain collision auto-woke dormant bodies in both swap orders. Scope: UE 5.8 Chaos tested fixture, not universal.
- Removing Near collision under a resident body loses support (active body falls; sleeping body wakes). Absence of collision is not absence of matter.
- Terrain support heuristic (experimental, not universal contract): hidden UProceduralMeshComponent collision-only proxies from real heightfield, 17x17=289 verts per chunk, swept bounds velocity*1.0 s + 100 cm; joint accounting of visual and support collision.
- TerraLab limits 40 collision chunks / 45000 visual vertices are project-specific, not SPF laws. Track visual verts, collision verts, representations, physically required support, transient allocations, steady cost separately. Call-boundary max is not an any-instant max (transient 41>40 observed).
- High-speed tunneling (LAKE-CONTACT-TUNNEL-1) remains blocked; CCD is not a proven solution.

SPF does not implement collision lifecycle yet. Plugin source skeleton is catalog/diagnostic oriented; status in SPF-STATUS.md.
