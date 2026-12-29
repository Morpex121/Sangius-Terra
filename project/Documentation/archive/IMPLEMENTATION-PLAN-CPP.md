# SANGIUS TERRA — План реализации C++

> **АРХИВ, не план (2026-11-23).** Актуальное состояние — `Game/docs/STATUS.md`,
> актуальный план и реестр отложенного — `Game/docs/MASTER-PLAN.md` (§11).

Обновлён: 2026-11-16
Основание: `docs/CANON.md` (единственный авторитет)
Назначение: что писать в C++, в каком порядке, с какими тестами

---

## 0. Принципы этого плана

1. **Порядок по зависимостям, не по важности.** Нельзя делать меню цепочек
   раньше, чем каст знает свою скорость.
2. **Каждый пункт заканчивается тестом.** Пункт без автоматического теста не
   считается выполненным.
3. **Один писатель на файл.** Параллельные кодеры не касаются одних файлов.
4. **Сначала данные, потом логика, потом визуал.** Визуал всегда последний.
5. **Если что-то не работает 3 попытки — читать документацию движка, а не
   кодить обход.**

---

## 1. Готово

| Что | Файлы | Доказательство |
|---|---|---|
| Пороги каста и лимиты цепочки | `Runes/RuneCastSpeed.h` | 5 тестов `Game.Magic.CastLimits.*` |
| `GetCastLimits()` в резонансе | `Runes/ResonanceComponent.*` | тест проходит |
| Лимит цепочки из резонанса | `Runes/RuneLoadoutComponent.*` | `GetMaxChainLength()` |
| Материалы: 4402 | `docs/data/materials.csv` | пайплайн зелёный |
| Ассеты: 4400 из 4402 | `Content/SangiusTerra/Data/Materials/` | синхронизировано |
| Вертикальный срез | `Levels/` | [Fehu,Isa] ломает камень |

---

## 2. Фаза CS: скорости каста (продолжение)

### CS2 — цена каста в кастере

**Файлы:** `Runes/RuneCasterComponent.h/.cpp`

**Что делать.**

```cpp
// в CastAtCursor, после ValidateChain и до применения эффекта:
const FRuneCastLimits Limits = Resonance->GetCastLimits();
const ECastSpeed Speed = RuneCastSpeed::ResolveSpeed(Chain.Num(), Limits);
if (Speed == ECastSpeed::None)
{
    // цепочка длиннее, чем позволяет резонанс: показать сообщение, не тратить
    OnCastRejected.Broadcast(EResonanceRejection::ChainTooLong);
    return false;
}
const FCastCost Cost = RuneCastSpeed::MakeCost(Speed);
```

**Куда идёт Void.** `Resonance->AddVoidEnergy(Cost.VoidPerRune * Chain.Num())`.
Если `Cost.bZeroesResonance` — после успешного каста обнулить канал
(`Resonance->ZeroChannel()`).

**Куда идёт скорость.** Новый член `LastCastSpeed` (`ECastSpeed`), плюс
`UFUNCTION(BlueprintPure) ECastSpeed GetLastCastSpeed() const`. Он нужен
презентации (CS3) и меню (CS4).

**Тесты.**
- `Game.Magic.CastSpeed.Resolve` — цепочка 3 руны при резонансе 250 даёт
  `Impulse`, не `Cast`
- `Game.Magic.CastSpeed.RejectsLong` — цепочка 6 рун при резонансе 150
  отклоняется, резонанс не тратится
- `Game.Magic.CastSpeed.RitualZeroes` — ритуал обнуляет канал
- `Game.Magic.CastSpeed.VoidAccounting` — 10 рун каста добавляют 0.20 Void

**Время:** 3–4 часа.

---

### CS3 — презентация по скорости

**Файлы:** `Runes/RuneCasterComponent.cpp`, новый
`Magic/CastPresentationComponent.h/.cpp`

**Зачем отдельный компонент.** Сейчас всё в кастере, он уже 21 КБ. Анимация,
звук и задержка — отдельная ответственность.

**Три профиля.**

| Скорость | Длительность | Прерываемость | Что видно |
|---|---|---|---|
| Impulse | 0 с | — | вспышка руны, звук щелчка |
| Cast | 0.4 с | первые 0.15 с | жест руки, свечение цепочки |
| Ritual | 2.5 с | полностью, откат 50% | круг на земле, рост свечения |

