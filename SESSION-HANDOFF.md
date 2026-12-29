# SESSION-HANDOFF · OPUS-ARCHITECTURE-CONVERGENCE-RD-1

## Состояние песочницы
- Рабочий каталог: `<package>` (пакет).
- Исходники кампании-2: `CLEAN/C2` (копия `<campaign-2>`).
- Сборки: `AUDIT/build/*` (бинарники), `RESULTS/*.json` (сырые результаты).
- Репозиторий cloud-lab: `<cloud-lab repo>` (не изменялся).

## Как пересобрать всё с нуля
```
cd OPUS-ARCHITECTURE-CONVERGENCE-RD-1
C=CLEAN/C2
# базовые пакеты
g++ -std=c++20 -O2 -I $C/UCT-CORE/SOURCE            $C/UCT-CORE/TESTS/uct_tests.cpp -o b_uct && ./b_uct r.json
g++ -std=c++20 -O2 -I $C/UCT-CORE/SOURCE            $C/UCT-CORE/TESTS/uct_adapters_test.cpp -o b_ad && ./b_ad r.json
g++ -std=c++20 -O2 -I $C/ANALYTIC-ADVANCE/SOURCE    $C/ANALYTIC-ADVANCE/TESTS/analytic_tests.cpp -o b_aa && ./b_aa r.json
g++ -std=c++20 -O2 -I $C/THERMO/SOURCE              $C/THERMO/TESTS/thermo_tests.cpp -o b_th && ./b_th r.json
g++ -std=c++20 -O2 -I $C/ELECTROMAGNETIC-CORE/SOURCE $C/ELECTROMAGNETIC-CORE/TESTS/em_tests.cpp -o b_em && ./b_em r.json
g++ -std=c++20 -O2 -I $C/COMPOSITION-RD-1/SOURCE -I $C/UCT-CORE/SOURCE -I $C/ANALYTIC-ADVANCE/SOURCE \
    -I $C/THERMO/SOURCE -I $C/ELECTROMAGNETIC-CORE/SOURCE $C/COMPOSITION-RD-1/TESTS/composition_tests.cpp -o b_co && ./b_co r.json
# мои пробники
g++ -std=c++20 -O2 -I $C/UCT-CORE/SOURCE PROTOTYPES/uct_audit.cpp -o b_ua && ./b_ua RESULTS/uct_audit.json
g++ -std=c++20 -O2 -I $C/THERMO/SOURCE -I $C/ELECTROMAGNETIC-CORE/SOURCE PROTOTYPES/thermo_em_audit.cpp -o b_te && ./b_te RESULTS/thermo_em_audit.json
g++ -std=c++20 -O2 -I $C/COMPOSITION-RD-1/SOURCE -I $C/UCT-CORE/SOURCE -I $C/ANALYTIC-ADVANCE/SOURCE \
    -I $C/THERMO/SOURCE -I $C/ELECTROMAGNETIC-CORE/SOURCE PROTOTYPES/composition_audit.cpp -o b_ca && ./b_ca RESULTS/composition_audit.json
g++ -std=c++20 -O2 -I FIXES -I FIXES/adapters TESTS/uct_fix_tests.cpp -o b_uf && ./b_uf RESULTS/uct_fix_tests.json
g++ -std=c++20 -O2 -I PROTOTYPES -I $C/COMPOSITION-RD-1/SOURCE -I $C/UCT-CORE/SOURCE -I $C/ANALYTIC-ADVANCE/SOURCE \
    -I $C/THERMO/SOURCE -I $C/ELECTROMAGNETIC-CORE/SOURCE TESTS/scene_ops_tests.cpp -o b_so && ./b_so RESULTS/scene_ops.json
python3 PROTOTYPES/time_audit.py
```
Ожидаемо: 60/60, 17/17, 30/30, 45/45, 41/41, 35/35; 42/42; 24/27 (на оригинале, 27/27 на патчах);
18/18; 8/8; 27/27; 13/13.

## Что осталось
Только публикация ветки (нужен токен) — `PUBLICATION-REPORT.md`.
