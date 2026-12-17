# Design

## Context

См. `proposal.md` — Why. Текущее устройство сборки, важное для подхода:

- Корневой `CMakeLists.txt` подключает `CMakeLists.vars` со списком компонентов и создаёт цели через общий `cmakebase/CMakeLists.base`, который читает `CMakeLists.vars` каждого компонента и складывает метаданные в `CACHE INTERNAL`-переменные.
- Компонентов три: `model`, `core`, `cli`. `baseex` — не исходники в репозитории, а скрипт-обёртка, которая на этапе конфигурации через `execute_process` + `ExternalProject_Add` клонирует `https://github.com/zhenyatnk/baseex.git` (ветка `master`), а скачанный `baseex` так же клонирует `https://github.com/google/googletest.git` (в апстриме указан устаревший тег `master`, в локальном кэше `.build` он вручную заменён на `main`).
- `baseex` используется в коде минимально: базовый класс исключения в `core/include/parserlog.native/core/BaseExceptions.hpp`, интерфейс `baseex::core::TIterator<std::string>` и `iterator_out_of_range_error` в `core/include/parserlog.native/core/IteratorImpls.hpp` и `core/src/Iterators/IteartorLines.cpp`. `core` и `model` линкуются с `baseex_core`; `model` вообще не обращается к его символам. `cli` не включает заголовки `parserlog.native_core`/`parserlog.native_model` и не использует их символы, хотя `parserlog.native_cli_lib` с ними линкуется.
- Тесты используют только `gtest` (gmock не подключается ни в одном тесте); в `googletest` из `.build` версия `GOOGLETEST_VERSION 1.18.0`, коммит `784e0bed096412f1ce2e623283478ad0019411a8`.
- Целевая среда — Windows + Visual Studio 2022; пользователь хочет генерировать сборку вручную из любой пустой папки: `cmake .. -G "Visual Studio 17 2022" -A x64`, без `CMakePresets.json`. На машине разработки установлены только VS 2026 Build Tools, поэтому генератор `Visual Studio 17 2022` локально не проверяется.

## Goals / Non-Goals

**Goals:**

- Чистая конфигурация и сборка полностью офлайн, без единого сетевого вызова в CMake, из любой пустой папки сборки.
- Совместимость с CMake >= 3.21 и генератором `Visual Studio 17 2022` (`-A x64`), включая конфигурацию `Release`.
- Закреплённые зависимости в репозитории и стандартные явные `CMakeLists.txt` вместо самодельного каркаса.
- Сохранение имён целей и тестов (`parserlog.native_model`, `parserlog.native_core`, `parserlog.native_cli`, `parserlog.native_cli_lib`, `parserlog.native_*_test`), каталогов вывода `bin/` и `lib/` и поведения CLI/библиотек.

**Non-Goals:**

- Не добавлять `CMakePresets.json` и не настраивать интеграцию «Open Folder» в VS сверх стандартного `.sln`.
- Не сохранять `install`-правила, опцию `BUILD_SHARED_LIBS` (библиотеки всегда статические) и генерацию `version.hpp` (сейчас никем не включается).
- Не менять поведение продукта, тесты и формат логов; не менять кодировки исходников и не добавлять `/utf-8`.
- Не обновлять `googletest` относительно вендоримого снимка и не добавлять другие зависимости.
- Не менять `cli` функционально; правки `core` ограничены заменой использований `baseex`.

## Decisions

**1. Убрать `baseex` полностью, а не вендорить его.**
Используется всего три небольших фрагмента, поэтому вендоринг целого дерева (73 файла, `baseex_core`, `Pdh`, тесты) не оправдан. В `core`:
- `parserlog_error_base` наследуется от `std::runtime_error`, хранит `m_ErrorCode` и былую сигнатуру конструктора `(const std::string&, const int&)` и `GetErrorCode()`; никто в проекте от него не наследуется и не ловит его.
- В `IteratorImpls.hpp` вводится `parserlog::native::core::LinesIterator` с виртуальными `rewind()`, `is_valid() const`, `next()`, `current()` и `Ptr = std::shared_ptr<LinesIterator>`; `CreateIteratorLines` возвращает `LinesIterator::Ptr`. `CIteratorLines` реализует этот интерфейс как раньше.
- В `current()` при невалидной позиции бросается `std::out_of_range` вместо `baseex::core::exceptions::iterator_out_of_range_error` (исключение нигде не ловится и тестами не проверяется; факт выброса сохраняется).
- `baseex_core` убирается из `target_link_libraries` в `core` и `model`; `Pdh` и `baseex_core_test` исчезают.
Альтернатива — вендорить `baseex` в `third_party` с патчем его `googletest/CMakeLists.txt` — отклонена как более тяжёлая и всё равно требующая правок вендоренного кода.

**2. Вендорить `googletest` в `third_party/googletest`.**
Копируется дерево из уже собранного `.build/.../googletest_src` без `.git`, с `LICENSE` и без локальных модификаций (их нет). Рядом `third_party/README.md`: источник, коммит `784e0bed096412f1ce2e623283478ad0019411a8`, версия 1.18.0, отсутствие локальных правок. Подключение — `add_subdirectory(third_party/googletest)` в корне до компонентов. Git submodules и `FetchContent` отклонены: чистый клон всё равно потребовал бы сеть или `--recursive`.
Перед подключением выставляются `gtest_force_shared_crt ON` (как сейчас), `INSTALL_GTEST OFF` (не нужны установочные цели), `BUILD_GMOCK OFF` (gmock нигде не используется). Тесты линкуются с импортируемой целью `GTest::gtest` (создаётся googletest). Собственные тесты googletest по умолчанию выключены (`gtest_build_tests OFF`).

