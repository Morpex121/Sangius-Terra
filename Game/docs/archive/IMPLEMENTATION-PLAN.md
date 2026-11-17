# ПЛАН РЕАЛИЗАЦИИ — Этап 1: Вертикальный срез

> Цель: одна комната, где [Феу, Иса] ломает камень через термический шок.
> Игрок кастует руны → среда реагирует → камень разрушается.
> Обновлено: 2026-11-10 22:09 +05:00

---

## ЧТО УЖЕ ЕСТЬ (не делать заново)

| Компонент | Файл | Готовность |
|---|---|---|
| ResonanceComponent (throughput, growth 0.7, overload, void, dragon blood) | Runes/ResonanceComponent.h/cpp | ✅ полный, 163+5 тестов |
| Void Energy (0-10, рост, decay) | Runes/ResonanceComponent.h | ✅ VoidEnergy field + Recover() |
| 44 руны + effects + пары + тройки | Runes/RuneEffects.h, RuneMatrix.cpp | ✅ |
| FFieldState (13+ полей) | Runes/FieldState.h | ✅ |
| RuneCasterComponent (каст через pawn) | Runes/RuneCasterComponent.h/cpp | ✅ |
| RuneLoadoutComponent (слоты рун?) | Runes/RuneLoadoutComponent.h | ✅ проверить |
| Physics Room (fracture, contacts, SI) | Runes/RuneRoom*.cpp/h | ✅ |
| Materials (5 профилей + reactions) | Materials/MaterialProfile.h | ✅ |
| EM (Lorentz, Lightning, FieldClamp) | Physics/ | ✅ |
| Chemistry (oxidation, combustion) | Physics/ | ✅ |
| Enhanced Input bindings | Runes/RuneInput*.cpp | ✅ 5 IA_RuneSlot assets |
| Test Room maps | Content/SangiusTerra/Maps/ | ✅ L_TestRoom.umap |
| Material assets | Content/SangiusTerra/Materials/ | ✅ M_Stone, M_Wood, M_Metal, M_Water |
| Rune data table | Content/SangiusTerra/Runes/ | ✅ DT_Runes |

## ЧЕГО НЕТ (надо создать)

| ID | Компонент | Зависимость от | Новые файлы |
|---|---|---|---|
| M1 | EnvironmentModifier — f(материал, темп, гравитация, фон) | FieldState, MaterialProfile | Magic/EnvironmentModifier.h/cpp |
| M2 | CastPipeline — связать input (1-5) → Loadout.AddSlotToChain → Caster.CastAtCursor → Resonance.TrySpend → FieldState. Расширить существующее, не создавать заново. | ResonanceComponent, RuneCasterComponent, RuneLoadoutComponent, INPUT-01 | Magic/CastPipeline.h/cpp (тонкий слой) |
| M3 | CanonicalSpells — 8 фиксированных (Dash, Fireball, IceArmor...) | M2, ResonanceComponent | Magic/CanonicalSpells.h/cpp |
| M4 | MagicProgression — открытие рун через эксперименты | ResonanceComponent | Magic/MagicProgression.h/cpp |
| M5 | SilentOne event — при VoidEnergy > 5.0 | ResonanceComponent | Magic/SilentOneEvent.h/cpp |
| C1 | SwordComponent — атака (ЛКМ), парирование (ПКМ) | — | Combat/SwordComponent.h/cpp |
| C2 | HealthComponent — HP, урон, смерть | — | Combat/HealthComponent.h/cpp |
| C3 | EnemyComponent — базовый AI, атака | C1, C2 | Combat/EnemyComponent.h/cpp |
| C4 | RuneParkour — Райдо/Феу для движения | M2, INPUT-01 | Runes/RuneParkour.h/cpp |
| L1 | TestRoom gamemode — связать всё в комнате | M1-M5, C1-C4 | Levels/TestRoomGameMode.h/cpp |
| L2 | [Феу, Иса] → fracture integration | M1, M2, PHYS-03 | — (интеграция) |

## ПЛАН ЗАПУСКА (3 волны, параллельные где возможно)

### Волна 1: Магическое ядро (M1-M5) + Боевка (C1-C2)
**Параллельно:** M-группа и C-группа не пересекаются по файлам.

