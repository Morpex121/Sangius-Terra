# Data/Profiles

Profile definitions are single-source in `Core/src/Profiles.cpp` and exposed through:
- `Core/bin/sar-core.exe profiles`
- `python CLI/sar.py profiles`
- MCP `simload_list_profiles` / `simload_inspect_profile`

This folder intentionally holds no duplicate profile JSON to avoid silent drift.
Profiles: `terralab_33ms` (historical TerraLab reference), `standalone_60fps` (extra standalone, not new game acceptance), `standalone_33ms` (standalone label with same envelope).
