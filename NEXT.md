# NEXT — 2027-01-01 (DeepSeek Stage 01-04 update)

Source commit: `7686d82fb19262e3f4fbbc24ca475987e31cfcb2` · mirror branch: `cloud-lab` · Stage 05–10: TODO.

## Codex / owner queue (first priority)

1. Fresh-process rerun of Stage 01-04 filters in `TL-DS/WORK/HANDOFF.md` (GameEditor Development Win64).
2. Verify partial rows: `REGION` (wire contract move scheduler to `FTerraSystemLinks::TransferLot/MovePacked`),
   `ALLOY` (standalone TerraBlend gameplay probe), `R04` (decide 0006 diagnostic switch/no 0007),
   `ADAPT`/`CHEM` (add dedicated tests).
3. Execute Stage 05: TerraLab clearing episode (ignite near side, optional clearing tree cut,
   leave/save/restart/return; far side changes) with isolated slots, fresh-process restore and
   repeated input/tick checks. Then continue Stage 06–10 in order (`TL-DS/TASKS/05.txt`…`10.txt`).
4. GPU/PIE test, Win64 packaging, full episode evidence. Current evidence is autonomous
   Editor automation/CPU only; no PIE/GPU/RHI claims.

## Historical cloud-lab backlog (preserved)

Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

# Следующий проход

1. CC-01. Воспроизвести Game.Water.SphSleepFullPath на 512 частицах. Разделить причины отказа по контакту, импульсу и энергии. Кадр 600, баланс массы и исходные границы остаются обязательными. Добавить отрицательный контроль с внешним импульсом.
2. CC-02. Сопоставить интеграл сети и принятую энтальпию обоих узлов при переключении источника внутри шага. Закрыть оплату, отказы и обратную связь. Проверить работу на предельной температуре и при длительном кадре, восстановление отказа привода.
3. CC-03. Сопоставить детальный и грубый шаг на одной траектории с вращением. Проверить явные владельцы заряда, состава и момента для реального перехода SPH. Любой неподдержанный перенос должен быть отклонён.
4. CC-04. Проверить границы F06, магнетизм L1/L2, химическую кинетику, многопоточное владение и корректность переключения LOD. Полные модели остаются за отдельными допусками.
5. CC-05. Восстановить зависимости материалов, проверить GPU и время кадра в длинной сессии, пройти ввод и загрузку на собранном клиенте. Проверить вручную станцию, столкновения, VFX Niagara и сохранения старых версий.

[Существующие пакеты](tasks/TASK-BACKLOG.md)
