# LICENSE_MATRIX

Проверено по файлам `LICENSE` в клонах (2026-12-24). Это не юридическое заключение;
перед переносом кода — отдельная проверка лицензии конкретного компонента и уведомлений.

| Репозиторий | SHA | Файл/заголовок | Лицензия | Прямое использование | Условия/риски |
|---|---|---|---|---|---|
| SPlisHSPlasH | `043c373094728d599f4b3999a043fe6520bae662` | `LICENSE`: The MIT License, Copyright (c) 2016 Jan Bender | MIT | Да, с уведомлением об авторском праве и текстом MIT | Некоторые алгоритмы ссылаются на сторонние публикации; проверить `extern/` (CompactNSearch, pybind, др.) отдельно |
| DualSPHysics | `92c27e03c0fdcd082c306915934cf25194886f67` | `LICENSE`: GNU LESSER GENERAL PUBLIC LICENSE Version 2.1 | LGPL-2.1 | Только алгоритмы/идеи (clean-room), не копирование кода без LGPL-анализа | LGPL: динамическая линковка/модификация исходников, уведомления, copyleft на библиотеку; для closed/статической интеграции в UE — отдельный юридический анализ |
| fluid-engine-dev | `94c300ff5ad8a2f588e5e27e8e9746a424b29863` | `LICENSE`: The MIT License, Copyright (c) 2018 Doyub Kim | MIT | Да, с уведомлением | Проверить `external/` (если есть) |
| CubbyFlow | `aac2e6ac21e6affaa46856eb434c95e6bca4a04a` | `LICENSE`: MIT License, Copyright (c) 2017-2026 Chris Ohk | MIT | Да, с уведомлением | CUDA-часть полезна как алгоритм для HLSL |
| CompactNSearch | `4d07da2ed7c3f7fe084c9b7f22273d045d7ead51` | `LICENSE`: The MIT License, Copyright (c) 2016-present CompactNSearch contributors | MIT | Да, с уведомлением | Включённый `extern/libmorton` — проверить его лицензию отдельно |
| cuNSearch | `9575b429e4f51ff2b706f09ef062681247799089` | `LICENSE`: The MIT License, Copyright (c) 2019-present cuNSearch contributors | MIT | Да (алгоритм для HLSL/D3D12) | CUDA-код не является автоматической зависимостью |
| splashsurf | `47b64cc841ed4793b64c22e00051c07b53d78c63` | `LICENSE`: MIT License, Copyright (c) 2020 Fabian Löschner | MIT | Да, с уведомлением (алгоритм/порт) | Rust-крейты-зависимости имеют собственные лицензии — проверить `Cargo.toml`/`Cargo.lock` при портировании |

## Наш код
- Исследовательский пакет `Game/docs/WATER-SYSTEM-COMPREHENSIVE-RD-1/` — часть проекта;
  экспериментальные C++/HLSL в `src/` не компилировались (`NATIVE_SOURCE_UNVERIFIED`)
  и не меняют лицензию/поведение проекта.

## Запрещённые/неясные источники
- NVIDIA Flex, PhysX внутренности, Niagara Fluids — закрытые/движковые; `UNKNOWN`,
  код не заимствовался.
