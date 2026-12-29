# ЗЕЛЁНЫЕ ГЕЙТЫ ПРОЕКТА — сводный список на 2026-11-20

Источник: gates.json рядом с кодом (20 файлов) + прогоны Saved/Automation. Составлено оркестратором
сессии 2026-11-20. Три уровня достоверности:
- **A — verified**: точный тестовый прогон, есть run-id/лог.
- **B — compile-only**: сборка зелёная, тестового прогона нет (или evidence размыт).
- **C — legacy «pass» без evidence**: историческая запись, по §2 Задачи.txt НЕ считается авторитетом для новых работ.

---

## A. Verified точными прогонами

### Сегодня, run-20261120-172930 (build-20261120-172930 Succeeded; лог Tests-20261120-172930.log)
| Гейт | Тесты | Зона |
|---|---|---|
| D5 SchemaComplete | Game.Data.SchemaComplete | Data |
| D5 TensileVsCompressive | Game.Data.TensileVsCompressive | Data |
| D5 OrganicDecomposes | Game.Data.OrganicDecomposes | Data |
| DATA-1 baseline-пины (регрессия) | Game.Data.RuneEffectParity, Game.Data.EnvironmentParity | Data |
| Шов энергий (регрессия) | Game.Materials.Enthalpy.ExchangeConservesEnergy | Materials |
| FI2 ContactOxidation (re-verify) | Game.Materials.ContactOxidation | Materials |
| FI3 FireSpreads (re-verify) | Game.Materials.FireSpreads | Materials |
| D1 BrittlenessTemperature (1/4 гейта D1) | Game.Materials.BrittlenessTemperature | Materials |

### 2026-11-19 (17 гейтов закрыто за день)
| Гейт | Тесты | run-id |
|---|---|---|
| PH0 / MAT-C2 граф контактов | ContactGraph.HeatFlowsThroughActualContact / NoTransferWithoutContact / ContactEndsOnSeparation / NoDuplicatePairsAndCleanTeardown + FI1 HeatSpreads + FI2 + FI3 + Enthalpy.ExchangeConservesEnergy (8/8) | run-20261119-142637 |
| FI1 HeatSpreads | Game.Materials.HeatSpreads | run-20261119-142637 |
| CS2 камера/кастер | Game.Magic.CastLimits.CasterRejectsLong / CasterRitualZeroes / CasterVoidScales (3/3) | run-20261119-142952 |
| CS4 меню 5×3 | Game.UI.ChainBuilder.LockedBelow200 / FifteenSlots / TruncatesEmpty / PreviewMatchesApply / BlocksAim (5/5) | run-20261119-145015 |
| L3 CombatIntegration | Game.Levels.CombatIntegration (DT_RunePresentation retyped) | run-20261119-145015 |
| CR3 EcologicalSalt | Game.Creature.EcologicalSalt (root-фикс харнесса) | run-20261119-145214 |
| fix-crash G3 | Game.Runes.Capture.LinkOwnerRegistry | run-20261119-145647 |
| MAT-R3 датасет | Game.Data.MaterialImport / MaterialFields / MaterialExclusions / MaterialCapabilities (4/4, 4402 ассета = CSV) | run-20261119-155224 |
| CR4 три монстра | Game.Creature.DevourerFight / ScorpionPatrol / YearnerAnchor | run-20261119-161353 (10/10) |
| CS3 презентация скоростей | Game.Magic.Presentation.ImpulseInstant / CastWindow / RitualInterrupt | run-20261119-161353 |
| WD0 игровое время | Game.World.GameTimeAdvances / DayNightCycle + Game.Creature.DropDaylightGameTime (3/3) | run-20261119-162646 (+162146 регрессия) |
| MAT-H2 фазы энтальпии | ReactionData.ContactHeatAddsEnergyOnce + Enthalpy non-contact + Profiles (19 тестов) | run-20261119-123121 |

