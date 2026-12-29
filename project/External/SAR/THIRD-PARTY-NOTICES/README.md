# THIRD-PARTY-NOTICES

SAR Core currently uses **no external third-party library code** (C++17 standard library only).
Python CLI/MCP uses the official `mcp` Python SDK (`mcp==1.30.0`), installed from public PyPI per `MCP/Server/requirements.txt`; it is a tooling dependency outside Core, not vendored. Consult its upstream license/notices before redistribution; pin the version (already pinned in requirements.txt).

**SPF-SAR-2.0 contract boundary/tests (SAR-ADAPTER-V2-MIGRATION-1):** `jsonschema==4.26.0` and pinned MIT transitive dependencies `attrs==26.1.0`, `jsonschema-specifications==2025.9.1`, `referencing==0.37.0`, `rpds-py==2026.6.3` are installed from public PyPI and pinned in `Data/SPFContract/requirements-jsonschema.txt` and `MCP/Server/requirements.lock.txt` (verified MIT metadata in `Evidence/spf-adapter-v2.json`). They are Python tooling/test-boundary dependencies only: not vendored into the repository, not linked into C++17 Core, and no runtime UE/SPF bridge is implied.

Algorithm references:
- Deficit Round Robin: Shreedhar & Varghese concept; SAR WorkScheduler is an independent implementation, no third-party source code copied.
- Token bucket / EDF / aging / admission control / hysteresis concepts: general published ideas, independently implemented.

UE API references are documentation research only; the installed engine is a separate Epic-licensed ecosystem and no engine source is redistributed in SAR.

If a future gate adopts any open-source library from `EXTERNAL-TECH-REGISTRY.json`, add a pinned dependency manifest, license/NOTICE files, hashes, and reproducible build instructions before use.

**SPF-SAR-2.1 canonical data (SAR-SPF-AUDIT-REMEDIATION-1):** Data/SPFContract/v2.1/** contains owner-authored SPF contract schema/spec/fixtures/scenarios/migration packet copied byte-for-byte from pinned SPF commit 433341086bc3736dafd903958c085bda9c60a774 (project owner data, not a third-party library; SPF reference Python implementation is not copied/imported). Dependency set remains pinned MIT jsonschema==4.26.0 + 4 transitive packages.
