# MATERIAL_GUIDE

Single source for all SPF interfaces: `Data/Materials/materials.csv` copied byte-identically from Sangius Terra commit `de595b56`, path `Game/docs/data/materials.csv`. 5286 data rows, 38 columns, unique `id`.

Use MCP `material_search`, `material_inspect`, `material_capabilities` or CLI `python CLI/spf.py material ...`.
- Search by id/name (Unicode substring, including Russian names), category, phystype, flags.
- Filter numeric properties (`density_min`, `specific_heat_solid_min`, `filters={"t_melt":{"min":...}}`) with pagination (`limit`, `offset`; max 500).
- Inspect returns raw + typed values, SI-derived units, missing fields, composition flags, source line/provenance.
- Missing or zero-where-zero-means-absent fields are reported as `DATA_MISSING`; values are never invented.
- The source catalog has no uncertainty table; SPF says `NOT_PROVIDED_BY_SOURCE` rather than inventing uncertainty.

Thermal relevance:
- `specific_heat_solid/liquid/gas` J/(kg*K), `latent_fusion/latent_vaporization` J/kg, `t_melt`/`t_boil` K (0 = absent), `density` kg/m^3, `kth` W/(m*K).
- Source mapping fallbacks in `MaterialData.cpp::ImportFromRow` are preserved in C++ `MaterialCsv.cpp` (legacy `cp_s/cp_l/cp_g/lf/lv` accepted if present; missing solid cp falls back to 840 only through source rule; current catalog all rows have specific heat fields).
- `decomposes` flag means decomposition plateau instead of melting; boiling plateau is omitted.
- No material asset regeneration or hand-made substitute database is used.
