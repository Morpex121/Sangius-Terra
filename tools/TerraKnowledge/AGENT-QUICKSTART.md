# TerraLab KB3 — Agent Quickstart

```sh
python3 tools/TerraKnowledge/bootstrap_kb3.py --github --workspace /tmp/kb3 --task KB3-L01 --profile SMALL --out-context /tmp/L01.zip
python3 query.py --db /tmp/kb3/kb3-portable.sqlite --task KB3-L01 --json
python3 build_context.py --db /tmp/kb3/kb3-portable.sqlite --task KB3-L01 --target SMALL --out L01.zip
```

См. `AGENT-QUICKSTART.txt` (полная инструкция), `RESEARCH-FRONTIER.json` (KB3-L01..L08), `LIMITATIONS.md`, `OWNER-DECISIONS-RU.md`. UE/GPU/Windows — NOT_RUN. Не редактировать каноническую БД; результаты возвращать через `research_io.py package` -> `ingest_package.py` последовательно.