**Прерывание.** Ритуал прерывается уроном. При прерывании: резонанс
возвращается на 50%, Void **не** тратится (ритуал не завершён).

**Тесты.**
- `Game.Magic.Presentation.ImpulseInstant` — задержка 0
- `Game.Magic.Presentation.CastWindow` — прерывание в первые 0.15 с даёт полный
  возврат
- `Game.Magic.Presentation.RitualInterrupt` — урон во время ритуала даёт 50%
  возврата и 0 Void

**Время:** 4–5 часов.

---

### CS4 — меню цепочек 5×3

**Файлы:** `UI/ChainBuilderWidget.h/.cpp` (новый), `UI/ChainBuilderSlot.h`

**Что внутри.**

Сетка 15 ячеек (5 колонок × 3 ряда). Каждая ячейка: слот 1–5, повторённый
трижды, потому что цепочка может содержать одну руну несколько раз подряд.

**Левая панель:** список известных рун (`KnownRunes` из прогрессии), выбор по клику.
**Центр:** сетка 5×3, порядок применения — слева направо, сверху вниз.
**Правая панель:** предпросмотр.

```
Temperature    1200 K → 3000 K
Entropy        0.35
Void           +0.55  (11 рун, ритуал)
ThermalShock   1750
Fracture       ДА (гранит, порог 1400)
```

**Правила.**
- Открывается на Tab только если `GetCastLimits().bChainMenuUnlocked`
- Пока открыто: `bAimBlocked = true` (нельзя кастовать в цель), движение работает
- Кнопка «Применить» доступна только если `ResolveSpeed() != None`
- Пустые ячейки игнорируются, цепочка усекается до последней заполненной

**Тесты.**
- `Game.UI.ChainBuilder.LockedBelow200` — на 150 резонансе меню не открывается
- `Game.UI.ChainBuilder.FifteenSlots` — 15 заполненных ячеек дают цепочку из 15
- `Game.UI.ChainBuilder.PreviewMatchesApply` — предпросмотр `PreviewFieldState()`
  совпадает с полем после применения
- `Game.UI.ChainBuilder.BlocksAim` — при открытом меню каст в курсор отклоняется

**Время:** 6–8 часов (UGUI, самый долгий пункт фазы).

---

## 3. Фаза CR: бестиарий в код

### CR1 — `FCreatureDefinition`

**Файлы:** `CreatureData.h/.cpp`, `CreatureDataRegistry.h/.cpp` (новые, папка
`Source/Game/Creature/`)

```cpp
UENUM(BlueprintType)
enum class ECreatureOrigin : uint8
{
    Natural, Magical, Artificial, Distorted, Symbiotic
};

USTRUCT(BlueprintType)
struct FCreatureDrop
{
    UPROPERTY(EditAnywhere) FName MaterialId;
    UPROPERTY(EditAnywhere) float Chance = 1.f;
    UPROPERTY(EditAnywhere) int32 MinCount = 1;
    UPROPERTY(EditAnywhere) int32 MaxCount = 1;
};

UCLASS(BlueprintType)
class GAME_API UCreaveryDefinition : public UPrimaryDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere) FName CreatureId;
    UPROPERTY(EditAnywhere) FText DisplayName;
    UPROPERTY(EditAnywhere) ECreatureOrigin Origin;
    UPROPERTY(EditAnywhere) TArray<FCreatureDrop> Drops;
    UPROPERTY(EditAnywhere) TMap<EElement, float> Resistance;
    UPROPERTY(EditAnywhere) bool bUnkillable = false;
    UPROPERTY(EditAnywhere) bool bDialogueInCombat = false;
    UPROPERTY(EditAnywhere) bool bEcologicalKeystone = false;
    UPROPERTY(EditAnywhere) FName EcologicalEffectOnDeath;
};
```

**Тесты.** `Game.Creature.DefinitionValid` — все 15 существ из бестиария имеют
определение, ни у одного нет пустого `CreatureId`.

**Время:** 2 часа.

---

### CR2 — дроп при смерти

**Файлы:** `Creature/CreatureDropComponent.h/.cpp`

**Механика.** Подписывается на `OnDeath` у `UHealthComponent`. При смерти
перебирает `Drops`, для каждого бросает `Chance`, создаёт предметы.

