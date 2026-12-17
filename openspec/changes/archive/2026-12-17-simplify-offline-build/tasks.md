# Tasks

## 1. Вендоринг googletest и удаление сетевых загрузок

- [x] 1.1 Скопировать дерево `googletest` из `.build/baseex/baseex_build/googletest/googletest_src` в `third_party/googletest` без каталога `.git`; проверить наличие `CMakeLists.txt`, `googletest/`, `googlemock/`, `LICENSE` и отсутствие `.git` внутри, сверить версию `GOOGLETEST_VERSION 1.18.0` и коммит `784e0bed096412f1ce2e623283478ad0019411a8`
- [x] 1.2 Создать `third_party/README.md` с источником (`https://github.com/google/googletest.git`), закреплённым коммитом `784e0bed096412f1ce2e623283478ad0019411a8`, версией 1.18.0 и пометкой об отсутствии локальных правок; проверить, что описание совпадает с фактическим содержимым каталога
- [x] 1.3 Удалить `baseex/CMakeLists.txt` и `baseex/CMakeLists.txt.in`; проверить, что в CMake-файлах репозитория (`git grep -n -E 'ExternalProject|FetchContent|execute_process|github\.com' -- '*.txt' '*.cmake' '*.in'`) не осталось сетевых загрузок

## 2. Замена использований baseex в core

- [x] 2.1 Переписать `core/include/parserlog.native/core/BaseExceptions.hpp`: `parserlog_error_base` наследуется от `std::runtime_error`, сохраняет конструктор `(const std::string&, const int&)` и `GetErrorCode()`, включает `<stdexcept>` и `<string>`; проверить, что `git grep -n baseex -- core/include` не находит вхождений
- [x] 2.2 В `core/include/parserlog.native/core/IteratorImpls.hpp` ввести `parserlog::native::core::LinesIterator` (`Ptr`, `rewind`, `is_valid`, `next`, `current`) и объявить `CreateIteratorLines` возвращающим `LinesIterator::Ptr`; проверить, что заголовок не включает `baseex` и содержит все нужные стандартные заголовки (`<memory>`, `<string>`, `<fstream>`)
- [x] 2.3 Переписать `core/src/Iterators/IteartorLines.cpp`: `CIteratorLines` реализует `LinesIterator`, в `current()` при невалидной позиции бросает `std::out_of_range`; проверить, что `git grep -n baseex -- core model cli` не находит вхождений в исходниках и заголовках

## 3. Явные CMakeLists.txt вместо cmakebase

