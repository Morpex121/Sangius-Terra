# ДОРОЖНАЯ КАРТА — Этап 1: Вертикальный срез

> Цель: одна комната, где [Феу, Иса] ломает камень через термический шок.
> Обновлено: 2026-11-10 22:41 +05:00

---

## ФАЗА 0: Инфраструктура (координатор, 1.5 дня)

Кодер-инфра (координатор) делает всё один, без планировщиков. Это фундамент.

| ID | Компонент | Файлы | Время |
|---|---|---|---|
| INF-01 | GAS + GameplayTags в Build.cs, Config/DefaultGameplayTags.ini | Build.cs, Config/ | 2 ч |
| INF-03 | UStatusEffectComponent — обёртка над ASC | Combat/StatusEffectComponent.h/cpp | 1 ч |
| INF-04 | APlayerCharacter — ACharacter + Resonance + Loadout + Caster + Health + ASC + Camera | Characters/PlayerCharacter.h/cpp | 2 ч |
| INF-05 | AEnemyCharacter — ACharacter + Health + ASC + Mesh | Characters/EnemyCharacter.h/cpp | 1 ч |
| INF-07 | URunePhysicalMaterial : UPhysicalMaterial + 5 ассетов | Materials/RunePhysicalMaterial.h/cpp | 2 ч |
| INF-08 | URuneMaterialRegistrySubsystem — O(1) lookup материала по координате | Materials/MaterialRegistrySubsystem.h/cpp | 1 ч |
| INF-09 | URuneActiveBodyBudget — лимит 200 активных обломков | Runes/RuneActiveBodyBudget.h/cpp | 1 ч |

**Gate:** `infrastructure-gates.json` — сборка + все компоненты существуют и компилируются.

---

## ФАЗА 1: Материалы (Кодер-1, 7 часов)

Кодер-1 делает материальную систему полностью. Не зависит от ФАЗЫ 0 (только от INF-07 для ассетов).

| Шаг | ID | Описание | Файлы |
|---|---|---|---|
| 1 | MAT-01 | UMaterialStateComponent — живой материал на акторе | Materials/MaterialStateComponent.h/cpp |
| 2 | MAT-02 | Thermal accumulation + Newton cooling | (в MAT-01) |
| 3 | MAT-03 | Material transforms (wood→charcoal, stone→lava, water→ice, iron→rust) | Materials/MaterialTransform.h/cpp |
| 4 | MAT-04 | +8 профилей: Flesh, Crystal, Air, Ice, Lava, Charcoal, Glass, Bone | Materials/MaterialProfile.h (extend) |
| 5 | MAT-05 | Magical conductivity per material | Materials/MaterialProfile.h (extend) |
| 6 | MAT-06 | Strength vs temperature curves (brittleness, effective strength) | Materials/MaterialProfile.h (extend) |

**Владение:** `Source/Game/Materials/` — все файлы
**Запрещено трогать:** Runes/, Physics/, Combat/, Characters/

**Gate:** `materials-gates.json`
- M1: UMaterialStateComponent exists, compiles
- M2: Thermal accumulation test (5 casts → temperature accumulates, not resets)
- M3: Dissipation test (heated → cools to ambient over time)
- M4: Transform test (wood at 573K for 5s → charcoal)
- M5: Magical conductivity test (crystal > iron)
- M6: Strength vs temp test (hot iron softer than cold)

---

## ФАЗА 2: Магическое ядро (Кодер-2, ~5 часов)

Кодер-2 делает связку: input → loadout → caster → resonance → environment → fieldState. Зависит от ФАЗЫ 0 (APlayerCharacter).

| Шаг | ID | Описание | Файлы |
|---|---|---|---|
| 1 | MAG-01 | EnvironmentModifier — f(material, temp, gravity, humidity, magicBg, location) | Magic/EnvironmentModifier.h/cpp |
| 2 | MAG-02 | CastPipeline — связать input(1-5) → Loadout.AddSlot → Caster.CastAtCursor → Resonance.TrySpend → EnvironmentModifier × ApplyChain | Magic/CastPipeline.h/cpp |
| 3 | MAG-03 | 10 канонических заклинаний (4 импульса: Q/E/R/F + 2 паркур: C/V + 4 каста: 1-5→Q) | Magic/CanonicalSpells.h/cpp |
| 4 | MAG-04 | MagicProgression — открытие рун через эксперименты (DiscoveryProgress) | Magic/MagicProgression.h/cpp |
| 5 | MAG-05 | SilentOneEvent — пост-процесс + делегат при VoidEnergy > 5.0 | Magic/SilentOneEvent.h/cpp |

**Владение:** `Source/Game/Magic/` — все файлы
**Запрещено трогать:** Materials/, Combat/, Characters/, Runes/ (только чтение)

**Gate:** `magic-gates.json`
- G1: EnvironmentModifier exists, compiles, returns float multiplier
- G2: CastPipeline: 5 casts [Феу] → temperature accumulates (via MaterialStateComponent)
- G3: [Феу, Иса] → thermal shock > FractureThreshold → fracture
- G4: 10 canonical spells registered (4 impulse Q/E/R/F + 2 parkour C/V + 4 cast via 1-5→Q), TryInstantSpell("R") → Dash
- G5: MagicProgression: 10 casts of unknown rune → rune discovered
- G6: VoidEnergy > 5.0 → SilentOne event fires

---

## ФАЗА 3: Боевка (Кодер-3, ~5 часов)

Кодер-3 делает меч, парирование, HP, врага. Зависит от ФАЗЫ 0 (APlayerCharacter, AEnemyCharacter).

