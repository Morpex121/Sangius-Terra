# AUDIT-REPORT — независимый аудит CE1 и KB3

## 1. Предмет и версии
- Кампания: **TERRALAB-CONVERGENCE-ENGINE-INTEGRATION-1** (CE1).
- Production baseline KB2: `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`; KB2 commit: `a38a5179b2fc75226c0cd6144789e0c3948873dc`.
- CE1 source/engine commit: `0a782ca4716f48515d4dc30dca5b12b5ae1c0a74`; package/report commit: `d3365641f6367f422f3fec48f428a227b3bda5ed`; technical mirror: `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`.
- Приложенный архив: `TERRALAB-CE1-KNOWLEDGE-DELTA.zip`, **560461 байт**, SHA256 `211be9867cf75e98229bd7b48432c1c83980ad379fba8a7520cdbe5a3a810f01`, 54 члена, CRC OK.
- Условия CE1: Windows, UE 5.8.4 GameEditor/Win64 Development + Win64 D3D12 клиент, RTX 3060 Laptop 6 ГБ, i5-10200H, 32 ГиБ RAM, профили 1280×720 offscreen, 720 кадров (30 Гц) / 1440 кадров (60 Гц). KB3-сессия: Windows Python/SQLite; UE/GPU/MSVC не запускались.

## 2. Что проверено фактически
| Проверка | Результат |
|---|---|
| SHA256/размер/CRC архива CE1 | PASS: SHA256 совпал, CRC `None` (ok), 54 члена |
| `SHA256SUMS` в архиве | PASS: проверено 53 записей, ошибок 0 |
| `MANIFEST.json` в архиве | PASS: 51 файлов, ошибок 0 |
| `delta.json` vs `KNOWLEDGE-DELTA.json` и 17 items vs `evidence/results.json` | PASS: 17/17 id, data и provenance sha совпали |
| Editor отчёт | PASS: `final-editor.json` 227/227 Success (errors=0); baseline 79/79; 79 — подмножество 227; новых 148 |
| Client сценарии | PASS с оговоркой: 39 попыток, 37 PASS, 2 FAIL в исходном прогоне (`Full-Win60`, `Full-WinSupport`), задокументированы исправленные fixture и успешные повторы |
| CSV пересчёт | PASS: 15 профилей пересчитаны (nearest-rank p50/p95/p99/max); расхождения только округление отчёта (<=0.00001, water 0.01) |
| DriveCompare | PASS: Fixed30/60 -> rc=1 (отрицательный контроль), Pair30/60 -> rc=0 (совпадение 720 aligned samples) |
| Source hashes | PASS: 17/17 `evidence/results.json` sha256 совпали с source snapshot commit `0a782ca4716f48515d4dc30dca5b12b5ae1c0a74` и technical mirror `9f2ac7b475abfb52f2adc25c0fa8fc7a706ea1b7`; 32 файла snapshot (26 изменённых от 877a + 6 неизменённых используемых) |
| Структурная БД KB3 | PASS: integrity_check=ok, FK=0, stale=0, 10 конфликтов (7 KB2 + 3 CE1 open), KB2 facts/tasks/conflicts/sources сохранены, schema v2/FTS5 |
| Повторный импорт/перестройка | PASS: rebuild 1267 sources unchanged, CE1 delta v1 first 17 items, second duplicate=true |
| Контексты | PASS: KB3-L01 SMALL и legacy IMP2-04A SMALL, CRC/SHA256SUMS/MANIFEST проверены |
| Секреты/персональные данные | PASS для новых файлов: секретов 0, новых Windows-user путей 0 (см. SECURITY-AUDIT.json) |
| Независимый UE/Win64/GPU rerun | **NOT_RUN** (не имитируется) |
| 1M C++ rerun | **NOT_RUN** (нет компилятора/исходного стенда в этой сессии; проверены текстовые артефакты INDEX-1M/FAULT/READBACK) |
| 30-минутный soak, VRAM | **NOT_RUN / NOT_MEASURED** |
| TERRALAB-GRAND-RESEARCH-2 | **IN_PROGRESS / не импортировано / не подтверждено** |

