# Дорожная карта — Sangius Terra

> **АРХИВ, не план (2026-11-23).** «ЭТАП 1 ЗАВЕРШЁН 20/20» ниже — ложь:
> устаревшая оценка 2026-11-11; этап 1 не принят владельцем (PLAY1 0/12 до приёмки).
> Актуально: `Game/docs/STATUS.md` / `Game/docs/MASTER-PLAN.md`.

**Обновлено:** 2026-11-11 18:00
**Статус:** ЭТАП 1 (вертикальный срез) — **ЗАВЕРШЁН** (архивная запись, не верить)

---

## Сводка

```
ФАЗА 0  Infrastructure         [████████████████████] DONE   7/7 gates
ФАЗА 1  Вертикальный срез      [████████████████████] DONE  20/20 gates
                                    └─ Материалы  M1-M6  ✅ 6/6
                                    └─ Магия      G1-G6  ✅ 6/6
                                    └─ Боевка     C1-C4  ✅ 4/4
                                    └─ Интеграция L1-L4  ✅ 4/4
ФАЗА 2  Контент уровня         [░░░░░░░░░░░░░░░░░░░░] NEXT
```

**Итого пройдено гейтов:** 56 (включая 20 automation-тестов)

---

## Что реально работает сейчас

### Инфраструктура (ФАЗА 0) — DONE

| Gate | Описание | Артефакт |
|------|----------|----------|
| INF-01 | GameplayTags | `Build.cs`, `DefaultGameplayTags.ini` |
| INF-03 | StatusEffectComponent | `StatusEffectComponent.h/cpp` |
| INF-04 | PlayerCharacter | `PlayerCharacter.h/cpp` → `BP_PlayerCharacter` |
| INF-05 | EnemyCharacter | `EnemyCharacter.h/cpp` → `BP_EnemyCharacter` |
| INF-07 | RunePhysicalMaterial | `RunePhysicalMaterial.h/cpp` → `PM_*.uasset` |
| INF-08 | MaterialRegistrySubsystem | `MaterialRegistrySubsystem.h/cpp` |
| INF-09 | RuneActiveBodyBudget | `RuneActiveBodyBudget.h/cpp` |

---

### ФАЗА 1.1 — Материалы (M1–M6) ✅

Материалы живут, помнят тепло, превращаются.

| Gate | Что проверяет | Тест |
|------|---------------|------|
| M1 | Тепловое накопление | `Game.Materials.ThermalAccumulation` |
| M2 | Диссипация тепла | `Game.Materials.Dissipation` |
| M3 | Фазовые переходы: wood→charcoal, stone→lava, water→ice, iron→rust | `Game.Materials.Transform` |
| M4 | Профили материалов | `Game.Materials.Profiles` |
| M5 | Магическая проводимость | `Game.Materials.MagicalConductivity` |
| M6 | Прочность vs температура | `Game.Materials.StrengthVsTemp` |

**Ключевое:** `FMaterialProfile::ApplyFieldDelta` обновляет `Temperature_K`, `Phase`, `OxidationLevel`, `InternalEnergy_J`. Есть `MaterialReactions` (окисление, контактные реакции) и `ChemTuning` (константы).

---

### ФАЗА 1.2 — Магия (G1–G6) ✅

Резонанс как пропускная способность, не мана.

| Gate | Что проверяет | Тест |
|------|---------------|------|
| G1 | EnvironmentModifier | `Game.Magic.EnvModifier` |
| G2 | CastPipeline + adjusted provider | build verified |
| G3 | Термошок + fracture path | `RuneMatrix` + `SpawnFractureDebris` |
| G4 | 8 канонических заклинаний | `Game.Magic.CanonicalSpells` |
| G5 | Прогрессия (регенерация, перегрузка) | `Game.Magic.Progression` |
| G6 | Безмолвный (Void > 5.0) | `Game.Magic.SilentOne` |

**Ключевое:** `RuneCasterComponent` (21.7KB) — трассировка до курсора, `CastAtCursor()`, presentation (иконки, жесты, Niagara), бронь комнаты. `CastPipeline` (6.4KB) — перегрузка форвардится в EnvironmentModifier.

---

### ФАЗА 1.3 — Боевка (C1–C4) ✅

| Gate | Что проверяет | Артефакт |
|------|---------------|----------|
| C1 | Меч | `SwordComponent` |
| C2 | Health + stagger + делегаты | `HealthComponent` |
| C3 | AI врага (состояния) | `EnemyComponent` |
| C4 | Паркур по рунам | `RuneParkour` |

