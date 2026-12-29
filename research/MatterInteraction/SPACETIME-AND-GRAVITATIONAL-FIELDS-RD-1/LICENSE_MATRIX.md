# LICENSE_MATRIX — GATE B

| Объект | Источник | SHA | Лицензия | Проверка | Совместимость/решение | Использовано в пакете |
|---|---|---|---|---|---|---|
| REBOUND | github.com/dtamayo/rebound | 53c2ec6df5c45542baf55546280577d129c8cb02 | GPL-3.0 (API) | metadata | НЕ импортировать без решения владельца | нет (только идеи алгоритмов) |
| GADGET-4 | официальный не подтверждён | UNKNOWN | UNKNOWN | unverified | UNVERIFIED | нет |
| Einstein Toolkit | официальный хостинг не подтверждён (github 404) | UNKNOWN | UNKNOWN | unverified | UNVERIFIED | нет |
| GRChombo | github.com/GRChombo/GRChombo | 37e659523830418b210acea1661dac0e00bb1b75 | BSD-3-Clause (API) | metadata | совместимо, но не импортировано | нет |
| SpECTRE | github.com/sxs-collaboration/spectre | c05896b79b8795cd4eeeeb40d22778e046f8b838 | NOASSERTION/Other (API) | metadata; файлы не проверены | не импортировать до проверки файлов | нет |
| AMReX | github.com/AMReX-Codes/amrex | 3a2daf3f766529db01b4da40edd31f7196070026 | NOASSERTION/Other (API) | metadata; LICENSE не проверен | не импортировать до проверки | нет |
| Project Chrono | github.com/projectchrono/chrono | 7d1f3b56655bead20ecb038419b612a7103e0c8b | BSD-3-Clause (API) | metadata | совместимо, но не импортировано | нет |
| Python 3.14.7 | local runtime | — | PSF License | версия зафиксирована | инструмент эксперимента | да (запуск) |
| NumPy 2.5.2 | local runtime | — | BSD-3-Clause | версия зафиксирована | инструмент эксперимента | да (импорт) |
| Python stdlib (unittest, json, math, hashlib, copy) | PSF | — | PSF | — | инструмент | да |
| Код пакета (`scripts/`, `src/cpp/`, `src/hlsl/`, tests) | DeepSeek RD-1, независимая реализация | — | внутренний проект Sangius Terra | написан в этой сессии | — | да |

Заимствованные фрагменты: **отсутствуют**. Все алгоритмы в `scripts/` и `src/cpp/` написаны
независимо по опубликованной математике (Ньютон, симплектические интеграторы, Barnes–Hut,
Gauss–Legendre, матричная алгебра, транзакции). Никакие файлы сторонних проектов не копировались
и не модифицировались. Обязательства владельца: при будущем желании использовать код GPL/смешанных
лицензий — отдельное решение владельца; до этого — только независимая реализация.