### 2026-11-18 и ранее
| Гейт | Тесты | Лог/прогон |
|---|---|---|
| MAT-H1 энтальпия | Enthalpy suite + HeatSpreads + legacy Materials | run-20261118-094308 |
| CS1 лимиты каста | Game.Magic.CastLimits.BelowThreshold / AtCastThreshold / AtRitualThreshold / LongChain / CostTable (5/5) | Tests-20261116-131832 |
| CR1 определения | Game.Creature.DefinitionValid (11 канонических ID) | run-20261116-151157 |
| CR2 дропы | Game.Creature.DropChance / DropBlockedByConstraint | run-20261116-234500 |
| Data D4 RuneParity | Game.Data.RuneParity (44 ассета рун) | run-20261116-150821 |
| Data D2 reflection seed | 44 ERuneId, TrueName non-empty (без сборки, редактор был жив) | rune reseed log |
| P3 ввод рун | Game.Levels.RuneInputSingleBinding | run-20261116-112709 |
| Magic G4 CanonicalSpells | Game.Magic.CanonicalSpells | Tests-20261111-124849 |
| Magic G5 Progression | Game.Magic.Progression | Tests-20261111-125247 |
| Magic G6 SilentOne | Game.Magic.SilentOne | Tests-20261111-125936 |
| Materials M1 | Game.Materials.ThermalAccumulation | Tests-20261111-105715 |
| Materials M2 | Game.Materials.Dissipation | Tests-20261111-110245 |
| Materials M3 | Game.Materials.Transform | Tests-20261111-110800 |
| Materials M4 | Game.Materials.Profiles | Tests-20261111-111743 |
| Materials M5 | Game.Materials.MagicalConductivity | Tests-20261111-112927 |
| Materials M6 | Game.Materials.StrengthVsTemp | Tests-20261111-113503 |
| Levels L1 | Game.Levels.TestRoom | Tests-20261111-140445 |
| Levels L2 | Game.Levels.FractureIntegration | Tests-20261111-141850 |
| Levels L4 | Game.Levels.NPCStub | Tests-20261111-150010 |
| linkowner L2/L3 | Game.Runes.Capture.LinkOwnerRegistry | run-20261110-171949 |
| build-test G3 | Game.Runes.Capture.LinkOwnerRegistry | лог Success |
| Levels P1/P2/P4/P5 | живая инспекция + PIE-захваты (контентные фиксы: свет, меши, PlayerStart) | PIE-сессии 12.11, captures Saved/Screenshots/Monolith |

## B. Compile-only / размытый evidence (зелёные, но слабее)
| Гейт | Что подтверждено | Источник |
|---|---|---|
| Combat C1–C4 | Sword/Health/EnemyAI/RuneParkour — сборка зелёная | combat-gates.json (build-20261110-231615) |
| Magic G1 | EnvironmentModifier «verified previously» (без лога) | magic-gates.json |
| Magic G2/G3 | CastPipeline / RuneMatrix fracture path — сборка | magic-gates.json |
| INF-01/03/04/05/07/08/09 | GameplayTags/StatusEffect/Player/Enemy/RunePhysicalMaterial/MaterialRegistry/BodyBudget — компиляция | infrastructure-gates.json |
| build-test G1/G2 | сборка Succeeded | build-test-gates.json |
| Data D1/D3 | compile-only | data-gates.json |
| fix-crash G1/G2 | guard-логика / устаревший блокер снят (сборка зелёная) | fix-crash-gates.json |
| linkowner L1 | skip-guard removed | linkowner-gates.json |
| A1 CVD (20.11) | конфиг: ChaosVD по умолчанию + 3 debug-draw cvars (прибор, не тест) | DefaultEngine.ini, physics-gates.json |

## C. Legacy «pass» БЕЗ evidence — не авторитет для новых работ (§2)
| Файл | Гейты | Проблема |
|---|---|---|
| em-gates.json | EM1/EM2/EM3 | старые гейты EMTuning; EM осиротел (C0: MagneticField не пишется, ElectricPotential не читается); новая цепь Game.Physics.EM.* — отдельная, не прогнана |
| Physics/stellar-gates.json | S1–S5 | без evidence/имён тестов/логов; аудит F3: реальный StellarRuntime покрывает S1–S4, S5 не покрыт; 5 дефектов подтверждено |
| chem-gates.json | CHEM1–3 | без evidence |
| Runes/p3-gates.json | G1–G5 | без evidence |
| Materials/p4-gates.json | G1–G3 | без evidence |
| Casting/p5-gates.json | G1–G4 | остров Casting не вызывается из production (мастер-план §1.3) |

## Не зелёные (для контраста, на 20.11)
- **Fail**: B2 PlayRoomLoads/Materials/Monsters (комната не строится, lookup материалов).
- **Crash**: D1 FractureThreshold (фикстура без world context); D1 FragmentBound/TerrainUntouched не прогнаны.
- **Код зелёный, не прогнаны**: A2 AsyncTickStable, A3 Units×3, A4 Mass/Inertia/COM×4, C1 EM×7, B1 HUD×4, FI1 (в этом run).
- **Blocked-pending-human**: D4 DATA-1 (2 дизайн-вопроса). **Pending**: D5 ReimportParity (реимпорт 4402 + 208 имён).
- **Open**: WD1/WD2/WD3, C2/C3/D2/D3, T-E (E1–E8), планета.

## Итого
- Verified (A): ~40 гейтов/продуктов с точными прогонами (17 закрыто 19.11, 9 сегодня, остальные 10–18.11).
- Compile-only (B): ~18.
- Legacy без evidence (C): ~20 записей — требуют перепроверки при затрагивании, не считать закрытыми.
- Сегодня добавлено 9 verified + A1; 19 тестов скомпилированы и ждут rerun после паузы.