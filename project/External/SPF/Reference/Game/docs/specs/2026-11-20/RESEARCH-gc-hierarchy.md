# Спека RESEARCH — иерархия кластеров Geometry Collection в UE 5.8.4 (программно)

Ты — RESEARCH-подсессия. Продукт — СКИЛЛ (markdown), НЕ код. Только чтение исходников
движка и точечные grep. НЕ собирай, НЕ коммить, НЕ гоняй тесты, НЕ запускай редактор,
НЕ вызывай Monolith.

## Бюджет
10 вызовов инструментов. ANTI-LOOP: две неудачные попытки одного поиска — стоп, записать обе.

## Контекст (доказано D1 + первым RESEARCH)
- Transient-путь подтверждён: NewObject<UGeometryCollection> +
  FGeometryCollectionEngineConversion::AppendStaticMesh + InitializeMaterials +
  GeometryCollectionAlgo::PrepareForSimulation (Chaos/Public/GeometryCollection/
  GeometryCollectionAlgo.h:173); SetRestCollection (GeometryCollectionComponent.h:867).
- ПРОБЛЕМА: AppendStaticMesh даёт ОДИН целый кластер без дочерних и иерархии.
  CrumbleCluster (:733) крошит кластер «into all its pieces» — у единственного кластера
  их нет; ApplyExternalStrain (:714) распространяется по уровням соединений — их нет.
  Осмысленное разрушение требует иерархии кластеров.
- Скилл первого RESEARCH: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-authoring-58.md
  (прочитать, §4.1 и §6 — что уже известно/не подтверждено).

## Вопрос
Как ПРОГРАММНО (C++, в automation-тесте, transient, без диска) получить GC с иерархией
кластеров, пригодной для разрушения ApplyExternalStrain/CrumbleCluster:
1. Полная сигнатура AppendStaticMesh (все параметры: parent index? transform?
   несколько вызовов = несколько кластеров?). Заголовок + строка.
2. Можно ли собрать 2-уровневую иерархию вручную: корень + N дочерних кубов
   (AppendStaticMesh с parent/transform, либо AppendTransform/AppendCluster-подобные API)?
3. Есть ли C++-API воронного/плоского фрактуринга в подключённых плагинах
   (Fracture, PlanarCut, GeometryCollectionEditor): класс/метод/сигнатура/заголовок/строка,
   editor-only или runtime, пригоден ли для transient-теста. Кандидаты:
   FFractureEditorModeToolkit, UVoronoiDiagram, FPlanarCut, GeometryCollectionEditorLibrary.
4. Минимальный рецепт (5–15 строк псевдокода): куб → иерархия (>=2 уровня, >=4 куска)
   → PrepareForSimulation → компонент → ApplyExternalStrain/CrumbleCluster → обломки.
5. Что НЕ найдено/не подтверждено — честно.

## Движок
C:\Program Files\Epic Games\UE_5.8\Engine\
- Source/Runtime/Experimental/GeometryCollectionEngine/Public/Chaos/GeometryCollection*.h
  (GeometryCollectionEngineConversion.h — сигнатуры Append*)
- Plugins/Experimental/GeometryCollectionPlugin/Source/*/Public/**
- Plugins/Experimental/Fracture/Source/**/Public/**, PlanarCut/**/Public/**

## Продукт
Скилл C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-hierarchy-58.md (новый файл).
Каждый факт — путь + строка; без доказательной строки — «не подтверждено».

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ проекта (кроме этой спеки).
- Отчёт: STATUS/FILES/TESTS/NOTE (4 строки) + путь скилла. Код в чат не выводить.