# PERSISTENCE_GUIDE

Target SPF persistence contract (architectural):
- Stable material/body identities; lineage; atomic state publication.
- Preserve composition, geometry, temperature, enthalpy, electric charge, motion/impulse.
- Restore physical objects across sessions; document save-format limitations.

Current evidence and limitations:
- AM-02 / WORLD-SAVE-1 historical PASS covers ONLY the copper destruction/save/restore line in TerraLab (`Game.World.TerraRestore.CopperSliceRoundTrip`, gate in `Reference/Game/Source/Game/World/world-gates.json`).
- Do not generalize to arbitrary materials, liquids, fields or volume planet.
- Source has planned unified per-body serializable container with SchemaVersion (owner decision recorded in HUMAN-QUEUE); not implemented as SPF core.
- SPF has no persistence implementation yet; capability matrix marks `persistence_material_body` NOT_IMPLEMENTED/BLOCKED.
- SPF must never write into the original Sangius Terra repository; future persistence files belong under SPF or game-owned saves only by explicit integration design.
