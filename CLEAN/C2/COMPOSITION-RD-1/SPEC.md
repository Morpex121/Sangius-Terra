# COMPOSITION-RD-1 · SPEC

Композиция пяти ядер кампании в один мир с единым энергетическим леджером (C++20, header-only):
`SOURCE/composition.hpp`, пространство имён `comp`.

## Состав (кто что даёт)
| пакет | роль в мире |
|---|---|
| UCT-CORE | `World::body` — жёсткое тело-поршень: масса, импульс, момент, инерция, внутренняя энергия = U флюида |
| THERMO | `World::ts` + `tp` — вода/пар/поршень; каналы `Q_in/Q_out/W_gas/W_ext/E_drag/E_stop/Q_stop` |
| ELECTROMAGNETIC-CORE | `World::circ` — последовательный RL-контур: источник → джоулево тепло → нагреватель флюида |
| ANALYTIC-ADVANCE | `World::sink` + `cool` (ньютоновское охлаждение стока) и `World::film` + `film_op` (вязкая плёнка: KE → внутренняя) |
| SCHEDULER (модель) | адаптивное разбиение кадра для термошага: CFL-предел по ходу поршня (≤2 % x на подшаг) + деление пополам при отказе |

## Мир (`comp::World`)
- `body` (UCT) — поршень: `mass = piston_mass`, `com = (x,0,0)`, `p = m_p·v`, `L = com×p`, `I = 0`,
  `internal_energy_J = ts.U`, `volume = A·x`;
- `ts/tp` (THERMO), `circ/Vsrc` (EM), `sink/cool`, `film/film_op` (AA);
- каналы мира (`comp::Channels`, накопительные):
  `E_source` (IN), `Q_joule` (внутр.), `Q_film` (внутр.), `Q_to_sink` (внутр.), `Q_env` (OUT),
  `W_ext`, `E_drag`, `E_stop` (OUT, со знаком), `Q_stop` (IN, внутр.),
  `heater_offered/heater_refused`, `cool_offered/cool_refused`.

## Энергия мира
`E = uct::totals({body}).energy_J + em::circuit_stored(circ) + sink.internal_energy_J + film.internal_energy_J + ½ m_film v²`
(`uct::totals` = внутренняя + кинетическая энергия тела = `ts.U + ½ m_p v²`).

## Замыкание мира
`ΔE = E_source − Q_env − W_ext − E_drag − E_stop + Q_stop` (`world_closure(w0, w)`).
Внутренние передачи (`Q_joule`, `Q_film`, `Q_to_sink`, `Q_stop`-часть) сокращаются и в формуле не участвуют.

## Кадр (`world_frame(w, dt)`)
1. `em::circuit_step(circ, dt, Vsrc)` → `E_source += dE_source`, `Q_joule += dE_joule`, `Q_heat = dE_joule`.
2. `aa::advance(film_op, film, dt, 1e-12)` → внутренняя энергия плёнки обнуляется и уходит в `Q_heat`
   (`Q_film += qf`).
3. Термошаг с адаптивным подшагом: `h_cfl = min(dt, 0.02·x/|v|)`, при отказе `h ← h/2`;
   подшаги идут до исчерпания `dt`; `Q_heater`, `Q_cool` распределяются пропорционально `h/dt`.
   Каналы thermo копятся в каналы мира; `r.Q_out` → `sink.internal_energy_J` (`Q_to_sink`).
4. Сток: `T = T_env + E_sink/(m c)`; `aa::advance(cool, sink, dt, 1e-12)` → `Q_env = sink.heat_to_env_J`.
   Если T вне окна Ньютона-охлаждения — охлаждение в этом кадре пропускается (`sink_refused`).
5. `sync_body(w)` — UCT-тело пересобирается из термо-состояния (один объект, без двойного счёта).

## Отказы и окна
- Термошаг, выводящий T из [T_min,T_max], отвергается атомарно; кадр пытается делить h пополам,
  при исчерпании — `ok=false, reason="thermo_stuck"`, состояние кадра не меняется, `refused_frames++`.
- Тепло, отклонённое ограничителями T_max/T_min, в энергию не входит (`heater_refused`, `cool_refused`).

## Что НЕ входит
Полной связанной физики нет: подсистемы обмениваются только явными скалярными каналами
(тепло, работа); поля, потоки массы, химия — вне композиции. См. LIMITATIONS.md.
