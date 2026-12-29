# FILE_OWNERSHIP — WORLD-SIMULATION-NATIVE-1

## Разрешённые (созданы в этой задаче)

- `Game/Source/Game/WorldSimNative/WorldSimNativeCrypto.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeJson.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeFaults.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeWorldgen.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeEvents.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeStore.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeStoreFs.cpp`
- `Game/Source/Game/WorldSimNative/WorldSimNativeRegion.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeEconomy.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeEconomyCausal.cpp`
- `Game/Source/Game/WorldSimNative/WorldSimNativeAgents.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeSociety.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNativeAdapters.{h,cpp}`
- `Game/Source/Game/WorldSimNative/WorldSimNative*Tests.cpp` (Core, Store, Economy, Agents,
  Society, Adapter, Mutation)
- `Game/docs/WORLD-SIMULATION-NATIVE-1/**` (отчёт, handoff, manifest, fixtures)

## Нельзя менять (не изменялось)

- `Game/Source/Game/World/**`, `Terrain/**`, `WMS/**`, `ARS/**`, `Runes/**`, `Creature/**`,
  `Levels/**`, `Data/**`, `Materials/**`, `Casting/**`, `Physics/**`, `UI/**`
- `Game/Source/Game/Game.Build.cs`, `Game.uproject`, `Game/Config/**`, `Game/Content/**`
- любые чужие worktree/branches, stash/reset/merge/push
- production save slots (`Saved/**`)
- общий реестр/диспетчер/центральный заголовок: предлагаемые точечные patch points для шестой
  задачи перечислены в `INTEGRATION_HANDOFF.md`; в этой ветке они не применялись.

## Правила изоляции

Новый код не вызывается из production game path. Единственная точка входа — automation тесты
под `WITH_DEV_AUTOMATION_TESTS` или будущий явно разрешённый адаптер. Fault-мутанты доступны
только через `FWsFaultGuard` в тестах, default `EWsFault::None`. Test-store пишет только в
`<OS temp>/worldsim-rd-store-*`; `WsAdapterRejectProductionSavePath` режет пути с сегментом `Saved`.
