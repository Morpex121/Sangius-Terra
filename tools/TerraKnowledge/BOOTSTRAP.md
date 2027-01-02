# BOOTSTRAP — TERRALAB-KNOWLEDGE-BASE-3 (Linux sandbox / Windows / GitHub)

KB3 — переносимая база знаний (Python 3 stdlib + SQLite/FTS5, без сторонних пакетов, серверов, embeddings и платных API). UE/GPU/Windows/MSVC для чтения базы не требуются.

## 1. Получение
- **GitHub branch напрямую (без ручной пересылки полного репо)**:
  ```sh
  python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
  ```
  Клонирует `research/terralab-knowledge-base-3` разреженно (sparse checkout), пересобирает `kb3-portable.sqlite` из закоммиченных входов (`tools/TerraKnowledge/portable.py` allowlist), проверяет SHA/integrity/FK/schema/FTS5 и собирает контекст.
- **Архив**: `python3 bootstrap_kb3.py --archive TERRALAB-KNOWLEDGE-BASE-3-FINAL.zip --sha256 <EXPECTED_SHA256> --task KB3-L01 --profile SMALL --out-context L01.zip`
- **Готовая DB**: `python3 bootstrap_kb3.py --db knowledge.sqlite --task KB3-L01 --profile SMALL --out-context L01.zip`
- Legacy `bootstrap_kb2.py` совместим (schema v2, baseline meta 877a, FTS5).

## 2. Проверка
`bootstrap_kb3.py` проверяет SHA256/CRC (архив), `PRAGMA integrity_check=ok`, `foreign_key_check` пусто, schema=2, baseline=`877a84ad77f8194a78be740f8e2af65b0dfa2d9d`, `kb_version=3`, search=fts5, наличие 17 CE1 results / 227 editor tests / 39 client scenarios / 15 profiles, stale=0, read-only query smoke, context zip CRC/SHA256SUMS/MANIFEST. Ошибка -> exit 1 без изменения исходной БД.

## 3. Профили контекста
MICRO 32 KiB, SMALL 128 KiB, STANDARD 512 KiB, EXTENDED 1024 KiB, CUSTOM `--budget-kib N`. Алиасы: haiku/haiku-standard -> STANDARD, haiku-micro -> MICRO, haiku-small -> SMALL, deepseek-integration/codex-native/opus-audit -> EXTENDED.

## 4. Задачи и возврат результатов
- KB3-L01..L08 — Linux sandbox задачи без UE/GPU; KB3-F01..F12 — frontier-области (проверить `requires_windows/ue/gpu/chaos`).
- RESEARCH-TASK.json / RESEARCH-RESULT.json + `research_io.py validate-task/validate-result/package` -> `knowledge-delta.zip` -> `ingest_package.py` последовательно на копию/координатор. Идемпотентность/дубликаты/конфликты проверены.
- `TERRALAB-GRAND-RESEARCH-2` результаты не получены; KB3 готов к их последовательному импорту после получения, без авансового подтверждения.

## 5. Ограничения
UE/Win64 rerun, GPU/VRAM, 30-min soak, 1M C++ rerun и GRAND-RESEARCH-2 — NOT_RUN/IN_PROGRESS. Полный локальный DB/сырые логи/приватные сохранения не входят в portable. См. `LIMITATIONS.md`, `AUDIT-REPORT.md`, `TEST-REPORT.md`.
