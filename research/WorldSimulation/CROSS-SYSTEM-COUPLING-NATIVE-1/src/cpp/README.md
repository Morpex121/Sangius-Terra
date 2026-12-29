# src/cpp — isolated C++17 DTO/adapters

Status: `NATIVE_SOURCE_CANDIDATE_UNVERIFIED`, `BUILD=NOT_RUN`,
`TEST_EXECUTION_CPP=NOT_RUN`, `PRODUCTION_ACCEPTANCE=false`.

No file here is included by UE module `Game`, no `Build.cs` was changed, no
production callsite was edited. All adapters are default-OFF contracts.

| File | Covers | Future callsite (planned, not wired) |
|---|---|---|
| `CrossSystemTypes.h` | D1 typed SI DTO, finite validation, IDs, generations, canonical ordering | shared by all adapters; reuse `AM/AMNumericalCore.h` for numerical kernels when contract matches |
| `CrossSystemLedger.h` | D3 single ledger with separate physical/numerical/unresolved buckets | SMS/Water/EM/matter commit sites |
| `CrossSystemTransaction.h` | D2 snapshot/proposal/validate/reserve/commit/rollback | `Runes/RunePhysicsComponent` / `Materials/Matter` object owner transfers |
| `CrossSystemClock.h` | D4 scheduler, local clocks, pair policies A/B | `World/WorldSim` stepping facade; policy unaccepted -> OWNER_DECISION_REQUIRED |
| `CrossSystemFields.h` | D5 field sampling registry with generation/validity | rune field + `Materials` field capture; no hardcoded rune pairs |
| `CrossSystemAdapters.h/.cpp` | D6..D12 contact/fracture, water ledger, crafting, EM, portal, worldsim, ARS/SAR | SMS, CharacterPhysics, WaterDfsphR3, Craft RD1, Em RD1, WorldSimNative, ARS/SAR |

Note: `CrossSystemNativeTests.cpp` is a skeleton only (not compiled, not
executed). No HLSL adapter is provided: no GPU/RHI work was requested to run and
a shader is not needed to prove the CPU contracts; RD-3 `WaterDfsphR3.hlsl`
remains the separate water candidate.

License: original clean-room authoring for this task; no third-party source was
copied. Candidate branch notices are recorded in `LICENSE_MATRIX.md`.
