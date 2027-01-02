# Three Haiku Workflow — KB3

1. Dot выдаёт трём Haiku задачи KB3-L01..L08 (или свои) через `RESEARCH-TASK.json` (schema 1, baseline `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`).
2. Каждый Haiku получает базу через GitHub: `python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3-X --task <TASK> --profile SMALL --out-context ctx.zip` (или проверенный архив). Полный репозиторий вручную не пересылается.
3. Haiku работает в изолированной папке; не пишет в каноническую SQLite и не применяет патчи к production. Результат: notes.md, items.json (id/kind/systems/data/provenance), tests/, results/, metrics.csv; негативные результаты и конфликты обязательны.
4. Возврат: `research_io.py validate-result result.json`; `research_io.py package result.json --task task.json --out delta.zip`.
5. Dot импортирует пакеты **последовательно** на копию/координатор: `ingest_package.py delta.zip --db coordinator.sqlite`; дубликаты отсекаются digest, конфликты сохраняют обе стороны; статусы не повышаются без доказательств.
6. Linux sandbox не заявляет UE/Windows/GPU/Chaos/soak PASS. Для этого нужен целевой ноутбук RTX 3060 Laptop 6GB / i5-10 / 32GB RAM.

`TERRALAB-GRAND-RESEARCH-2` (Dot + 3 Haiku) ещё выполняется; KB3 не считает его результаты подтверждёнными до получения и импорта.
