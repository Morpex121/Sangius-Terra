# Связи на 20f4586c
Сплошные рёбра соответствуют существующим участкам кода (REFERENCE_ONLY). Пунктир показывает DESIGN_ONLY. Точки входа указаны в EVIDENCE-MATRIX.csv.

```mermaid
flowchart TD
    Plan[WGS / WmsDry] --> Metal[TT5]
    Metal --> ARS
    SIM[SIM-LOAD] -->|бюджет| ARS
    Fields[Ячейки 2 м] -->|период 0.5 с| SAR
    RuneCaster --> Well[GravityWell]
    Well -->|тепло| Lake
    EM -->|Q за шаг| Material
    Material -->|проводимость при следующем расчёте| EM
    Material --> Cut[SLICE]
    Cut --> Zone
    Cut --> History[Крафт]
    History -->|проверка при сохранении| Events[WorldSim EventLog]
    Zone --> WMS
    WMS --> Frame
    Events --> Frame
    Lake --> Frame
    Well --> Frame
    Frame -->|следующий запуск| Zone
    Frame -->|оставшийся срок| Well
    Chaos -->|крепления| SMS
    SMS --> Frame
    SMS -. прочность .-> Cut
    Events -. производство .-> Region
    Region -. поставка .-> Material
    Lake -. испарение .-> Gas
    Gas -. конденсация .-> Lake
```
Циклы через Frame разорваны перезапуском. Расчёт проводимости зависит от момента обновления профиля. Автоматического привода SAR нет. Рёбра от материала к резу означают чтение параметров при операции, без автоматического реза при плавлении.
