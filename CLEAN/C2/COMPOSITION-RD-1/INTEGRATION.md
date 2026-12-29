# COMPOSITION-RD-1 · INTEGRATION

## Точка входа
`#include "composition.hpp"` при подключённых заголовках пяти ядер:
```
g++ -std=c++20 -O2 \
  -I COMPOSITION-RD-1/SOURCE -I UCT-CORE/SOURCE -I ANALYTIC-ADVANCE/SOURCE \
  -I THERMO/SOURCE -I ELECTROMAGNETIC-CORE/SOURCE ...
```

## Как встроить в общий цикл (без изменений production)
1. Один раз: `comp::World w = comp::make_world();` (или собрать вручную поля `tp/ts/circ/sink/film`).
2. На каждый кадр: `FrameReport r = comp::world_frame(w, dt_frame);`
   - `r.ok == false` → кадр не применён (состояние мира не изменено); проверить `r.reason`.
   - `r.substeps` — сколько термо-подшагов понадобилось (диагностика/бюджет).
3. Читать наружу: `w.ts` (T, x, v, m_v, m_l, U), `w.body` (UCT-состояние поршня),
   `w.ch` (все каналы мира), `w.circ` (I, q, E_joule), `w.sink`, `w.film`.
4. Задавать входы: `w.Vsrc` (напряжение источника), `w.Q_cool_offer` (Дж на кадр в охладитель),
   `w.film.vx`, `w.film.mass_kg = 0` (отключить плёнку).

## Инварианты, которые нужно сохранять при интеграции
- `sync_body(w)` вызывать после любого ручного изменения `w.ts`/`w.tp` (иначе тело разойдётся с термо).
- Не смешивать каналы: тепло в флюид приходит только как `Q_joule + Q_film` (или `Q_heater` извне),
  отвод — через `Q_to_sink`; `E_source/Q_env/W_ext/E_drag/E_stop/Q_stop` — внешние границы мира.
- Проверка после интеграции: `comp::world_closure(w_start, w_now) ≈ 0` (относительно E_source).

## Критерии приёмки (автоматические)
- `composition_tests` → 35/35 PASS, rc=0.
- `composition_mutation_test.py` → 15/15 KILLED.
- 3600 кадров: |world_closure| < 1e-9·E_source; худший кадр < 1e-9 отн.
- 36000 кадров: все кадры ok.

## Откат
Пассивный пакет: отключение = не вызывать `world_frame`; состояние мира остаётся как есть.