---

### ФАЗА 1.4 — Интеграция (L1–L4) ✅

**Вертикальный срез — комната работает целиком.**

| Gate | Тест | Что происходит |
|------|------|----------------|
| L1 | `Game.Levels.TestRoom` | PlayerStart + враг + камень + дерево спавнятся, GameMode = `TestRoomGameMode` |
| L2 | `Game.Levels.FractureIntegration` | **[Fehu, Isa]** по камню → термошок → порог разрушения → 27 voxel-ячеек разлетаются |
| L3 | `Game.Levels.CombatIntegration` | Враг преследует и атакует, меч наносит урон, парирование → stagger |
| L4 | `Game.Levels.NPCStub` | NPC спавнится, реагирует на 200uu, приветствие показывается |

---

## Ассеты (создано через Monolith MCP)

```
/Game/SangiusTerra/
├── Characters/
│   ├── BP_PlayerCharacter      (parent: PlayerCharacter, Abstract → BP)
│   └── BP_EnemyCharacter       (parent: EnemyCharacter, Abstract → BP)
├── Materials/
│   ├── M_Stone   → PhysMaterial = PM_Stone
│   ├── M_Wood    → PhysMaterial = PM_Wood
│   ├── M_Metal   → PhysMaterial = PM_Metal
│   ├── M_Water   → PhysMaterial = PM_Water
│   ├── PM_Stone  (Stone:  2600 kg/m³, 840 J/kgK, mp 1700K)
│   ├── PM_Wood   (Wood:   600 kg/m³, 1700 J/kgK, flammable, mp 573K)
│   ├── PM_Metal  (Iron:   7874 kg/m³, 449 J/kgK, σ=1.0, magnetic, mp 1811K)
│   ├── PM_Water  (Water:  1000 kg/m³, 4186 J/kgK, mp 273.15K)
│   └── PM_Copper (Copper: 8960 kg/m³, σ=5.8, mp 1357K)
└── Maps/
    └── L_TestRoom  (GameMode=TestRoomGameMode, 1 PlayerStart, enemy+2 blocks+NPC)
```

---

## ФАЗА 2 — Контент уровня [NEXT]

Следующий этап — превратить тестовую комнату в игру.

| Направление | Задачи |
|-------------|--------|
| **Уровень** | Построить комнату (BSP/StaticMesh), освещение, NavMeshBoundsVolume + бейкинг |
| **Враги** | 3 точки спавна, патрулирование (BT), респавн через 30 сек |
| **Квест** | `UQuestComponent`: Start → UpdateProgress → Complete. Квест "убей 3 демона" |
| **NPC** | `BasicNPC::OnInteract` → диалог → Accept → старт квеста |
| **UI** | Quest Log, Health Bar, Resonance Bar, Level Complete |
| **Win** | Все враги убиты → NPC благодарит → награда → Level Complete |

**Срок:** 5–7 дней

---

## Известные долги

| # | Долг | Приоритет |
|---|------|-----------|
| 1 | `L_TestRoom` не имеет геометрии — только спавн акторов | Высокий (Ф2) |
| 2 | `BlockMaterial` (EMaterialType) не пишется через MCP `author_map_settings` — только C++/Editor | Средний |
| 3 | В `L_TestRoom` задвоились акторы (`RuneVoxelBlock0..3`) после повторного author_map_settings | Низкий — чистить в Ф2 |
| 4 | `M_Copper` материала в проекте нет, есть только `PM_Copper` | Низкий |
| 5 | Wildcard `-Tests "Game.X.*"` не работает — всегда указывать точные имена | Инфра (уже учтено в рецептах) |
| 6 | `GameplayAbilities` в `Game.uproject` не объявлен, хотя модуль на него зависит | Низкий (warning) |

---

## Поток фаз

```mermaid
graph TD
    F0[ФАЗА 0: Infrastructure ✅] --> F1[ФАЗА 1: Вертикальный срез ✅]
    F1 --> F2[ФАЗА 2: Контент уровня]
    style F0 fill:#4ade80
    style F1 fill:#4ade80
    style F2 fill:#fbbf24
```

---

## Связанные документы

- `docs/IMPLEMENTATION-PLAN.md` — детальный план по шагам
- `docs/PROJECT-TRACKER.md` — трекер слотов и статусов
- `docs/INFRASTRUCTURE-ANALYSIS.md` — аудит инфраструктуры UE5
- `Game/Source/Game/*-gates.json` — machine-readable статус гейтов

---

*Roadmap v2.0 — 2026-11-11*