## 3. Аудит утверждений задания
| Утверждение | Источник доказательства | Коммит/версия | Условия | Фактическое покрытие | Границы/ограничения | Воспроизводимость |
|---|---|---|---|---|---|---|
| Unreal Automation 227/227 | `evidence/final-editor.json`, SHA `34d7e562…` | source `0a782ca`, run `20270102-224508`, UE 5.8.4 GameEditor | Win64 Editor, отчёт/лог/build hashes в JSON | 227 Success; baseline 79 subset; 148 новых имён | Это прогон GameEditor, не 39 runtime сценариев и не универсальная физика | Артефакт проверен; повторный запуск UE NOT_RUN |
| Сохранение мира 82.57→15.02 мс | `baseline.csv`, `Full-WholeWorld.csv`, `PERFORMANCE-REPORT.md`, `windows.json` | baseline `877a84ad`; Full-WholeWorld `f011897d`/`d3365641`; UE 5.8.4 | 720 кадров, 1280×720 offscreen, одна запись; async flag | `save_ms`: 82.572 -> 15.0243 мс (capture); Full-Win 13.504–16.456; fixed 24.25/24.28 | **Только game-thread capture**; окно max 35.357 мс; worker 0.705 + serialize 0.706 + poll 49.068 мс; baseline включал запись; разные флаги/версии | CSV пересчитан; независимый UE NOT_RUN |
| WMS: миллион записей и восстановление | `INDEX-1M.txt`, `INDEX-FAULT.txt`, `INDEX-READBACK.txt`, `PERFORMANCE-REPORT.md` | standalone Windows C++20 MSVC `/O2`, receipt index CE1 | 1M монотонных ключей, 1 производитель, параллельная компиляция фоном | publish 1,000,000 = 20,237.6 мс; reopen 2,376.14 мс; 30 сегментов; readback PASS 1M; 1270 Busy retry; 1 merge; WS 18,960,384 B | Это **производный индекс квитанций кадра**, не 1M полных сохранений мира и не журнал физических воздействий; 10M/random/power-loss NOT_RUN | Текст проверен; повторная сборка/прогон NOT_RUN |
| ARS + K5 + SimLoad + SPH | `final-editor.json`, `client.json`, `IMPLEMENTATION-REPORT.md` | 0a782ca / d3365641 | UE automation + Win64 D3D12 720/1440 кадров | 50k граф/200k запросов: served 50017->106248, resumes 6248, wait 50015->16; ARS live switch/teleport; SPH debt 47.77–760.93 мс; water mass span 0 | FIFO ограничивает один узел, не весь кадр; общий синхронный барьер; FPS-инвариантность не доказана; debt экспериментальный | Артефакты/CSV пересчитаны; UE rerun NOT_RUN |
| Реакции, теплообмен, фазовые переходы | `evidence/final-editor.json`, `evidence/results.json`, `IMPLEMENTATION-REPORT.md` | 0a782ca | UE automation 227 тестов, сценарии | Парная реакция 1000+100→750+350 Дж при переносе 250 Дж; отказ без изменения; энтальпия/плавление/кипение/конденсация/горение; legacy коэффициенты сохранены | Конкретные сценарии; tagged reserve/finalize только в тесте; нет доказательства произвольной композиции; D-2/D-6/R-07/R-09 open | Артефакт проверен; UE rerun NOT_RUN |
| Баланс массы/энергии при разрушениях | `evidence/client.json` CE1_SUPPORT/CE1_SLICE, `IMPLEMENTATION-REPORT.md` | 0a782ca/d3365641 | D3D12 клиент, разрез гранита 2275.62252 кг | Остаток массы ±2.27e-13 кг; кинетическая 7.8092→8.8092 Дж при budget 1 Дж; dust 19.85303 кг | Профиль одного тела; нет новых FEM/PD; «целевые соседи=0»; сценарии не доказывают произвольную сборку | CSV/сигналы проверены; rerun NOT_RUN |
| Потеря структурной опоры | `evidence/client.json` SupportInput, `results.json` CE1-15 | 0a782ca/d3365641 | Dedicated SupportInput stand + cut profile | 2 прохода совпали: impulse 88.58894, loss 196.2 Дж; Support graph/wake тесты | Профиль разреза имел 0 достижимых соседей; dedicated stand не доказывает произвольную сборку/цепочку | Артефакты проверены; rerun NOT_RUN |
| Паровой привод 30/60 Гц | `Pair30/60.csv`, `Fixed30/60.csv`, `verification.json`, `DriveCompare.py` | source `0a782ca` (-TerraPairedDrive); baseline `ad8d247a` | Fixed timestep 30/60 Гц, 720 aligned samples, 1/30 vs 1/60 | Pair: max_delta work/drive 0.0 Дж на 720 aligned; baseline Fixed: delta 29.007132 Дж; вода delta 0 кг; backlog delta 67.3831 мс; DriveCompare rc 0/1 | Только фиксированные 30/60 интервалы этого профиля; не variable-rate/FPS; последняя запись отличается на 1/60 с | DriveCompare выполнен фактически; UE rerun NOT_RUN |
| 17 новых результатов KB | `KNOWLEDGE-DELTA.json`, `evidence/results.json` | source 0a782ca; package d3365641 | CE1 archive + свежая копия KB2 | 17/17 структурно проверены и импортированы; 0 conflicts при импорте CE1; повторный импорт duplicate | Один CE1-02 = STANDALONE_TESTED, остальные 16 = VERIFIED_IN_ENGINE (reported, scoped); 3 KB3 conflict-scope записи добавлены отдельно | PASS (артефакты/БД) |