| Шаг | ID | Описание | Файлы |
|---|---|---|---|
| 1 | CMB-01 | SwordComponent — атака (ЛКМ trace), парирование (ПКМ, окно 0.5с) | Combat/SwordComponent.h/cpp |
| 2 | CMB-02 | HealthComponent extension — stagger on parry, death handling | Runes/HealthComponent.h/cpp (extend existing) |
| 3 | CMB-03 | EnemyComponent — базовый AI: detect → chase → attack → retreat | Combat/EnemyComponent.h/cpp |
| 4 | CMB-04 | RuneParkour — Райдо (dash), Феу (explosion jump) поверх input | Runes/RuneParkour.h/cpp |

**Владение:** `Source/Game/Combat/` (кроме StatusEffectComponent), `Source/Game/Runes/RuneParkour.h/cpp`
**Запрещено трогать:** Materials/, Magic/, Characters/, Runes/ (кроме RuneParkour и HealthComponent extension)

**Gate:** `combat-gates.json`
- C1: Sword attack trace hits actor with HealthComponent → damage
- C2: Parry in 0.5s window → attacker staggered, defender takes 50% less
- C3: Enemy AI: detects player within radius → chases → attacks → retreats at <30% HP
- C4: Райдо dash moves player 20m, costs 20 resonance
- C5: Феу explosion launches player 5m up, costs 15 resonance

---

## ФАЗА 4: Интеграция комнаты (Кодер-4, ~3 часа)

Кодер-4 связывает всё в тестовой комнате. Зависит от ФАЗ 1, 2, 3.

| Шаг | ID | Описание | Файлы |
|---|---|---|---|
| 1 | LVL-01 | TestRoomGameMode — spawn player + enemy + stone block + wood block | Levels/TestRoomGameMode.h/cpp |
| 2 | LVL-02 | [Феу, Иса] on stone → EnvironmentModifier × MaterialProfile → thermal shock → fracture | (интеграция в CastPipeline) |
| 3 | LVL-03 | Enemy in room → combat with sword + runes | (интеграция в TestRoomGameMode) |
| 4 | LVL-04 | NPC neutral → simple dialogue stub (not LLM) | NPC/BasicNPC.h/cpp |

**Владение:** `Source/Game/Levels/`, `Source/Game/NPC/`
**Запрещено трогать:** всё остальное (только чтение + вызов API)

**Gate:** `level-gates.json`
- L1: Player spawns with all components, can move and look
- L2: [Феу, Иса] on stone → fracture (debris spawns, stone disappears)
- L3: Enemy attacks player, player can parry and counter
- L4: NPC has interaction prompt, shows one line of text

---

## ПЕРЕКЛЮЧЕНИЕ ФАЗ (when to start each)

```
ФАЗА 0 (инфра) ──► ФАЗА 1 (материалы) ──┐
                  ──► ФАЗА 2 (магия)   ──┼──► ФАЗА 4 (интеграция)
                  ──► ФАЗА 3 (боёвка) ──┘
```

- ФАЗА 0: координатор один, ~1.5 дня
- ФАЗЫ 1, 2, 3: стартуют **параллельно** после ФАЗЫ 0, ~1 день
- ФАЗА 4: стартует после завершения ФАЗ 1, 2, 3, ~0.5 дня

**Итого: ~3 дня до играбельного вертикального среза.**

---

## РАЗДЕЛЕНИЕ ФАЙЛОВ (гарантия непересечения)

| Кодер | Владеет (write) | Читает (read-only) |
|---|---|---|
| INF (координатор) | Build.cs, Config/, Characters/, Combat/StatusEffectComponent, Materials/RunePhysicalMaterial, Materials/MaterialRegistrySubsystem, Runes/RuneActiveBodyBudget | всё |
| Кодер-1 (материалы) | Source/Game/Materials/ (кроме RunePhysicalMaterial, MaterialRegistrySubsystem) | Runes/FieldState.h, Physics/ChemTuning.h |
| Кодер-2 (магия) | Source/Game/Magic/ | Runes/ResonanceComponent, RuneCasterComponent, RuneLoadoutComponent, RuneMatrix, RuneEffects, FieldState, Materials/MaterialProfile.h |
| Кодер-3 (боёвка) | Source/Game/Combat/ (кроме StatusEffectComponent), Source/Game/Runes/RuneParkour.h/cpp, Source/Game/Runes/HealthComponent.h/cpp | Characters/, Runes/ (кроме RuneParkour и HealthComponent) |
| Кодер-4 (интеграция) | Source/Game/Levels/, Source/Game/NPC/ | всё (read-only) |

---

## РЕЦЕПТЫ (recipe YAML)

Каждый кодер = один recipe YAML с переключением по шагам внутри.
Gate-файл определяет прогресс: кодер читает gate, делает следующий незакрытый шаг, пишет evidence, обновляет gate.

### Рецепт Кодер-1: Материалы

Файл: `c1-materials.yaml`
Cron: `*/5 * * * *` (раз в 5 минут)
Gate: `Source/Game/Materials/materials-gates.json`

### Рецепт Кодер-2: Магия

Файл: `c2-magic.yaml`
Cron: `*/5 * * * *`
Gate: `Source/Game/Magic/magic-gates.json`

### Рецепт Кодер-3: Боевка

Файл: `c3-combat.yaml`
Cron: `*/5 * * * *`
Gate: `Source/Game/Combat/combat-gates.json`

### Рецепт Кодер-4: Интеграция

Файл: `c4-integration.yaml`
Cron: `*/5 * * * *`
Gate: `Source/Game/Levels/level-gates.json`
**Стартует только когда materials-gates, magic-gates, combat-gates все в status=done.**
