# CIRCUIT_FIELD_INTERFACE — интерфейс «цепь/контактный граф <-> локальный полевой патч»

Назначение: единый консервативный шов между lumped circuit/contact graph (MNA/сеть) и локальными
распределёнными патчами (EQS-проводник, тепловой/полевой патч). Валидировано CPU-моделями E13a/b,
E14, E02, E04 (raw/experiment_results.json).

## 1. Разделение владения

- Узел/граничный порт патча имеет один потенциал `V_port` и один входящий ток `I_port`.
- Граф владеет ветвями/источниками вне патча; патч владеет распределёнными ячейками/элементами.
- Граничный поток консервативен: `I_port` из графа == сумма потоков через граничные грани патча
  (E13a: relative mismatch 7.0e-15 <= 1e-8); мощность источника == сумма потерь в lumped R + патче
  (E13b: 1.68e-16 <= 1e-8).
- Никакого двойного владения полем: клетка принадлежит ровно одному уровню/патчу; разбиение
  континуально и не пересекается (E13f partition_ok).

## 2. Интерфейс данных (предложение)

```
FEmPort {
  stable_id; patch_id; patch_cell_face;
  V_port [V]; I_port_into_patch [A]; epoch/generation;
  area_m2; normal;
}
FEmPatchBoundary {
  port_ids[]; mode (Dirichlet V / Neumann I / contact resistance Rc);
  applied current [A]; potential [V];
}
FEmInterfaceLedger {
  charge_in_C; current_in_A; energy_in_J; energy_out_J; residual; generation;
}
```

Условия сопряжения:
- Dirichlet-порт: `V_patch(face)=V_port`, ток приходит как реакция графа.
- Neumann-порт: `J_n=I_port/area`, потенциал средний/контрольный.
- Контакт сопротивлением: рядное `Rc` (E02f), при этом Кирхгоф на внутренних узлах <=1e-8 scaled.
- Тепловой патч: источник `q(x)` [W/m3 или W/m2] распределяется интегрально по элементу;
  суммарная подведённая энергия = ledger источника; граничный поток тепла учитывается в ledger
  (E13e relative residual ~3e-15).

## 3. Adaptive representation

- Показатель ошибки: локальная ошибка интерполяции/кривизны; равновесие плотности шага
  `h(x) ~ sqrt(8 tol / |T''(x)|)` с floor; порог `hi_rel=4.5e-4*peak`, `lo_rel=1e-4*peak` (hysteresis).
- Порог переключения: смена mesh только если меняется число элементов >= min_change; при достижении
  cap — backlog/std::deferred, состояние не теряется; затем применяется (E13g deferred >=1).
- Консервативное перераспределение: интерполяция линейного FEM-поля + малая равномерная поправка
  для точного сохранения интегральной энергии (E13 remesh_energy_err ~7e-15 relative).
- Rollback: при ошибке remesh/переполнении сохраняется предыдущая mesh+state.
- Ошибки/границы: invalid sigma/eps -> статус; nonfinite -> отказ без мутации; disconnected graph ->
  gauge/reference или `SingularGraph`; nonconvergence -> `NotConverged` (не подменять clamp-ом).

## 4. Связь с механическим DTO (E08)

Электромеханический преобразователь отдаёт в SMS/Chaos `FEmForceImpulse { body_id, impulse_Ns,
work_J, epoch }`. Сила вычисляется из производной coenergy/энергии; back-EMF `-(L dI/dt + I dL/dx v)`;
замкнутый цикл не создаёт бесплатной работы (E08 closed_cycle_extra >= -tol). Поле/цепь не пишут
напрямую в физическое тело Chaos — только DTO через существующий канал импульсов.
