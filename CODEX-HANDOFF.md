# TerraLab · ARS / SIM-LOAD · 30.12.2026

[Итоги](project/Documentation/ARS-SIMLOAD/OWNER-SUMMARY-RU.md) · [Интерактивный отчёт](project/Documentation/ARS-SIMLOAD/index.html) · [Все направления](project/Documentation/ARS-SIMLOAD/INTEGRATION-STATUS.csv) · [Дальнейшие задачи](project/Documentation/ARS-SIMLOAD/NEXT.md)

Компактное зеркало исходников с локальной версии 6ed6a8da. Отчёты взяты из 679de37b. Основа зеркала 6d8c69f1. Для интерактивного просмотра скачайте index.html и откройте локально.

У 50 из 61 направления подтверждена операция в общей сцене. 138/138 выбранных тестов Unreal и 5/5 запусков мира прошли на Windows. В профиле 12 прогонов. Новые оптимизации выключены по умолчанию. H-C и F06 не допущены. Ручная проверка и отдельный клиент не запускались.

Код находится в project/Source. Для восстановления структуры проекта project/Source соответствует Game/Source, tools/ue-reference/central соответствует tools/central. Приложены только исходники, инженерные материалы и результаты. Ресурсы игры и движок отсутствуют. Текущие свидетельства находятся в manifests/CONTROL.json и project/Documentation/ARS-SIMLOAD. Прежние планы, очереди исследований, старые карты и матрицы сохранены как исторический контекст.

---

## Предыдущая редакция

Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

Current evidence in manifests/CONTROL.json. Start with NEXT.md. Earlier counts, task assumptions and SHA references below are historical.

# Возврат в локальный проект

1. Сверить production 09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6 и текущие изменения. Сверять путь project/Source/Game с Game/Source/Game. Нельзя копировать целиком каталог research в модуль.
2. Прочитать REPORT, HANDOFF, замечания Opus и исправления Haiku. Воспроизвести исходный отказ и проверку кандидата. Разделить расхождения в единицах, порядке обхода и фазе кадра.
3. Переносить минимальное изменение по контракту. Для CL-001 использовать WaterSphCore и WaterSphCoreTests. Приёмка требует исходного порога, 512 однократных записей, возврата всей массы, отсутствия ложного сна в движении, сохранения реакции опоры и регрессий оттаивания.
4. Для CL-005/006 использовать ZoneBodyPersistence, TerraSystemLinks, TerraWorldFrame и WmsCopperRuntime. Проверить повторные разрезы, повреждение, недопустимую будущую версию и порядок каталога. Не записывать неполный мир. Не мигрировать профиль игрока в тесте.
5. Контрольные точки этой итерации использованы. Выполнять адресный прогон затронутого случая, записать версию и результат. Включение по умолчанию требует живой сцены с частицами и отдельного решения по производительности.

Ранее пройденные этапы, первичные отказы и границы доказательств описаны в STATUS.md. При обновлении зеркала сверять remote, применять только проверенную дельту, обновлять PROVENANCE.csv, MANIFEST.json и SHA256SUMS. Старый check_mirror.py привязан к подготовительной локальной инвентаризации, для этого снимка использовать verify_snapshot.py.