**Правило материала.** Если у материала `ProcessingConstraint` требует магии
(например `RequiresIsa` для Слёзного Серебра), выпадение без соответствующей
руны у убийцы **понижается**: вместо целого куска выпадает «сырой» вариант с
пониженной `aff`. Это связывает крафт с боем.

**Тесты.** `Game.Creature.DropChance` (статистика на 1000 прогонов),
`Game.Creature.DropBlockedByConstraint`.

**Время:** 2 часа.

---

### CR3 — экологические последствия

**Файлы:** `Creature/EcologicalEffectSubsystem.h/.cpp`

**Что делает.** При смерти существа с `bEcologicalKeystone` и
`EcologicalEffectOnDeath` применяет эффект к зоне: меняет материалы почвы в
радиусе, гасит или разжигает `MagicBackground`.

Примеры: Пожиратель оставляет соль (`Soil` → `SaltPanSoil`), Хранитель Рощи
не умирает, а уходит (нет эффекта).

**Тесты.** `Game.Creature.EcologicalSalt` — после смерти Пожирателя почва в
радиусе 20 м меняет тип.

**Время:** 3 часа.

---

### CR4 — три работающих монстра

**Не 15.** Сначала три, чтобы проверить каркас:

| Монстр | Почему он | Сложность AI |
|---|---|---|
| Пустоцветный Пожиратель | экологический ключ, статичный | простая: стоит, бьёт в радиусе |
| Склепный Скорпион | стреляет, двигается | средняя: патруль + дальняя атака |
| Страждующий | не бьётся, требует решения | особая: аура + якорь |

**Тесты.** `Game.Creature.DevourerFight`, `Game.Creature.ScorpionPatrol`,
`Game.Creature.YearnerAnchor`.

**Время:** 10–12 часов.

---

## 4. Фаза AI: экосистема врагов

### AI1 — восприятие

`UAIPerceptionComponent`: зрение (конус 60°, 800 uu), слух (радиус 400 uu).
Никакого глобального знания о игроке — враг не знает, где игрок, пока не увидит.

**Тест.** `Game.AI.PerceptionNoOmniscience` — враг за стеной не замечает игрока.

**Время:** 3 часа.

### AI2 — лагерь, сон, еда

`UCreatureScheduleComponent`: распорядок по игровому времени. Днём патруль или
охота, ночью сон (уязвимость ×2), голод раз в 4 часа (без еды урон
`Resistance` падает).

**Тест.** `Game.AI.ScheduleSleeps` — в 02:00 враг в состоянии сна.

**Время:** 5 часов.

### AI3 — страх и отступление

Порог HP 30% → попытка отойти. Если врагов рядом больше трёх — не отступает.
Если союзник погиб рядом — `bEnraged` (урон +20%).

**Тест.** `Game.AI.RetreatAt30Percent`.

**Время:** 3 часа.

### AI4 — войны фракций

Два лагеря рядом → патрули вступают в бой друг с другом, а не с игроком.
Игрок может наблюдать или вмешаться.

**Тест.** `Game.AI.FactionWar`.

**Время:** 6 часов.

---

## 5. Фаза FI: полевые взаимодействия

### FI1 — накопление тепла между объектами

Сейчас `UMaterialStateComponent` считает нагрев только от каста. Нужно
распространение: горячий камень нагревает соседний в радиусе 2 м со
скоростью, зависящей от `kth` обоих.

**Файлы:** `Materials/ThermalPropagationSubsystem.h/.cpp`

**Тест.** `Game.Materials.HeatSpreads` — камень при 900 K нагревает соседний до
>400 K за 10 с.

**Время:** 4 часа.

### FI2 — химические реакции на контакте

`MaterialReactions` уже умеет окисление и горение. Нужно вызывать её при
контакте тел, а не только при касте.

**Тест.** `Game.Materials.ContactOxidation`.

**Время:** 3 часа.

### FI3 — распространение огня

Горючий материал рядом с горячим (>450 K) воспламеняется. Огонь
распространяется по цепочке, гаснет без топлива.

**Тест.** `Game.Materials.FireSpreads`.

**Время:** 5 часов.

---

## 6. Фаза PA: патрулирование и паркур

### PA1 — паркур на рунах

