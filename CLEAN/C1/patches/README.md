# patches

- `CL-001-water-sph-wall-noslip.patch` — единственный **верифицированный** патч (контекст `project/Source/Game/Runes/WaterSphCore.cpp` @ `09ca678c`).
  Семантика подтверждена CPU-портом: `packages/CL-001` (17 тестов PASS).
- Для остальных 22 задач C++-дифф не верифицировался без UE-сборки: предлагаемое изменение описано в
  `packages/CL-NNN/INTEGRATION.md` (точка production, правило, ожидаемые проверки, стоимость).
  После сборки в UE Codex формирует патч и прогоняет Automation-тесты.
