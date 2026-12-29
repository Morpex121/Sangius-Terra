# SPH-VERIFICATION · SPEC

Цель: независимо воспроизвести и расширить проверку SPH-границ OPUS-INDEPENDENT-RD-1.

Источник: `SOURCE/sph_verify.cpp` = копия `CLOUD-LAB-CAMPAIGN-1/packages/CL-001/SOURCE/sph_core_port.cpp`
(порт Opus `PROTOTYPES/sph_boundary/sph_boundary.cpp`) + аддитивные расширения:

| расширение | что делает |
|---|---|
| `GravityX`, `--tilt-deg` | наклон гравитации (наклонная поверхность); потенциал `m g (z cosθ − x sinθ)` |
| `BodyAccelX`, `--bodyaccel-x` | внешняя объёмная сила вдоль x |
| `BedVelX`, `--bedvel-x` | движущееся дно (замыкание к скорости ленты `v_b + (v−v_b)F`), учёт работы дна |
| `--viscosity` | переопределение вязкости |
| `--shift-cm` | сдвиг решётки (угол/стенка) |
| `--dump-pos` | финальные позиции для сравнения распределений |
| `SleptPotentialJ/SleptKineticJ` | энергия уснувших частиц (для аудита леджера) |
| `mode=slowmode2` | допустимое аналитическое продвижение: сдвиг позиций + гейты + откат |

Инварианты: критерии сна не изменены; baseline воспроизводит CL-001 бит-в-бит (40/472/78/7/150.004).

Тесты: `TESTS/run_sph_verification.py` — 8 групп: repro, equal_time, geometry, conditions,
viscosity, resolution, ledger, positions. Сырые данные: `RESULTS/sph_verification.json`,
сводка: `RESULTS/sph_summary.md`.

Ограничения: только CPU-порт; только AABB-стенки + наклон гравитации (не произвольные наклонные
стены); аналитический шаг — модель плёнки; UE/GPU NOT_RUN.