Уже есть `RuneParkour` (рывок, взрыв-прыжок). Нужно: притяжение Гебо к точке
поверхности и телепорт Эфира через стену (с проверкой, что за стеной есть место).

**Тест.** `Game.Parkour.GrappleAttaches`, `Game.Parkour.TeleportThroughWall`.

**Время:** 4 часа.

### PA2 — вертикальные уровни

Тестовая комната в три яруса: пол, платформа 3 м, платформа 6 м. Проверить, что
паркур позволяет добраться, а обычный прыжок — нет.

**Тест.** `Game.Parkour.ReachesThirdTier`.

**Время:** 3 часа.

---

## 7. Фаза WD: мир и данные

### WD1 — биомы как данные

`UContinentBiomeData` (тип уже описан в `PLANET-PLAN.md`), 7 ассетов по
континентам. Смена ассета меняет генерацию без перекомпиляции.

**Время:** 4 часа.

### WD2 — распределение ресурсов

`UResourceDistributionData`: плотность жил по континентам (раздел 22
таксономии). PCG читает.

**Время:** 3 часа.

### WD3 — персистентность зоны

`UZoneStateSubsystem`: помнит изменения (разрушенные воксели, убитые враги,
сдвинутые предметы). Сохранение в JSON на диск.

**Тест.** `Game.World.ZoneRemembers` — разрушить блок, перезагрузить, блок
остаётся разрушенным.

**Время:** 8 часов.

---

## 8. Фаза PL: планета (после всего выше)

Порядок из `PLANET-PLAN.md`: A floating origin → B куб-сфера → C стриминг →
D рельеф → E дыры → F биомы.

**Не начинать**, пока WD3 не сделан: без персистентности планета бессмысленна.

**Первое, что нужно:** spike на сфере R = 200 м с радиальной гравитацией и
ребейзингом. Один день. Если физика дрожит — вся архитектура меняется.

---

## 9. Сводка по времени

| Фаза | Часов | Что даёт |
|---|---|---|
| CS (скорости каста) | 13–17 | магия ощущается как магия |
| CR (бестиарий) | 17–19 | мир живой, монстры есть |
| AI (экосистема) | 17 | враги ведут себя как существа |
| FI (поля) | 12 | материя взаимодействует сама |
| PA (паркур) | 7 | движение как в Sekiro |
| WD (мир) | 15 | данные вместо хардкода |
| PL (планета) | 80+ | открытый мир |
| **До планеты** | **81–87** | полноценный вертикальный срез |

При 4 параллельных кодерах и 6-часовом рабочем дне: **около 5 дней** до
планеты, если задачи нарезаны правильно.

---

## 10. Нарезка для кодеров

| Кодер | Владеет | Фазы | Зависит от |
|---|---|---|---|
| C8 | `Runes/RuneCasterComponent.*`, `Magic/CastPresentation*` | CS2, CS3 | — |
| C9 | `UI/ChainBuilder*` | CS4 | C8 (нужен `GetLastCastSpeed`) |
| C10 | `Creature/*` | CR1–CR4 | — |
| C11 | `Materials/Thermal*`, `Materials/Reaction*` | FI1–FI3 | — |
| C12 | `Creature/Schedule*`, `AI/*` | AI1–AI4 | C10 (нужны определения) |
| C13 | `Levels/*`, паркур | PA1, PA2 | — |
| C14 | `World/*`, `Data/Biome*` | WD1–WD3 | — |

**Файлы не пересекаются.** C8 и C9 связаны, но C9 читает `GetLastCastSpeed()`,
который C8 только объявляет — объявить контракт заранее, реализовать позже.

---

## 11. Что НЕ делать сейчас

- Compute shaders для полей — только после WD3
- LLM для NPC — только после AI4
- Полный бестиарий (12 оставшихся монстров) — после CR4
- 15 скоростей каста вместо трёх — нет
- Процедурная генерация мира — только в фазе PL

---

## 12. Открытые вопросы, требующие решения человека

1. **Пороги каста 100/200/400** — оставляем или тянем до 100/250/600?
   Решено: оставить.
2. **Меню 5×3** — решено: сетка.
3. **Ритуал в бою** — разрешать с прерыванием по урону, или только вне боя?
4. **Kровь Дракона** — как «пробуждается»? Условие, предмет, сюжетное событие?
5. **Забвение навсегда** — потеря рун при длительном Эхе необратима?
