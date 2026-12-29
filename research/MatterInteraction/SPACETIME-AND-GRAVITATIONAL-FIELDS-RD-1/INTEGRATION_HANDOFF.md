# INTEGRATION_HANDOFF — GATE H (default-OFF, без активации runtime)

Всё ниже — проектные точки подключения и адаптеры default-OFF; никакой production-код не
изменён. Чужие контракты (WMS/WGS/ARS/SAR/AM/SPF/SMS/Water/Character) НЕ ратифицируются.

## 1. Ownership matrix (кто владеет чем)

| Область | Владелец (существующий/предлагаемый) | Источник истины | Нельзя |
|---|---|---|---|
| Календарь мира (дни) | `UGameTimeSubsystem` (`World/GameTimeSubsystem.*`) | `GameTimeSeconds` double | создавать второй GameTimeSubsystem |
| Локальные домены времени | новый `UStClockDomainService` (default-OFF) + существующие подсистемы через адаптер | `T, rate, tau, events, generation` | менять `TimeRatePairClock` semantics по умолчанию |
| Теплопроводность/контакты | `Materials/ThermalPropagationSubsystem.*`, `MaterialContactReactions.cpp` | текущие формулы + TimeRate | ломать Policy A |
| Stellar field | `URunePhysicsComponent` (`StellarField`) | `StellarField.TimeRate/GravityZ/...` | объявлять ОТО |
| Gravity wells | `AGravityWellActor` | gameplay параметры (Mu/Radius) | менять floor/caps без владельца |
| Runes/casts | `URuneEffectSolver`, `URuneCasterComponent`, `URuneMatrixComponent`, `URunePhysicsComponent` | `FFieldState`/`FRuneEffectPackage` | менять пары/тройки RuneMatrix (LOG-40) |
| Игрок/паркур | `URuneParkour`, `APlayerCharacter` | оба даша, double jump | добавлять иммунитеты/лимиты вместо физики |
| Rigid bodies/Chaos | `RuneFieldChaos::FController`, Chaos physics | SI в рунном слое | второй authoritative solver |
| WMS | `UWmsCopperRuntimeSubsystem` (copper-only) | WMS snapshot | менять схему без владельца; приписывать clock-поля |
| WGS | ветка WGS (read-only) | WGS contracts | ratify-ить/менять |
| ARS | `ARS/ArsSpatialPolicy.*` | spatial policy counters | путать TeleportThreshold с порталом |
| Warm water/SPH | Off (SPH stepping OFF) | — | включать SPH в этой задаче |
| Persistence | `UZoneStateSubsystem` (`World/*`) | zone slots + WMS records | менять формат без версии/миграции |
| Новые сервисы (field/clock/portal/topology) | `UStGravityFieldService`, `UStClockDomainService`, `UStPortalService`, `UStTopologyService` (default-OFF, proposed) | собственный snapshot с generation/version | быть вторым authoritative solver; активироваться по умолчанию |

## 2. Единицы, timestep, event ID, ledger

- Единицы: SI в ядре (m, s, kg, J, J/kg, s⁻²); UE cm только на boundary (`×100`).
- Timestep: механика — фиксированный шаг существующих подсистем/Chaos; локальные процессы —
  `dτ = r·dt` (Policy A) или отложенный перенос (Policy B); `dt>0` проверяется.
- Clock/epoch: `T` глобальный монотонный; `(domain_id, tau, generation)`; события
  `(T_event, domain_id, id)`; отказ при stale generation/дубле.
- Ledger: double; `event_id` exactly-once; `ExternalWorkLedger` для движущегося портала/
  движущегося источника; `Reservoir` для захвата; двойной депозит = отказ.
- Atomic commit: валидация на копии/плане, затем commit; ошибка → состояние битово неизменно;
  rollback (S09/S12/S15).
- Read-only snapshot: `FWmsCopperSnapshot` не расширять; новый snapshot версионированный.
- Migration: `SchemaVersion` + конвертер; отсутствующие поля → default (генерация = 1, rate=1,
  поля пусты), не выдумывать физику.
- Failure policy: отказ атомарный, лог, без частичной мутации; finite-check.
- Save/load: новые сервисы сериализуют `T, domains(r,tau,gen), events/fired/seq, поле
  primitives+gen, порталы (R,t,V_A,V_B,gen), граф (regions,edges,gen), ledger/reservoir`.
  Текущий `UZoneStateSubsystem` не знает этих полей — миграция через отдельный слот/версию,
  **не** править `ZoneSaveGame` в этой задаче.
- Dependency graph: RuneMatrix/RuneEffectSolver → RunePhysicsComponent/RuneCaster →
  {GravityFieldService, ClockDomainService, PortalService, TopologyService} → существующие
  Thermal/Material/Character/Chaos; Persistence читает snapshot сервисов. Никаких обратных
  зависимостей сервисов в RuneMatrix.

## 3. Patch points (реальные символы; НЕ редактировались)

