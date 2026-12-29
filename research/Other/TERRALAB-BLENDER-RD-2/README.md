# TERRALAB-BLENDER-RD-2

Художественная лаборатория и библиотека природных форм (Blender 5.2 R&D, visual-only).

- Итог: **BLENDER R&D PASS** · **UE PREVIEW NOT RUN** · **HANDOFF READY** · **художественная приёмка владельца PENDING**.
- Короткий отчёт: [`REPORT.md`](REPORT.md)
- Передача в ветку LOD (только информация): [`ASSET-HANDOFF.md`](ASSET-HANDOFF.md) / [`ASSET-HANDOFF.json`](ASSET-HANDOFF.json)
- Сцены и контактные листы: `renders/contact_sheets/`, `renders/scene/`, `renders/variants/`
- Исходники: `assets/RD2_assets.blend`, `assets/RD2_scene.blend`, `assets/exports/*.glb`, `scripts/`
- Для телефона: `RD2_preview.zip` (сжатые JPEG-копии финальных кадров и контактных листов)

Воспроизведение:

```powershell
& 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe' --background --python scripts\build_rd2_assets.py
& 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe' --background --python scripts\build_rd2_scene.py
& 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe' --background --python scripts\validate_rd2.py
python scripts\make_rd2_handoff.py
python scripts\make_rd2_sheets.py
```
