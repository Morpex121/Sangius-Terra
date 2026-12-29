# Первый запуск SYNTX

Используйте ветку cloud-lab по инструкции README. Доступны 2 vCPU, около 1.8 GiB памяти и 25 GiB диска. GCC/G++ 14.2, C++20/23, Make, OpenMP, Python, NumPy, SciPy, SymPy, Numba, NetworkX и pytest. В среде нет UE, GPU, CMake и Ninja.

    python -B tools/validation/verify_snapshot.py
    git switch -c lab/CL-001
    cat tasks/pending/CL-001/{TASK,CONTEXT,CONTRACT,ACCEPTANCE,REFERENCES,LIMITATIONS}.md
    cat tasks/pending/CL-001/REPRODUCER/case.json
    mkdir -p tasks/review/CL-001

Изучите исходный тест в project/Source/Game/Runes/WaterSphCoreTests.cpp и шаг в WaterSphCore.cpp. Сначала сохраните исходный результат. Для C++ используйте g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math. Не вводите зависимость от UE. Приложите Python CLI к предлагаемому решению.

    python -B tasks/pending/CL-001/TESTS/check.py tasks/review/CL-001/solve.py

До появления решения этот пример не пройден. Один пример недостаточен для приёмки. Не запускайте весь архив из рабочего дерева с правками. Ряд старых тестов перезаписывает свои отчёты. Храните результаты и патчи в tasks/review/CL-001. Opus отдельно проверяет математику, мутации и отрицательные случаи. Haiku исправляет замечания. [Возврат](CODEX-HANDOFF.md).
