# Спека RESEARCH — создание Geometry Collection из куба в UE 5.8.4 (для automation)

Ты — RESEARCH-подсессия. Продукт — СКИЛЛ (markdown), НЕ код. Только чтение исходников
движка и точечные grep. НЕ собирай, НЕ коммить, НЕ гоняй тесты, НЕ запускай редактор,
НЕ вызывай Monolith-действия (редактор может быть недоступен).

## Бюджет
10 вызовов инструментов. ANTI-LOOP: две неудачные попытки одного поиска — стоп, записать обе.

## Контекст (установлено подсессией D1, blocked)
- UE 5.8.4: GC dataflow-based. Python: GeometryCollection/Factory/Component/
  GeometryCollectionLibrary есть; GeometryCollectionEditorLibrary/FractureLibrary/
  FractureModeTools ОТСУТСТВУЮТ.
- GeometryCollectionFactory.create_asset ЗАВИС (>120s, GT.editor hung) — этот путь НЕ использовать.
- Цель downstream-гейта D1: тесты Game.Materials.Fracture* должны разрушать РЕАЛЬНЫЙ
  GC-объект (куб) в automation-фикстуре (EditorContext, transient world). Нужен способ
  получить UGeometryCollection (RestCollection) из статик-меша куба БЕЗ зависания:
  предпочтительно программно в C++ прямо в тесте (transient-ассет, без диска),
  либо надёжный Python/dataflow-путь.

## Движок
C:\Program Files\Epic Games\UE_5.8\Engine\
Кандидаты (точечный grep по именам, не широкий скан):
- Source/Runtime/Experimental/GeometryCollectionEngine/Public/** (GeometryCollection.h,
  GeometryCollectionComponent.h — конструирование, InitFromStaticMesh/MakeFromStaticMesh,
  FGeometryCollection, RestCollection)
- Plugins/Experimental/GeometryCollectionPlugin/Source/GeometryCollectionEditor/Public/**
  (утилиты создания из статик-меша, dataflow-ноды MakeGeometryCollection)
- Plugins/Experimental/GeometryCollectionPlugin/Source/GeometryCollectionNodes/Public/**
- Python: GeometryCollectionLibrary методы (grep по заголовкам/докам в плагине)

## Ответить (скилл .qwen/skills/ue-gc-authoring-58.md в корне репо C:\Users\Hasee\Desktop\projekt\Game\)
1. C++-путь: как создать UGeometryCollection из UStaticMesh программно (класс/метод/
   сигнатура/заголовок/строка). Editor-only или runtime? Пригоден ли для automation-теста
   (transient, без сохранения на диск)? Как назначить RestCollection компоненту.
2. Если C++-пути нет — dataflow/Python-путь: какой граф/нода, какие ассеты нужны,
   почему factory висит (если видно из кода), как обойти.
3. Минимальный рецепт для D1-теста (5–15 строк псевдокода с реальными именами API):
   куб → GC → компонент → разрушение (ApplyDamage/strain? как GC ломается в 5.8 —
   точный метод/сигнатура).
4. Что НЕ найдено/не подтверждено — честно, с пометкой.
Каждый факт — путь + строка. Без доказательной строки — «не подтверждено».

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ проекта (кроме этой спеки).
- Скилл — новый markdown-файл, писать целиком разрешено.
- Отчёт: STATUS/FILES/TESTS/NOTE (4 строки) + путь скилла. Код в чат не выводить.