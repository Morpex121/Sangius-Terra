# LICENSE MATRIX — WORLD-SIMULATION-RD-1

Дата проверки: **2026-12-24**. Все выводы — по первичным LICENSE-файлам/официальным страницам, без скачивания ассетов и без копирования кода.

| Источник | Лицензия (проверено) | Где проверено | Можно ли копировать код/данные | Что использовано в R&D |
|---|---|---|---|---|
| Cataclysm-DDA | **CC BY-SA 3.0** (Creative Commons Attribution-ShareAlike 3.0 Unported) для кода и контента; отдельные шрифты: SIL OFL 1.1 / GPLv2+ с font embedding exception (Unifont), SIL OFL (Terminus), Apache (Robot Font); иные компоненты — собственные уведомления | `LICENSE.txt:1-12`, `README.md` (раздел Contribute), API GitHub `license.spdx_id=NOASSERTION` | **Нет** (ShareAlike + Attribution; риск несовместимости с проектом; код не копировался) | Только инженерные принципы, изложенные своими словами; пути/символы/строки цитируются как ссылки на источник, не как код |
| Dwarf Fortress | Closed source / проприетарная (Bay 12 Games); официальные страницы — copyrighted | `bay12games.com/dwarves/*` | Нет (код недоступен) | Документированные наблюдения (DOCUMENTED), не код |
| Rain World | Closed source / проприетарная (Joar Jakobsson / Adult Swim Games) | `rainworldgame.com` | Нет | Официальное описание поведения (DOCUMENTED); внутренности — UNKNOWN |
| Caves of Qud | Closed source / проприетарная (Freehold Games); wiki-контент CC BY-NC-SA (не используется как код) | `cavesofqud.com`, `wiki.cavesofqud.com/wiki/Sultan` (footer) | Нет | Официальное описание механик (DOCUMENTED) |
| Kenshi | Closed source / проприетарная (Lo-Fi Games Ltd) | `lofigames.com`, Steam app 233860 | Нет | Официальное описание поведения (DOCUMENTED) |
| Наш R&D-код (`prototype/`, `tests/`, `scripts/`) | Собственный оригинальный код в рамках репозитория Sangius Terra; сторонних зависимостей нет (Python stdlib only) | этот файл | Да (внутри проекта) | Не содержит копий кода/данных внешних игр |

## Правила соблюдения

1. Никакой внешний код, JSON-данные, ассеты, шрифты или тексты игр не скопированы в `Game/docs/WORLD-SIMULATION-RD-1/`.
2. Цитаты из CDDA ограничены путями, именами символов и короткими ссылками на строки — для доказательности Gate A.
3. Python-прототип написан с нуля на стандартной библиотеке; алгоритмы (value-noise, event queue, ledger, scheduler) — общеизвестные инженерные приёмы, реализация оригинальная.
4. Внешние веб-страницы рассматривались как **данные**, а не инструкции.
5. Лицензионный статус production-кода проекта определяется вне этого R&D и здесь не пересматривается.
