# MODEL_COMPARISON — GATE C/F (сравнение подходов)

Критерии: одинаковая точность (бюджет ошибки), одинаковое физическое время и нагрузка;
результаты — Python CPU (НЕ C++/GPU timing), raw/S06.json и raw/perf.json.

## 1. Гравитация: N-body / приближения

| Подход | Сложность | Точность (наблюдение) | Память | Сильные стороны | Слабые/отказ | Вердикт для TerraLab |
|---|---|---|---|---|---|---|
| Direct O(N²) pairwise (sym) | O(N²) операций; NumPy-вектор. время растёт медленно (slope 1.21 в Python из-за bulk-векторизации) | точный (эталон) | O(N) streaming (peak 100 KB при N=512; без N²-матрицы) | эталон, 3-й закон Ньютона, малые N | N² при больших N; нельзя production-fallback без budget | эталон/малые активные области |
| Barnes–Hut octree θ=0.5 | O(N log N) узлов; в Python slope 1.53 (обвязка) | S03 N=64: p50 0.50%, p95 2.20%, max 6.43%; S06 N=256: p50 ~? p95 ~1.8% (см. raw); θ sweep 0.3 лучше | O(N) + дерево | хороший компромисс, детерминизм | Python-построение дорого; p95 растёт с N; max до 6% на близких парах | кандидат default для N>~512 c бюджетом |
| Particle-Mesh FFT (grid 16³, periodic) | O(N + G log G) | p50 25.9%, p95 79.9% на N=256 (периодические границы/self-force) | O(G³) | быстрый на плотных областей | большая ошибка на близких/граничных, периодика | только дальнее поле/крупный масштаб, не замена |
| Analytic primitives (uniform + softened point) | O(N·P) | машина ~1e-15 (суперпозиция <1e-12) | O(P)+N | идеально для рунных wells/поля | ограничено классом (нет произвольного N-body) | default для рунных полей (few primitives) |
| Аналитический дальний патч (монополь) | O(N) на запрос | p95 2.39%, max 2.71% при r≥4·R_box (S06 FAIL порога 1%) | O(N) | дёшево | монополь недостаточен; нужен квадруполь/выше | не включать до квадрупольного патча |
| Adaptive grid/dirty frontier | O(Δ) инкремент | cache invalidation меняет результат, инкремент 0.0036 c vs 0.039 c полный (x11) | O(N) | движущиеся источники | нужен generation/stale guard | кандидат для moving sources |

## 2. Интеграторы

| Интегратор | Порядок | Свойства | Наблюдение |
|---|---|---|---|
| Velocity Verlet (KDK) | 2 | симлектичен для консервативных сил, обратим | S02 E drift 2.44e-11 за 20 периодов; dt/2: 1.57e-12; S01 uniform exact 2.2e-14 m |
| Explicit Euler | 1 | несимлектичен | S02 E drift 0.333 (рост), в 1.37e10 раз хуже Verlet |
| Midpoint RK2 | 2 | не симлектичен, для jerk | S01 порядок 2.000, ошибка 8.95e-8 m |
| RK4 | 4 | точный на коротких шагах | S02 замыкание орбиты 4.1e-7 m; S14 энергия 3.3e-10 J; S13 capture 5.7e-8 |

Выбор: Velocity Verlet — основное ядро (симлектичность, дёшево); RK4 — короткие/переменные
куски (capture, portal split step); Midpoint не используется в production-кандидате кроме теста.

## 3. Часы/локальное время

| Подход | Плюсы | Минусы | Вердикт |
|---|---|---|---|
| GlobalTimeDilation (UE) | тривиально | глобально, ломает все таймеры, не локально | НЕ использовать как модель |
| CustomTimeDilation per actor (текущее `ApplyTime`) | per-actor Tick/animation | не замедляет Chaos интеграцию; нет scheduler | оставить как визуальный эффект |
| Pair-clock min(rA,rB) (production) | консервативно, совместимо | блокирует донора при rB=0 | Policy A default |
| Reservoir/backlog Policy B | донор не блокируется, exactly-once | нужен bounded queue/ID/generation | opt-in |
| Локальные координатные карты (portal graph) | жёсткие изометрии | только SO(3)+t; moving требует работы | Portal service (default-OFF) |

## 4. Пространство/топология

| Модель | Группа/инварианты | Применимость |
|---|---|---|
| Rigid portal SO(3)+t (static) | изометрия, E/p/L сохраняются | первый slice: один парный портал |
| Moving portal frames | `v'=R(v−V_A)+V_B`, W=ΔK в ledger | расширение после статического |
| Affine chart det≠0 | объём |det|, поток, градиент; active vs passive | расширенный, не активировать |
| Topology graph transactions | generation, cut/connect/transfer, rollback | расширенный; невыпуклый 3D OPEN |
| Nonconvex 3D volume | — | OPEN, не решено |

## 5. Полная численная ОТО (GRChombo/SpECTRE/Einstein Toolkit/AMReX)

Оценка: полная BSSN/ADM эволюция с AMR требует HPC-масштабов (сетки 10³–10⁴, тысячи шагов,
память/время на порядки выше бюджета RTX 3060 6GB / i5 10-го поколения / 32GB RAM);
лицензии AMReX/SpECTRE требуют файловой проверки, GRChombo BSD, Einstein Toolkit UNKNOWN.
Для первой альфы НЕ требуется и НЕ рекомендуется: брать только идеи (приливный тензор,
AMR/hysteresis, PM/tree), независимая реализация. Стоимость/риск: неприемлемы для runtime;
экстремальные поля — finite soft proxy (S13) с явной меткой FICTIONAL.
