# Proposal

## Why

Сборка проекта требует подключения к интернету и не закреплена: при каждой чистой конфигурации `baseex/CMakeLists.txt` клонирует `baseex` с ветки `master`, а он, в свою очередь, клонирует `googletest` с ветки `main` (в апстриме `baseex` указан уже несуществующий тег `master`, поэтому свежая конфигурация ломается даже с сетью). Кроме того, README и примеры сборки рассчитаны на генератор `Visual Studio 18 2026`, а не на Visual Studio 2022, и жёстко ограничивают набор конфигураций, исключая `Release`; сам каркас `cmakebase/CMakeLists.vars` добавляет скрытое состояние в CMake-кэше и лишние зависимости.

Цель — чистая сборка проекта без доступа к сети одной стандартной командой Visual Studio 2022 (`cmake .. -G "Visual Studio 17 2022" -A x64`) из любой пустой папки, с закреплёнными зависимостями и минимальным набором внешних компонентов.

## What Changes

- Полностью убрать зависимость от `baseex`: удалить `baseex/CMakeLists.txt`, `baseex/CMakeLists.txt.in`, компонент `baseex` и линковки `baseex_core` (уходят `Pdh` и цель `baseex_core_test`).
- **BREAKING** (для внешних потребителей публичных заголовков `parserlog.native_core`): заменить немногочисленные использования `baseex` собственными минимальными определениями в `core`:
  - `BaseExceptions.hpp`: `parserlog_error_base` наследуется от `std::runtime_error` и хранит код ошибки;
  - `IteratorImpls.hpp` / `IteartorLines.cpp`: собственный интерфейс `LinesIterator` (`rewind`, `is_valid`, `next`, `current`) и `CreateIteratorLines`; при невалидной позиции `current()` бросает `std::out_of_range`.
- Закрепить `googletest` в репозитории: добавить `third_party/googletest/` (дерево без `.git`, с `LICENSE`, коммит `784e0bed`, версия 1.18.0) и `third_party/README.md` с происхождением. Убрать из CMake все `ExternalProject`, `execute_process` и любые сетевые обращения.
- Заменить каркас `cmakebase/CMakeLists.base` и все `CMakeLists.vars` явными `CMakeLists.txt` в `model`, `core`, `cli` и корне. Сохранить имена целей (`parserlog.native_model`, `parserlog.native_core`, `parserlog.native_cli`, `parserlog.native_cli_lib`, `parserlog.native_*_test`), имена тестов для `ctest`, каталоги вывода `bin/`/`lib/` и сборку тестов. Библиотеки становятся статическими; убрать неиспользуемые `install`-правила, опцию `BUILD_SHARED_LIBS` и неиспользуемую генерацию `version.hpp`.
- Задавать списки исходников, заголовков и тестов в компонентах масками `file(GLOB ... CONFIGURE_DEPENDS ...)`, без пофайлового перечисления.
- Упростить сборку `cli`: включить заголовки `cli/include/cli/*.hpp` в цель `parserlog.native_cli_lib`, убрать неиспользуемые линковки с `parserlog.native_core` и `parserlog.native_model` (оставить `Threads::Threads` и `kernel32` на Windows).
- Включить `INSTALL_GTEST OFF` и `BUILD_GMOCK OFF`, тесты линковать с `GTest::gtest` (gmock в тестах не используется).
- Обеспечить совместимость с Visual Studio 2022 без пресетов: `cmake_minimum_required(3.21)`, C++17 глобально, не переопределять `CMAKE_CONFIGURATION_TYPES` (доступны `Debug`, `Release`, `RelWithDebInfo`, `MinSizeRel`), обновить `README.md` под генератор `Visual Studio 17 2022` и офлайн-сборку.

## Capabilities

### New Capabilities

Нет: изменение чисто сборочное/инструментальное и не меняет наблюдаемое поведение продукта (поведение CLI и библиотек сохраняется; спецификация `trace-search-cli` не затрагивается). В `.openspec.yaml` изменения выставлен `skip_specs: true`.

### Modified Capabilities

Нет.

## Impact

- **Сборка**: корневой `CMakeLists.txt`, `model/CMakeLists.txt`, `core/CMakeLists.txt`, `cli/CMakeLists.txt`; удаляются `cmakebase/CMakeLists.base`, `CMakeLists.vars`, `model/core/cli/CMakeLists.vars`, `baseex/CMakeLists.txt`, `baseex/CMakeLists.txt.in`, `version/version.hpp.cmake.in`.
- **Код**: `core/include/parserlog.native/core/BaseExceptions.hpp`, `core/include/parserlog.native/core/IteratorImpls.hpp`, `core/src/Iterators/IteartorLines.cpp` (изменение типов публичного API `core`, затрагивает только сам `core`).
- **Зависимости**: `baseex` удалён; `googletest` (1.18.0, коммит `784e0bed`) вендорится в `third_party/googletest`.
- **Документация**: `README.md`, `third_party/README.md`.
- **Платформа/среда**: Windows + Visual Studio 2022 (генератор `Visual Studio 17 2022`, `-A x64`) или любой CMake >= 3.21; сборка полностью офлайн, в том числе на чистом клоне.
