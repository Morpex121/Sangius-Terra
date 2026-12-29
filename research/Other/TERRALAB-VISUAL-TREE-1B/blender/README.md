# TERRALAB-VISUAL-TREE-1B — Blender leaf-cluster R&D lab

Оригинальные процедурные ассеты, сгенерированные собственным скриптом (без внешних платных/неизвестных по лицензии ресурсов).

## Воспроизводимый запуск

```powershell
& 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe' --background `
  --python 'C:\Users\Hasee\Desktop\projekt\Game-Tree1B\Game\docs\TERRALAB-VISUAL-TREE-1B\blender\scripts\build_render_tree1b.py'
```

Скрипт создаёт детерминированные (seed 1337/2027/3851) варианты:

- `A_LobedVolume` — объёмный асимметричный lobed volume (10 деформированных ico-лобастов, 200 tris). Отклонён: на mid/far читается как куча зелёных низкополигональных камней.
- `B_LeafRosettes` — 7 асимметричных суб-кластеров + crown-cap rosette (12 вертикальных + 36 near-horizontal «lid» leaf cards): всего 218 ромбовидных leaf cards, 436 tris, 872 исходных verts; в glTF плоские нормали разбивают углы до 1308 render verts. В `.blend` 5 природных тонов листвы (deep/mid/leaf/sun/olive); GLB для UE экспортируется одним материалом (`Leaf_mid`) = один primitive/секция на компонент (в UE все слоты всё равно bind к существующему `MI_ST_Leafcrown`). Габариты 2.16×2.23×0.883 м. **Выбран** для UE-интеграции: рваный листовой силуэт, читаемая листва на close/mid/far, без кислотных оттенков и крупных camo-пятен; crown-cap закрывает торец ствола в UE.
- `C_Hybrid` — 6 деформированных ico-ядер + 96 внешних leaf cards (312 tris). Отклонён: ядра-«камни» всё ещё проглядывают на mid-плане; чистые rosettes выглядят цельнее.

Выходы: `TREE1B_leafclusters.blend`, `exports/*.glb`, `renders/*.png`, контактный лист `renders/tree1b_variants_contact_sheet.png` (собирается `tools/ue/make_tree1b_blender_sheet.py`). Освещение и камеры (close/mid/far) одинаковы для всех вариантов; рендер Cycles CPU 32 samples, 640x400.
