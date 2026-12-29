# SPH-ADAPTIVE-WORLD-WATER-RD-1 — итоговый отчёт (RU)

Классификация: **OFFLINE CPU-ONLY R&D пакет**; production-код, конфиги и ассеты не
менялись, production SPH stepping остаётся **OFF**, production-интеграции нет,
merge/push не выполнялись. Работали в отдельном worktree
`C:/Users/Hasee/Desktop/projekt/Game-SPH-ADAPTIVE-WATER-RD-1`, ветка
`terralab/sph-adaptive-world-water-rd-1`, база `master` @
`edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Чужие worktree (включая locked
`Game-UnifiedMatterCore` / `SPF-AM-UNIFIED-MATTER-CORE-1` и
`Game-CentralIntegration` с незакоммиченными изменениями Codex Alpha14) только
инвентаризированы read-only в `evidence/audit-current-state.json`.

Независимое ревью: **REVIEW_PENDING**. Локальный `PASS_SCOPED` не является приёмкой
владельца и не заменяет UE-автоматизацию/RHI.

## 1. Что уже существует (read-only аудит, `SPH-CURRENT-STATE.md`)

- `WaterSphCore.*`: CPU SPH (Poly6, Tait B=2000/γ=7, R0 common-H сила, tuned-lump
  вязкость, explicit kick-drift, CFL по `Hmax` один раз на шаг, box-граница с
  restitution 0.2 при closing speed >=100 cm/s, merge/split с аддитивным объёмом,
  REST wake/sleep/freeze/thaw ledger, latent ±m·350016 Дж).
- `FCore::Step` — диагностический: production-фасад `URuneShallowWaterSubsystem` его
  не вызывает; `bProbeWorldStep` — opt-in для тестов. Обычный мир держит воду как
  ленивый REST-объём (`StTerrainWaterBridge` `BuildWaterBodies` из chunk-дескрипторов,
  применяется только самый тяжёлый body, остальные считаются skipped), будит патч
  только по событиям (`WakeOnBody` >=50 cm/s, impact >=100 cm/s, field >=1000 Дж).
- GPU shallow-water Niagara (512²/2000 см) — визуальный/будильный слой, не связан с
  массово-тепловым ledger FCore; в `-nullrhi` не создаётся. GPU/RHI здесь **NOT_RUN**.
- Свойства: канонический CSV `Game/docs/data/materials.csv`, строка 3400 `id=Water`:
  density 1000, t_melt 273, t_boil 373, cp_solid 2217, cp_liquid 4217, cp_gas 2067,
  latent_fusion 350016, latent_vaporization 2350080, kth 0.6 (SHA-256 запинен).
  `MakeWaterProfile()` дрейфует (334000/2260000/2090/273.15) — открытый
  `PROPERTY_SOURCE_SPLIT`, здесь не использован как authority.
- WGS water shape **не ратифицирован** (только descriptor-only мост);
  WMS — copper-only v1, water provider отсутствует; ARS — визуальный слой, не
  физика; SAR — observe-only MEMORY/MB, без actuator; SMS ice load contract
  отсутствует (**BLOCKED**).

## 2. Что доказано офлайн (CPU Python/NumPy + независимые оракулы)

SPEC заморожен до экспериментов (`SPEC.md`, `evidence/spec-freeze.json`); все
пост-запусковые уточнения и старые значения сохранены в `SPEC-CHANGES.md`.
Повторяемость: `run_tests.py` — **18/18 self-tests, 9/9 mutations detected**, каждый
тест 3 повтора.

| Гейт | Статус | Ключевые факты (evidence) |
|---|---|---|
| B1 REST reservoir | PASS_SCOPED | p=ρgh ошибка ≤1e-12, скорость 0, surface std 0; roundtrip mass/энтальпии. |
| B2 SPH resting bath | **FAIL** | 27 зёрен, 120 кадров: mass drift 0, но vmax=11.45 см/с (>1), ошибка донного давления 87.6%, P∈[-202,331] Па. Known-red класс, без clamp/damping. |
| B3 SWE dam break dry bed | PASS_SCOPED | фин. nx=1600: L1=0.237% vs Ritter, front error 4.82% vs оракул на той же глубине; mass drift 0; независимый Rusanov L1=1.66%. |
| B4 SPH dam break (periodic-y adapter) | **FAIL** | t=0.06 с: front 2.91 см vs Ritter 11.89 см (**75.5% ошибка**), mass drift 0, утечки нет; плотность 784..1135 kg/m³, отрицательное поверхностное давление. |
| B5 orifice/tank | PASS_SCOPED | Torricelli height err 1.6e-15, mass closure 4.5e-16, energy balance 1.3e-15. |
| B6 obstacle 2D SWE | PASS_SCOPED | mass closure ~3e-16, blocked cells h=0, расход за препятствием ниже на 25.8% (front по порогу не сдвинулся). |
| B7 dry bed | PASS_SCOPED | min h≥0 (без масок), clamped 0. |
| B8 gravity change | PASS_SCOPED | g=9.81/3.71/1.62: vmax≤1e-12, uniform lake стоит. |
| B9 energy/work | PASS_SCOPED | SWE energy монотонно не растёт (dissipated 0.118 Дж); orifice balance ~1e-15; SPH defect 0.066 Дж явно записан. |
| B10 dt/resolution sweep | PASS_SCOPED | SWE L1 монотонно 1.76→0.92→0.47→0.237%; SPH dt sweep finite, mass drift 0. |
| B11 viscosity | PASS_SCOPED | изолированно (B=0): KE ratio 1.0/0.774/0.120 для μ=0/0.018/0.18; pressure-active μ=0 KE вырос ×146 — дефект записан. |
| C1 fixed wall | PASS_SCOPED | импульс частицы + стенки = 0 (0.024 и -0.024), closure 0. |
| C2 moving plate | PASS_SCOPED | 4 контакта, momentum closure 0, work 0.048 = ΔKE 0.0288 + diss 0.0192 (residual 0). |
| C3 Archimedes static | PASS_SCOPED | pressure integral = ρgV_sub ошибка ≤1e-12. |
| C4 rigid contact/torque | PASS_SCOPED (модель) | linear/angular closure 0, ω=0.157 рад/с; полная SPH-плавучесть — PARTIAL (см. B2). |
| C5 partition removal | PASS_SCOPED (synthetic) | wall mask removal, mass rel 0, правая масса 0→1.036; **NOT_SMS_FRACTURE**. |
| C6 thin wall/high speed | PASS_SCOPED | swept: 0 туннелей на 0.5..10 м/с; naive clamp: 3 туннеля (>=2 м/с); предел объяснён через dt·v vs wall+r, без игрового cap. |
| D1 50 refine/coarsen | PASS_SCOPED | mass/vol/H drift 0, momentum/COM 0, dissipated ledger 1.0 Дж, position error 1.85 см ≤ bound 16.3 см; скрытая копия не хранится. |
| D2 boundary flux both ways | PASS_SCOPED | closed tank: right->left 1.026, left->right 1.655 м³/м, mass closure 3.7e-16. |
| D3 wave + reflection | PASS_SCOPED (scope) | quiescent zone REST roundtrip: surface L1 2.2e-15, mass diff 0 vs uniform SWE; динамический active->rest во время волны запрещён by design (PARTIAL). |
| D4 moving-object activation | PASS_SCOPED | ниже порогов rest; выше — active; deactivate только после hold+cooldown; mass change 0. |
| D5 adjacent zones | PASS_SCOPED | соседи — coarse transition band, exclusive ownership, duplicate rejected, mass 0. |
| D6 unload/reload | PASS_SCOPED | active unload refused; quiescent aggregate: REST snapshot 320 B без particles; reload mass/H/volume/COM exact (COM err 0), воды не создано/не потеряно. |
| D7 RAM/bytes/CPU/neighbors | PASS_SCOPED | 216 частиц: active 13,414 B vs REST 335 B (×40), peak traced 15.5 МБ, 50 циклов ~9.1 с, neighbors avg 14.6/max 26; SAR только observe-only. |
| D8 SPH<->SWE | PASS_SCOPED | mass/H/Px exact 0; x-COM err 0.010=dx/2; потерянный y/z импульс [0.6,0.1] кг·м/с записан точно; hidden copy нет. |
| E1 freeze/thaw | PASS_SCOPED | momentum/KE preserved 0; latent ±700032 Дж = m·350016; H cycle residual 0. |
| E2 mixed phase/local freeze | PASS_SCOPED | T=Tm pinned, x_liquid=0.5; локальная заморозка half-mass, mass closure 1e-16. |
| E3 boil/condense | PASS_SCOPED | T=Tb pinned, x_vapor=0.5; latent Lv=2350080; H cycle residual ≤1e-9; pΔV записан; gas — 0-D scope. |
| E4 gas piston | PASS_SCOPED | isothermal/adiabatic work vs analytic ≤1e-6; Q=ΔU+W; НЕ SPH-вода. |
| E5 moving ice boundary | PASS_SCOPED (synthetic) | 1D enthalpy vs Neumann: calibration 0.093 клетки, holdout 0.095 клетки (допуск 3); синтетический материал, не игровые числа. |
| E6 rune channels | PASS_SCOPED (adapter) | AB/BA diff 0, sequential heat diff 0, latent two-half=one-shot=350016 Дж, gravity/time commute 0; resonance fixed 1.0 — PROPOSED_ADAPTER. |
| E7 ice load contract | **BLOCKED** | SMS structural/load contract отсутствует; enum-фаза не лёд. |
| F1–F5 persistence mock | PASS_SCOPED | save/load hash equal, replay equal; corrupt/truncated rejected; tx idempotent/conflict rejected; stale revision rejected; double owner rejected. |
| F6 WGS water shape | **BLOCKED** | не ратифицирован; candidate `awc.water.shape.v1` описан, не принят. |
| F7 WMS native persistence | **NOT_RUN** | mock ≠ native; copper-only scope не расширялся; WMS tree fragment IDs не тронуты. |
| G scaling/bench | PASS_SCOPED | `BENCHMARKS.csv`: SPH N=64/216/512 p50 1.79/18.7/92.2 мс, p95 2.35/26.4/134.9 мс, peak RAM 0.38/4.18/23.4 МБ; SWE N=200/800/3200 p50 1.02/5.57/69.8 мс; reservoir 1/10/100; adaptive 64/216. |

## 3. Что НЕ доказано / требует решения

- **SPH-модель не готова к реальному течению**: B2/B4 FAIL, плюс унаследованные
  SPH-B1..B5 (mixed-resolution, CFL Hmax, REST non-termination, R0 power defect,
  transition jump). Нужен выбор владельца (preflight-бандл OPT-M2+OPT-F1+CFL или
  diagnostics-only) и отдельный UE-слот; без этого производственный stepping не
  включается.
- **Свойства воды**: `PROPERTY_SOURCE_SPLIT` — выбрать единый authority
  (CSV/каталог) и поправить `MakeWaterProfile` (не в этом пакете).
- **WGS/WMS/ARS/SAR**: WGS water shape не ратифицирован; WMS provider/native
  persistence отсутствует; ARS не источник физики; SAR только observe-only
  MEMORY/MB. Mock-cold-restore/replay проверен только в прототипе.
- **SMS/лёд**: структурная прочность/контакт льда — **BLOCKED**, не заявлять
  SMS fracture PASS; синтетическое удаление перегородки — `NOT_SMS_FRACTURE`.
- **Газ**: только 0-D ideal-gas/enthalpy scope; пространственный перенос пара и
  конденсационный фронт не моделировались.
- **Адаптивность**: динамический active↔rest во время движущейся волны запрещён по
  дизайну (не quiescent); coarse-fine SWE coupling не реализован (D3 PARTIAL).
- **Полная SPH-плавучесть**: двусторонний контакт/торк/статический Архимед
  доказаны, но SPH-ванна B2 не засыпает → динамическая плавучесть PARTIAL.
- **UE/UBT/GameEditor automation, RHI/D3D12/GPU, FPS** — **NOT_RUN** (CPU-only
  мандат). Нужен эксклюзивный UE-слот для `GameEditor`, точных automation-имён и
  RHI-приёмки; offline-зеркало не заменяет UE-бинарник.
- **Независимое ревью** финального коммита — `REVIEW_PENDING`.

## 4. Предлагаемая последовательность интеграции (не выполнена) и rollback

0. Решение владельца по SPH-модели/CFL/REST и authority свойств воды + UE-слот.
1. **Изолированный бассейн**: REST volume + hydrostatic/orifice оракулы, default-OFF
   флаг; критерии B1/B5; rollback — удалить `docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/`.
2. **Двусторонний контакт**: rigid contact adapter за default-OFF флагом; критерии
   C1–C6 (включая swept thin wall); rollback — флаг off/atomic revert.
3. **Фазовая граница**: CSV authority + latent ledger + SMS load contract (или
   оставить лёд BLOCKED); критерии E1–E6; rollback — флаг off, ledger не терять.
4. **Адаптивный поток**: exclusive ownership, invariants, no hidden copy, activation
   hysteresis; критерии D1–D8 + RAM/bytes budget; rollback — флаг off, restore только
   на более новую ревизию.
5. **WGS/WMS**: ratified water shape + native provider + cold restore/replay;
   после контрактов/ревью; никогда не откатывать WMS durable state поверх новой
   ревизии/tombstone.

## 5. Артефакты

`REPORT.md`, `SPEC.md`, `SPEC-CHANGES.md`, `SPH-CURRENT-STATE.md`,
`ADAPTIVE-WATER-CONTRACT-CANDIDATE.md`, `PHASE-TRANSFER-MATRIX.csv`,
`BENCHMARKS.csv`, `REPRODUCE.md`, `OPEN-BLOCKERS.json`, `CODEX-HANDOFF.md`,
`manifest.json`; raw data в `evidence/` (+ `evidence/raw/`), тесты/прототип в `tools/`.
Точные SHA/блоб-хеши — в `manifest.json`; финальный SHA коммита — в handoff/ответе.