M-группа (1 планировщик):
- M1: EnvironmentModifier — одна функция, умножает эффект руны на свойства среды
- M2: SpellSlots — связывает input (клавиши 1-5) → ResonanceComponent.TrySpend → RuneMatrix.ApplyChain → обновление FieldState
- M3: CanonicalSpells — 8 фиксированных цепочек с фиксированной magnitude
- M4: MagicProgression — DiscoveryProgress TMap<ERune, float>, открытие при касте
- M5: SilentOne event — делегат при VoidEnergy > 5.0, пост-процесс эффект

C-группа (1 планировщик):
- C1: SwordComponent — collision shape, attack trace, parry window 0.5с
- C2: HealthComponent — HP, TakeDamage, OnDeath delegate

Gate: magic-gates.json (M1-M5), combat-gates.json (C1-C2)

### Волна 2: Враги + Паркур (C3-C4) — после Волны 1
- C3: EnemyComponent — AIController, behavior: chase → attack → retreat при low HP
- C4: RuneParkour — Райдо (dash), Феу (explosion jump), поверх input bindings

Gate: combat-gates.json (C3-C4)

### Волна 3: Интеграция (L1-L2) — после Волн 1+2
- L1: TestRoomGameMode — spawn игрока с Sword+Resonance+Loadout, врага, каменного блока
- L2: [Феу, Иса] на M_Stone → EnvironmentModifier × MaterialProfile → термический шок → fracture

Gate: level-gates.json (L1-L2)

## РАЗДЕЛЕНИЕ ФАЙЛОВ (для параллельных планировщиков)

M-группа владеет:
```
Source/Game/Magic/EnvironmentModifier.h/cpp
Source/Game/Magic/SpellSlots.h/cpp
Source/Game/Magic/CanonicalSpells.h/cpp
Source/Game/Magic/MagicProgression.h/cpp
Source/Game/Magic/SilentOneEvent.h/cpp
Source/Game/Magic/magic-gates.json
```

C-группа владеет:
```
Source/Game/Combat/SwordComponent.h/cpp
Source/Game/Combat/HealthComponent.h/cpp
Source/Game/Combat/EnemyComponent.h/cpp
Source/Game/Combat/combat-gates.json
Source/Game/Runes/RuneParkour.h/cpp
```

L-группа владеет (волна 3):
```
Source/Game/Levels/TestRoomGameMode.h/cpp
Source/Game/Levels/level-gates.json
```

Общие (только чтение, не редактировать):
```
Source/Game/Runes/ResonanceComponent.h/cpp
Source/Game/Runes/RuneMatrix.h/cpp
Source/Game/Runes/RuneEffects.h
Source/Game/Runes/FieldState.h
Source/Game/Runes/RuneCasterComponent.h/cpp
Source/Game/Runes/RuneInputRuntimeBindings.h/cpp
Source/Game/Materials/MaterialProfile.h
Source/Game/Runes/RunePhysicsComponent.h/cpp
```

## КЛЮЧЕВЫЕ РЕШЕНИЯ

1. **ResonanceComponent уже есть** — не создаем заново. SpellSlots вызывает TrySpend, Recover, GetVoidEnergy.
2. **RuneLoadoutComponent + RuneCasterComponent уже есть** — Loadout хранит Slots (TArray<ERuneId>) и PendingChain, Caster делает CastAtCursor(). M2 = тонкий слой: input bindings → Loadout.AddSlotToChain → Caster.CastAtCursor. Не создаём SpellSlots с нуля.
3. **GAS не нужен для M1-M5** — ResonanceComponent это UActorComponent, не GameplayAbility. Канонические заклинания = фиксированные цепочки рун, а не GAS abilities. GAS добавим позже для статусов (burning, frozen, poisoned).
4. **SilentOne — не босс, не NPC.** Это пост-процесс + audio + delegate. При VoidEnergy > 5.0: тёмный экран, глухой звук, OnSilentOneArrived delegate. Уход при VoidEnergy < 5.0.
5. **EnvironmentModifier — чистая функция.** `float GetEnvironmentModifier(FFieldState, FMaterialProfile, FVector)`. Не компонент, не UPROPERTY. Вызывается из SpellSlots перед применением эффекта.
6. **Тесты — обязательно.** Каждый M/C/L шаг имеет automation test. Gate только при RESULT=0.
