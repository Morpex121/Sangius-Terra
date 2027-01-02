# Отчёт публикации TerraLab Knowledge Base 1

- Технический baseline: `877a84ad77f8194a78be740f8e2af65b0dfa2d9d`.
- Ветка: `research/terralab-knowledge-base-1` (ответвлена от `cloud-lab`
  `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`); исходная история `cloud-lab` сохранена.
- Этот файл входит в переносимый архив; точный SHA коммита и SHA самого архива
  зафиксированы во внешнем `PUBLICATION-REPORT.md` корня репозитория и в `SHA256SUMS`
  рядом с `TERRALAB-KNOWLEDGE-BASE-1-FINAL.zip`.
- Дистрибутив: каталог `TERRALAB-KNOWLEDGE-BASE-1-FINAL/` и архив
  `TERRALAB-KNOWLEDGE-BASE-1-FINAL.zip` (собирается `release.py` из свежей переносимой
  БД). Внутри: `knowledge.sqlite`, `exports/`, `packages/A..E.zip`, инструменты, тесты,
  схемы, примеры, README/quickstart/отчёты, `MANIFEST.json` и `SHA256SUMS`.

## Состав и проверки

- Переносимая БД: 775 активных mirror-источников (без local/raw/private), 13 725
  символов, 183 контракта, 1 457→942 тестовых карточек, 17 `OWNER-*`, 44 руны,
  62 системы, 56 114 связей, 38 395 904 байта, schema 2, FTS5, `integrity_check=ok`,
  `foreign_key_check` без нарушений, stale=0, conflicts=0.
- В Git входят инструменты, входы (`knowledge/*`, schema, technical-index), отчёты,
  тесты и обновлённые `manifests/MANIFEST.json`, `manifests/PROVENANCE.csv`,
  `manifests/SHA256SUMS`, корневые `MANIFEST.json`, `SHA256SUMS`. Базы `.sqlite`,
  `exports/`, `packages/`, `reports/` и `*.zip` не коммитятся (gitignored); они
  поставляются только внутри архива.
- Секреты: `scan_secrets.py` — 0 secret candidates; personal-data candidates — только
  ожидаемые WIN_USER_PATH/phone/email-подобные совпадения в исторических evidence
  (masked output, требуют ручного просмотра владельцем). Сырые логи, промпты Codex,
  приватные каталоги и пароли не публикуются.
- Воспроизводимость: чистый клон ветки проходит `build_index.py`, `validate.py --strict`,
  `unittest` (32 теста), `scenario_suite.py` (15/15), `examples/three_agents.py`,
  `verify_snapshot.py`. `release.py` проверяет CRC и SHA256 всех членов архива.
- Ограничения: Haiku Linux sandbox, UE и GPU в этой сессии не запускались; их
  результаты не заявляются. См. `PERFORMANCE-REPORT.md`, `SCENARIO-REPORT.md`,
  `MISSING-SOURCES.md`, `KNOWLEDGE-CONFLICTS.md`.

## Интеграция в cloud-lab

Планируется fast-forward/merge ветки в `cloud-lab` без изменения production-кода и
физики, с сохранением прежних файлов cloud-lab; фактические SHA и результат push
фиксируются во внешнем `PUBLICATION-REPORT.md` после выполнения.
