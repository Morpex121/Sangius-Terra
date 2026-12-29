Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

Current evidence in manifests/CONTROL.json. Start with NEXT.md. Earlier counts, task assumptions and SHA references below are historical.

# Физические контракты

[Исходный атлас](project/Documentation/R&D/AM-PHYSICS-ATLAS-1/REPORT.md) зафиксирован до текущего контроля. Используйте [уравнения и пределы](project/Documentation/R&D/AM-PHYSICS-ATLAS-1/SYSTEMS.csv), [балансы](project/Documentation/R&D/AM-PHYSICS-ATLAS-1/BALANCES.csv) и [обмен](project/Documentation/R&D/AM-PHYSICS-ATLAS-1/COUPLINGS.csv) вместе с текущим реестром.

| Граница | Контракт и ограничение |
|---|---|
| Геометрия → физика | UE хранит см. Перед вычислением СИ переводить в м, площадь в м² и объём в м³ |
| Разрез | Масса входа равна сумме дочерних тел и мелкой фракции. Повторный разрез заменяет родителя. Отдельно проверять импульс, момент, оплаченный труд, Дж и оба канала заряда |
| Пыль → Niagara | Визуальный эффект не получает право списывать массу повторно. Заряд и материал остаются в учёте |
| Пар → сеть | Плитки дают локальную влажность. Перенос между источниками и двусторонняя фазовая связь открыты |
| Озеро → SPH | Объём и зёрна раздельны. REST обязан провести возврат один раз. Реакция опоры и энергия учитываются отдельно |
| Часы → мир | Сохранять остаток и стадию. Теневой регулятор SAR и шаг наблюдателя не меняют частоту решателей |
| Общая запись | World-v2 и версия 3 журнала материалов различны. Сохранять источники и ID, не использовать номер строки в каталоге |

Текущее покрытие по операциям см. в [карте](SYSTEM-MAP.md).
