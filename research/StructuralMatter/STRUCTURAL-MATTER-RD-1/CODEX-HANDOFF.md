# CODEX-HANDOFF.md — STRUCTURAL-MATTER-RD-1

База: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
Worktree: `C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-1` (ветка
`terralab/structural-matter-rd-1`). Рабочая папка исследования:
`Game/docs/STRUCTURAL-MATTER-RD-1/`. Production-код не менялся; UE/GPU/RHI **NOT_RUN**.

## 1. Что сделано и где лежит

- `SPEC.md` — замороженная спецификация тестов/допусков/oracle (V1→V2→V3, причины в
  SPEC-CHANGELOG; V1/V2-результаты сохранены).
- `METHOD-COMPARISON.md` — Gate A: семейства решателей vs представления геометрии, формулы
  SI, допущения, источники (реальные публикации), выбор двух кандидатов (FEM-F и PD-B) +
  CONTACT-R/ADAPT-G, непроверенное.
- `src/structural_rd/` — компактные CPU-прототипы: `fem.py`, `peridynamics.py`,
  `contact.py`, `adaptive.py`, `catalog.py`, `experiments.py`.
- `tests/test_oracles.py` — позитивные oracle-проверки каталога + mutation tests M1–M5.
- `results/` — сырые JSON (`all_results.json`, `gate_C*.json`, `<test_id>.json`),
  `mutations.json`, CSV (`*.csv`), графики (`plots/*.png`), лог (`run_log.txt`),
  `run_meta.json`.
- `REPORT.md` — сводка статусов/чисел, найденные ошибки спецификации и численные ловушки,
  открытые вопросы, следующий эксперимент.
- `STRUCTURAL-MATTER-CONTRACT-CANDIDATE.md` — Gate E proposal (WGS/SPF/AM/WMS/ARS/SAR/SPH),
  таблица existing/proposed/missing/blocked, владельцы/единицы/события/инварианты/тест-векторы.
- `OPEN-BLOCKERS.json` — открытые блокеры с точными пробелами.
- `manifest.json` — base/final SHA, хеши артефактов, среда, seed, команды, exit codes,
  статусы гейтов, scope/ограничения.

## 2. Как воспроизвести (из `Game/docs/STRUCTURAL-MATTER-RD-1/`)

```
python tools/run_all.py          # ~45 s CPU; пишет results/*, exit 0
python tests/test_oracles.py     # 6/6 PASS/CAUGHT, пишет results/mutations.json, exit 0
```

Требуется Python 3.14.7 / NumPy 2.5.2 / SciPy 1.18.1 / Matplotlib 3.11.2 / psutil 7.2.2.
UE/UBT/Editor/Monolith/GPU не требуются и не запускались.

## 3. Итог по гейтам (подробности/числа — REPORT.md и results/)

- C1: C1a PASS; C1b_beam_V2 PASS; C1b_tets_V1 **FAIL** (bending locking линейных тетров:
  ошибка 0.965/0.885/0.718, порядок 0.21 — метод/представление, не скрыто); C1c PASS.
- C2: C2a PASS (J2 точно); C2b PASS (brittle vs ductile, энерголеджер drifts ≤5.7e-6);
  C2c PASS (G_f зависит от dx/δ: разброс 33.7%, измерено).
- C3: C3a–C3d PASS (реакции/момент, удаление опоры, negative control+sweep, каскад до механизма).
- C4: C4a–C4e PASS (V3 oracle C4d); C4 phase/water **BLOCKED**.
- C5: C5a–C5e PASS (restitution/трение/отскок-повторный контакт/TOI/импульс-энергия).
- C6: C6a PASS (анизотропия ratio 3.06); C6b **BLOCKED** (первые разрывы у нагруженных
  границ, не у полости; PMB surface layer).
- D: D1–D4 PASS (инварианты/история/bounded microstate error, no strength restore, fracture
  matches fine, 50 циклов, cost).
- G: CPU scaling PASS; GPU/UE/RHI **NOT_RUN**.
- Mutations M1–M5: все CAUGHT.

## 4. Первый реальный UE-эксперимент (НЕ ЗАПУСКАТЬ без lease/разрешения)

Цель: потеря опоры в UE-срезе без изменения канона и без включения production SPH stepping.
1. Прочитать `Game/docs/NEXT.md`, `STATUS.md`, `CANON.md` §15, `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/*`
   и этот handoff; проверить `git status`/lease; не трогать чужие worktree.
2. Выбрать существующую тестовую сцену с конструкцией/рамой в TerraLab (или собрать
   offline-описание в существующем тестовом harness, не production-ассет): 3 независимые опоры,
   нагрузки, finite member strength; oracle из `results/gate_C3.json` (C3a–C3d):
   ΣRy=P_total, ΣM=0, альтернативный путь после удаления средней опоры, каскад ≥2 элементов
   с stress>limit и фиксацией механизма.
3. Зафиксировать исходное состояние/ревизию, параметры (E, σ_y/strength, units SI→UE cm),
   допустимые tolerance с учётом float/Chaos; замерять реакции/перемещения/время кадра и
   энерголеджер (W_ext, ΔK, U, диссипация, error). Проверить, что визуал (ARS, если доступен)
   не является физическим авторитетом и не меняет состояние.
4. Не включать production SPH stepping, не менять канон/конфиги/ассеты без решения владельца;
   при расхождении с offline oracle — STOP и записать evidence, не «чинить» тест ослаблением.
5. После эксперимента — независимое read-only ревью точного SHA; иначе `REVIEW_PENDING`.

## 5. Что НЕ доказано / не заявлять

- Не заявлять полноценную разрушаемость, физическую боёвку, production-интеграцию или
  готовность WMS/ARS/SAR/SPH по результатам CPU-прототипов.
- Не заявлять точное восстановление микросостояния после coarse-агрегации (только ошибка
  ≤ bounds + остаточная история); 2D adaptive (только 1D точный + 2D инвариантный тест) не
  проверен на деградацию формы.
- Не заявлять C6b rock cavity и C4 phase/water реализованными (BLOCKED).
- Не считать self-review независимой приёмкой.

## 6. Решения владельца, которые нужны до следующей работы

1. Выбор направления развития (FEM-F/контакт vs state-based PD/ghost boundary) — без
   объявления победителя по одному тесту.
2. Судьба кандидата контрактов (SMS/WGS/SPF/WMS/ARS/SAR/SPH) и приоритет открытых блокеров
   из `OPEN-BLOCKERS.json`.
3. Выделение UE-слота/lease и разрешение на первый эксперимент §4.
4. Назначение независимого read-only ревьюера финального SHA.