**3. Явные `CMakeLists.txt` в компонентах вместо `cmakebase`.**
Корневой `CMakeLists.txt`:
- `cmake_minimum_required(VERSION 3.21 FATAL_ERROR)`, `project(parserlog.native C CXX)`, `CMAKE_CXX_STANDARD 17`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`, `CMAKE_DISABLE_SOURCE_CHANGES ON`, `CMAKE_DISABLE_IN_SOURCE_BUILD ON`;
- `CMAKE_ARCHIVE_OUTPUT_DIRECTORY = ${CMAKE_BINARY_DIR}/lib`, `CMAKE_RUNTIME_OUTPUT_DIRECTORY = ${CMAKE_BINARY_DIR}/bin`; без переопределения `CMAKE_CONFIGURATION_TYPES` (используются стандартные конфигурации VS, включая `Release`);
- `find_package(Threads REQUIRED)`, `enable_testing()`, `add_subdirectory(third_party/googletest)` и компоненты `model`, `core`, `cli`;
- без `configure_file` версии, `CMAKE_INSTALL_PREFIX` и install-правил.

Компоненты:
- `model/CMakeLists.txt`: `add_library(parserlog.native_model STATIC ...)` (маски `file(GLOB ... CONFIGURE_DEPENDS ...)`: заголовки `include/parserlog.native/model/*.hpp`, исходники `src/*.cpp`), `target_include_directories(... PUBLIC include)`, `parserlog.native_model_test` (маска `test/*.cpp`) с `GTest::gtest` и `Threads::Threads`, `add_test(NAME parserlog.native_model COMMAND ... --gtest_output=xml:parserlog.native_model_test.xml)`.
- `core/CMakeLists.txt`: `add_library(parserlog.native_core STATIC ...)` (маски: заголовки `include/parserlog.native/core/*.hpp`, исходники `src/Iterators/*.cpp`), `target_include_directories(... PUBLIC include)`, `target_link_libraries(... PUBLIC parserlog.native_model)`, тест (маска `test/*.cpp`) с `parserlog.native_core`, `GTest::gtest`, `Threads::Threads`, `add_test(NAME parserlog.native_core ...)`.
- `cli/CMakeLists.txt`: `parserlog.native_cli_lib` как `STATIC` из `include/cli/*.hpp` (маска, заголовки попадают в цель и отображаются в VS) и `src/*.cpp` (маска, `src/main.cpp` исключается через `list(REMOVE_ITEM ...)`), `target_include_directories(... PUBLIC include)`, линковка только `Threads::Threads` и `kernel32` на Windows; `parserlog.native_cli` из `src/main.cpp` с линковкой `parserlog.native_cli_lib` и `Threads::Threads`; `parserlog.native_cli_test` из `test/*.cpp` и `test/*.hpp` (маски) с `parserlog.native_cli_lib`, `Threads::Threads`, `GTest::gtest`; `add_test(NAME parserlog.native_cli ...)`.
- Во всех компонентах списки файлов задаются масками `file(GLOB ... CONFIGURE_DEPENDS ...)` вместо пофайлового перечисления; `CONFIGURE_DEPENDS` заставляет CMake перепроверять каталог при сборке, поэтому новые файлы подхватываются без правки `CMakeLists.txt`. Для `source_group(TREE ...)` используются те же списки файлов.
- Для сохранения структуры файлов в VS в каждой цели при необходимости используется `source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ...)`; на функциональность не влияет.

Удаляются `cmakebase/CMakeLists.base`, все `CMakeLists.vars`, `version/version.hpp.cmake.in` (и пустой `version/`).

**4. Совместимость с VS 2022 без пресетов.**
`README.md` описывает генерацию из пустой папки (`md .build`, `cd .build`, `cmake .. -G "Visual Studio 17 2022" -A x64`, `cmake --build . --config Release`, `ctest --test-dir . -C Release`), упоминает, что сборка офлайн и что после конфигурации можно открыть `parserlog.native.sln` в VS 2022. Никаких `CMakePresets.json`/`CMakeUserPresets.json` не добавляется; `cmake_minimum_required(3.21)` соответствует минимальной версии CMake с генератором `Visual Studio 17 2022`.

## Risks / Trade-offs

- **Генератор `Visual Studio 17 2022` не проверяется на машине разработки (только VS 2026 Build Tools)** → используются только стандартные возможности CMake 3.21 и обычный Visual Studio-генератор; локально проверяется та же ручная схема на генераторе `Visual Studio 18 2026`, офлайн-конфигурация и сборка `Release`; пользователь/CI проверяют на машине с VS 2022.
- **Меняются публичные типы `parserlog.native_core` (`CreateIteratorLines`, базовый класс `parserlog_error_base`)** → ни `cli`, ни тесты их не используют; изменение отмечено в proposal как BREAKING; при необходимости внешний слой совместимости добавляется отдельно.
- **Тип исключения при невалидной позиции меняется на `std::out_of_range`** → факт выброса сохранён, тестами не проверяется; при желании легко добавить собственный класс исключения.
- **Вендоринг googletest увеличивает репозиторий примерно на 4,2 МБ** → коммит закреплён и задокументирован в `third_party/README.md`; обновление выполняется вручную заменой каталога.
- **Существующий `.build` содержит кэш старого генератора** → все каталоги сборки в `.gitignore`; после изменения нужно использовать новый/пустой каталог (или удалить старый `CMakeCache.txt`).
- **`BUILD_GMOCK OFF` убирает цель `GTest::gmock`** → сейчас gmock нигде не используется; при появлении моков достаточно включить опцию обратно.

## Migration Plan

Изменение применяется одним коммитом; после него проект собирается без сети в новом каталоге сборки. Откат — `git revert`. Старые каталоги сборки (`.build` и т.п.) не переносятся: их содержимое игнорируется git и при необходимости удаляется вручную.