## 4. Детально по 17 результатам CE1
| ID | Системы | Источник (sha256) | Evidence | Статус CE1 (reported) / аудит KB3 | Тесты | Ограничения | Независимый rerun |
|---|---|---|---|---|---|---|---|
| CE1-01 | WMS / snapshot | `Game/Source/Game/World/TerraWorldFrame.cpp` `ebc22a4d606f…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.CE1.Frame, Game.Central.CE1Controls | No guarantee for power loss during volume failure | NOT_RUN (or artifact-only) |
| CE1-02 | WMS / index | `Game/Source/Game/WorldSimNative/WorldSimDedupIndex.cpp` `216d84d3eaa0…` | standalone-production | STANDALONE_TESTED (reported) / artifact audit | Game.CE1.Receipts | Derived receipts only. Full rebuild requires input vector | NOT_RUN (or artifact-only) |
| CE1-03 | WMS / lease | `Game/Source/Game/WMS/WmsCopperRuntime.cpp` `03b1a723fc05…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | WMS.01C.RaceExternalWriterAndAsync, WMS.Persistence.EpochMigrationForeignZoneAndOldFormat | No migration to new physical canonical model | NOT_RUN (or artifact-only) |
| CE1-04 | Matter / chemistry | `Game/Source/Game/Physics/MaterialReactions.cpp` `36cb4bcf0431…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.CE1.Matter, Game.Materials.ReactionData.ContactHeatAddsEnergyOnce, Game.Physics.Chem.ContactCombustion | Tagged reserve/finalize in test only | NOT_RUN (or artifact-only) |
| CE1-05 | Enthalpy / conductivity | `Game/Source/Game/Materials/MaterialProfile.cpp` `8cc197a30ed1…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Materials.Enthalpy.ExchangeConservesEnergy, Game.Materials.MagicalConductivity, Game.Materials.Enthalpy.FreezingCondensationReversible | No policy change for legacy records | NOT_RUN (or artifact-only) |
| CE1-06 | Fields / charge | `Game/Source/Game/Runes/RunePhysicsWorldSubsystem.cpp` `0bdc14736bdc…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.AM.Numerics.GravityFieldAndPair, Game.Physics.EM.LorentzForce, Game.Physics.EM.NodeConservation, Game.CrossSystem.Native.FieldWork | No joint proof for all runes, contacts and boundaries | NOT_RUN (or artifact-only) |
| CE1-07 | SPF / catalog | `Game/Source/Game/Central/CentralCopperProjectionTests.cpp` `2242b36128cf…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.CopperProjection | No unrestricted palette, no independent source of truth | NOT_RUN (or artifact-only) |
| CE1-08 | ARS / WGS | `Game/Source/Game/World/TerraVisualResidency.cpp` `6f75cb14170b…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.ARS.Spatial.LiveCollectionSwitch, Game.ARS.Spatial.BoundedLocalQueryAndTeleport, Game.WGS.Harness.Materials | No global long-distance equivalence proof | NOT_RUN (or artifact-only) |
| CE1-09 | K5 / cascade | `Game/Source/Game/World/TerraWakeCascade.h` `a72f5cffb125…` | ue-automation | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.CE1.FairWake, Game.SimLoad.WakeCoverageK5 | O(V+E), synchronous commit barrier | NOT_RUN (or artifact-only) |
| CE1-10 | SPH / SimLoad | `Game/Source/Game/Runes/RunePhysicsWorldSubsystem.cpp` `0bdc14736bdc…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Water.TerraFieldDebt, Game.Water.TerraSphObserverIsolation, Game.Central.WholeWorld | FPS invariance across all scenarios unproven | NOT_RUN (or artifact-only) |
| CE1-11 | SMS / Chaos / slice | `Game/Source/Game/Runes/SliceRouter.cpp` `ee4dacf8da4b…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.WholeWorld, Game.Terrain.Support.WakeWithSupport | Profile had zero eligible support neighbors. No new FEM/PD | NOT_RUN (or artifact-only) |
| CE1-12 | Lab / controls | `Game/Source/Game/Playable/PlayableLabDirector.cpp` `367902190d52…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.CE1Controls | One frame may execute a variable number of solver substeps | NOT_RUN (or artifact-only) |
| CE1-13 | WMS / WGS / SPH / chemistry | `Game/Source/Game/World/TerraWorldFrameTests.cpp` `057552d302a3…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.WholeWorld | Synchronous recovery harness. Real asynchronous map reload tested separately. | NOT_RUN (or artifact-only) |
| CE1-14 | Thermal / buoyancy / workshop | `Game/Source/Game/World/TerraWorldFrameTests.cpp` `057552d302a3…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.WholeWorld | Scenario observations. No general closure proof. | NOT_RUN (or artifact-only) |
| CE1-15 | SMS / support | `Game/Source/Game/Central/SupportLossInputTests.cpp` `dc2ad9eb133f…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.SupportInput | Dedicated stand. No arbitrary assembly proof. | NOT_RUN (or artifact-only) |
| CE1-16 | Vegetation / persistence | `Game/Source/Game/Terrain/TerraFirebreak.cpp` `080ed79dc367…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.Central.Firebreak | Local stand and stored remote progression only. | NOT_RUN (or artifact-only) |
| CE1-17 | SteamDrive / adaptive time | `Game/Source/Game/World/TerraLabRoute.cpp` `f61ebe07f57d…` | ue-runtime | VERIFIED_IN_ENGINE (reported) / artifact audit | Game.CE1.PairedDrive, Game.Central.WholeWorld | Applies to paired intervals of this profile only. No variable-rate guarantee. | NOT_RUN (or artifact-only) |