| Точка | Файл/символ | Предлагаемый adapter (default-OFF) | Критерий включения | Откат |
|---|---|---|---|---|
| Гравитация руны | `URunePhysicsComponent::ApplyGravityStatus` (`RunePhysicsComponent.cpp:416`) | `TryApplyFieldGravity(Package.GravityDelta, Context)` → GravityFieldService; иначе старая ветка | флаг `St.SpacetimeFields=1` + unit/gate | флаг OFF → старый путь битово |
| Тяга well | `AGravityWellActor::Tick` (`GravityWellActor.cpp:271`) | query GravityFieldService primitives(center,μ,ε) вместо floor-цикла | тот же флаг + no gameplay regression | OFF → старый Tick |
| Локальное время | `RunePhysicsTuning::TimeRatePairClock` (`RunePhysicsTypes.h:66`) | ClockDomainService adapter: Policy A = min (совпадает), Policy B opt-in | флаг + ledger-гейт | OFF → min |
| ApplyTime | `URunePhysicsComponent::ApplyTime` (`RunePhysicsComponent.cpp:364`) | писать домен через ClockDomainService, сохранять в snapshot | флаг | OFF → CustomTimeDilation |
| Stellar | `TickStellarPhysics` (`RunePhysicsComponent.cpp:~700+`) | TimeRate в домен; захват через Reservoir ledger | флаг + energy ledger | OFF → старый |
| Портал | `URuneParkour::AetherTeleport` не менять; новый сервис | `UStPortalService::TryCross` (SO(3)+t, CCD, work ledger) | только Lab slice, default-OFF | удалить сервис/флаг |
| Persistence | `UZoneStateSubsystem::SaveZone/RestoreZoneEx` — не менять | новый подсистемный слот `StSpacetimeSnapshot` c версией | отдельный гейт | не сохранять → default |

## 4. План подключения Codex по этапам (с критериями и откатом)

Этап 0 (без runtime): портировать `SPACETIME_FIELDS_CORE.{h,cpp}` в изолированную static-lib
(НЕ в `Game.Build.cs`), собрать golden tests, прогнать на CI; `BUILD/TEST_CPP` станут известны.
Критерий: golden exit 0; откат — удалить lib.

Этап 1 (Lab slice #1, default-OFF): `UStGravityFieldService` (uniform + softened point; φ,a,T),
адаптер к `ApplyGravityStatus` и `AGravityWellActor` за флагом; UI/лог без изменения канона.
Критерий: S01/S04/S05 эквиваленты в C++ + регрессия существующих GravityWell тестов зелёная;
откат — флаг OFF.

Этап 2 (Lab slice #2): `UStClockDomainService` Policy A (min, битово совпадает) + snapshot;
затем Policy B opt-in для одного лабораторного домена. Критерий: S07/S08/S09 эквиваленты,
отсутствие бесплатной энергии, save/load replay; откат — выключить сервис.

Этап 3 (Lab slice #3): один парный rigid portal (static), CCD, work ledger; интеграция с
`UStGravityFieldService` и локальным доменом (S10/S14). Критерий: exactly-once, неизменная
масса/объекты; откат — сервис OFF.

Этап 4 (расширения, только после ревью): topology transactions, non-isometric chart, extreme
proxy; невыпуклая геометрия — отдельный проект. EM-интеграция — PROPOSED (ниже).

## 5. Минимальный TerraLab slice и расширенный вариант

Минимальный (первый): локальная произвольная гравитация (uniform + softened point, local up),
наблюдаемый приливный эффект (T + SMS proxy once), локальное замедление/остановка с явной
политикой границы (A default; B опционально), один парный rigid portal, измеряемые ledger и reset.
Расширенный (не активировать до проверки): non-isometric maps, topology rupture, extreme fields.

## 6. Поведение подсистем

| Подсистема | Поведение |
|---|---|
| AI | расписание по глобальному T; локальные домены не меняют AI, если не задано явно |
| Physics (Chaos) | механика в T; поля — через силы/импульсы с ledger; никаких сингулярностей |
| Thermal | локальные процессы в τ (dτ=r·dt); Policy A/B; энтальпия сохраняется |
| Chemistry/reaction | в τ; первый порядок/падение сходимости проверено (S08) |
| Fluid/SPH | deferred; production SPH OFF; в S09 движущаяся граница — не SPH |
| Crafting | не затрагивается; материалы каталога не расширяются |
| World economy | не затрагивается; WGS/WorldSim остаются владельцами регионов |
| Animation/audio | presentation-only; визуальная деформация ≠ физика; audio deferred |
| Persistence | версионированный snapshot сервисов; существующий ZoneState не ломать |
| Player | оба даша, double jump, свобода комбинаций; никаких иммунитетов; телепорт-блинк отдельно |
| Observer | видит границы как карты координат; решает только физика |

## 7. EM-интерфейс (PROPOSED, read-only ветка EM RD-1 на 7abb51be)

Не считать согласованным. Предложение: электромагнитные поля/заряды привязаны к домену
(frame ID, локальное τ), плотность заряда/тока преобразуются как 4-вектор потока в выбранной
карте (для affine `J'=AJ/|detA|`, для портала — поворот R и velocity transform с работой
источника); граничный обмен зарядом/энергией — через тот же ledger/event_id. Требует отдельного
совместного гейта с EM (не в этой задаче).

## 8. Что можно отложить без изменения фундаментального контракта

GPU/HLSL (design-only), full ОТО (не требуется), non-isometric maps, topology rupture,
невыпуклые 3D-объёмы, SPH/water coupling, EM integration, WMS/WGS schema extensions,
audio/animation, multi-portal networks beyond pair.