- [x] 3.1 Переписать `model/CMakeLists.txt` на явные `add_library(parserlog.native_model ...)` (файлы задаются масками `file(GLOB ... CONFIGURE_DEPENDS ...)`: заголовки `include/parserlog.native/model/*.hpp`, исходники `src/*.cpp`), `target_include_directories(... PUBLIC include)`, `add_executable(parserlog.native_model_test ...)` (тесты `test/*.cpp` с той же маской) с линковкой `parserlog.native_model`, `GTest::gtest`, `Threads::Threads` и `add_test(NAME parserlog.native_model COMMAND ... --gtest_output=xml:parserlog.native_model_test.xml)`; удалить `model/CMakeLists.vars`; сверить, что маски находят все файлы из удаляемого `CMakeLists.vars`
- [x] 3.2 Переписать `core/CMakeLists.txt` на явные `add_library(parserlog.native_core ...)` (маски `file(GLOB ... CONFIGURE_DEPENDS ...)`: заголовки `include/parserlog.native/core/*.hpp`, исходники `src/Iterators/*.cpp`), `target_include_directories(... PUBLIC include)`, `target_link_libraries(... PUBLIC parserlog.native_model)`, тест `parserlog.native_core_test` (маска `test/*.cpp`) с `parserlog.native_core`, `GTest::gtest`, `Threads::Threads` и `add_test(NAME parserlog.native_core ...)`; удалить `core/CMakeLists.vars`; сверить, что маски находят все файлы из удаляемого `CMakeLists.vars`
- [x] 3.3 Переписать `cli/CMakeLists.txt` на явные `parserlog.native_cli_lib` (STATIC, маски `file(GLOB ... CONFIGURE_DEPENDS ...)`: заголовки `include/cli/*.hpp`, исходники `src/*.cpp` кроме `src/main.cpp` через `list(REMOVE_ITEM ...)`, `target_include_directories(... PUBLIC include)`, линковки только `Threads::Threads` и `kernel32` на Windows), `parserlog.native_cli` (`src/main.cpp` + `parserlog.native_cli_lib`, `Threads::Threads`) и `parserlog.native_cli_test` (маски `test/*.cpp`, `test/*.hpp` + `parserlog.native_cli_lib`, `Threads::Threads`, `GTest::gtest`) с `add_test(NAME parserlog.native_cli ...)`; удалить `cli/CMakeLists.vars` и проверить, что в `cli` не осталось линковок с `parserlog.native_core`/`parserlog.native_model` и что маска `include/cli/*.hpp` находит все заголовки компонента
- [x] 3.4 Переписать корневой `CMakeLists.txt`: `cmake_minimum_required(VERSION 3.21 FATAL_ERROR)`, `project(parserlog.native C CXX)`, C++17 глобально, `CMAKE_ARCHIVE_OUTPUT_DIRECTORY`/`CMAKE_RUNTIME_OUTPUT_DIRECTORY` в `lib`/`bin`, без переопределения `CMAKE_CONFIGURATION_TYPES` и без `CMAKE_INSTALL_PREFIX`; `find_package(Threads REQUIRED)`, `enable_testing()`, `gtest_force_shared_crt ON`, `INSTALL_GTEST OFF`, `BUILD_GMOCK OFF`, `add_subdirectory(third_party/googletest)` и компоненты `model`, `core`, `cli`; удалить корневой `CMakeLists.vars`, `cmakebase/CMakeLists.base`, `version/version.hpp.cmake.in` (и пустой `version/`); проверить, что `git grep -n -E 'cmakebase|CMakeLists\.vars|version\.hpp\.cmake' -- ':!openspec'` не находит ссылок
- [x] 3.5 Обновить `README.md`: генератор `Visual Studio 17 2022`, команды `md .build` / `cd .build` / `cmake .. -G "Visual Studio 17 2022" -A x64` / `cmake --build . --config Release` / `ctest --test-dir . -C Release`, упоминание офлайн-сборки, открытия `parserlog.native.sln` в VS 2022 и сохранённых именах целей; проверить, что все описанные команды и имена целей соответствуют новым `CMakeLists.txt`

## 4. Интеграционная проверка

- [x] 4.1 В новом пустом каталоге выполнить конфигурацию `cmake -S . -B <fresh> -G "Visual Studio 18 2026" -A x64` (на машине разработки нет VS 2022; генератор VS 2026 проверяет ту же ручную схему) и убедиться, что она проходит без сетевых обращений и в кэше присутствуют конфигурации `Debug`, `Release` и `RelWithDebInfo`
- [x] 4.2 Собрать `cmake --build <fresh> --config Release` и проверить наличие `parserlog.native_cli.exe` в `<fresh>/bin/Release/`, библиотек в `<fresh>/lib/Release/` и отсутствие цели `baseex_core_test`
- [x] 4.3 Запустить `ctest --test-dir <fresh> -C Release --output-on-failure` и убедиться, что тесты `parserlog.native_model`, `parserlog.native_core`, `parserlog.native_cli` присутствуют и проходят
- [x] 4.4 Удалить временный каталог `<fresh>` и проверить `git status`, что в рабочем дереве остались только ожидаемые изменения из tasks и артефакты change

## Workflow follow-up

- На машине с установленной Visual Studio 2022 проверить ручную сборку из пустой папки: `md .build`, `cd .build`, `cmake .. -G "Visual Studio 17 2022" -A x64`, `cmake --build . --config Release`, `ctest --test-dir . -C Release --output-on-failure`, затем открыть `.build/parserlog.native.sln` в VS 2022 и собрать проект.
- При необходимости архивировать change после выполнения задач и проверок.