## 5. Выявленные противоречия и оговорки
- **227/227 vs 39 сценариев**: 227 — GameEditor automation; client.json — 39 runtime-попыток, 37 PASS, 2 FAIL (`Full-Win60`, `Full-WinSupport`) с задокументированными перепройденными fixture. Зафиксировано как `ce1-conflict:editor-vs-client-pass-scope`.
- **82.57→15.02 мс**: сравнение разных областей (синхронное сохранение с записью vs async capture); полное окно 35.357 мс/фон 49–206 мс. Зафиксировано как `ce1-conflict:save-latency-scope`.
- **WMS 1M**: standalone exact-dedup индекс производных квитанций, не 1M полных сохранений/физический журнал. Зафиксировано как `ce1-conflict:wms-1m-scope`.
- **Статусы**: `reported_status` CE1 сохранён, но KB3 не повышал его: `audit_status=ARTIFACT_AUDIT_CONFIRMED; independent rerun NOT_RUN`; все CE1 facts имеют trust=reported; `verified`/`approved` не присвоены.
- **Пик после разреза**: Full-WholeWorld peak wall_ms 87.4307 мс на scenario 3 frame 33 (после разреза), в то время как capture сохранения на frame 120 = 15.0243 мс.
- **Поддержка**: CE1 cut profile targets=0; dedicated stand результаты не переносятся на произвольную сборку.

## 6. Производственный код
- KB3 не изменяет `project/Source`/`Game/Source`; `master` не изменялся; CE1 source остаётся в integration-ветке `0a782ca`; KB3-ветка содержит только KB/инструменты/зеркала/отчёты.
- CE1 source snapshot 32 файла сохранён в `research/terralab-convergence-engine-1/SOURCE-CHANGES/` для индексации символов и проверки хешей, не заменяя production mirror.
