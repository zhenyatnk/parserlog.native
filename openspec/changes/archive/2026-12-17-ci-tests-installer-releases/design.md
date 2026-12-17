# Design

## Context

См. `proposal.md` — Why. Текущее состояние: CMake 3.21 + C++17, Visual Studio 2022, офлайн-googletest, три CTest-набора (`model`, `core`, `cli`), единственный исполняемый файл `parserlog.native_cli.exe`. В `.github/` и `installer/` ничего нет, версия не задана. Целевые платформы — Windows x64 и x86. Процесс повторяет структуру workflow из LogGrokX.

## Goals / Non-Goals

**Goals:**
- Тесты в CI на push/PR (Debug и Release, x64) с XML-отчётами и проверкой компиляции установщика.
- Стабильные релизы по тегу `v*` или ручному запуску: x64/x86 установщики и ZIP-архивы с контрольными суммами.
- Установщик ставит CLI в `PATH` и корректно убирает запись при удалении.
- Самодостаточный exe без зависимости от перераспространённого VC++ Runtime.

**Non-Goals:**
- Автообновление, бенчмарки, покрытие кода, Linux/macOS, ярлыки и файловые ассоциации.

## Decisions

### Workflows

- `run-tests.yml`: `on: push/pull_request [master]`; job `build_and_test` с матрицей `Debug`, `Release`, `runs-on: windows-latest`, generator `-G "Visual Studio 17 2022" -A x64`, `cmake --build .build --config <Cfg>`, `ctest --test-dir .build -C <Cfg> --output-on-failure`. XML-отчёты GTest (`*_test.xml` в каталогах сборки подпроектов) загружаются `actions/upload-artifact` с именем `test-results-<Cfg>`.
- `run-tests.yml`: job `installer_compile` устанавливает Inno Setup 6.7.1 (`choco install innosetup --version=6.7.1 -y --no-progress`), создаёт заглушку exe и компилирует `installer/parserlog.native.iss` с `/DMyAppVersion=0.0.0`, как в LogGrokX.
- `build_upload.yml`: `workflow_dispatch`, Release-сборка x64, тесты, загрузка артефакта `parserlog.native-build-<run_number>` из `build/bin/Release`.
- `release.yml`: `on: push tags v*` и `workflow_dispatch` с обязательным `version`; `permissions: contents: write`; `concurrency: release-${{ github.ref }}`. Шаги: валидация SemVer (`^\d+\.\d+\.\d+([-+][0-9A-Za-z.-]+)?$`) и нормализация тега (добавить `v`, если нет), тесты, сборка x64 и Win32 (`-DPARSERLOG_VERSION=<version>`), smoke-тест `--version` для обеих сборок, ZIP-архивы, компиляция двух установщиков (`x64` и `x86`), опциональная подпись, `SHA256SUMS.txt`, загрузка артефакта, создание GitHub Release через `softprops/action-gh-release`.

### Версия

- В корневом `CMakeLists.txt`: `set(PARSERLOG_VERSION "0.0.0-dev" CACHE STRING "Project version")`; для `parserlog.native_cli_lib` добавляется `target_compile_definitions(... PRIVATE PARSERLOG_VERSION="${PARSERLOG_VERSION}")`.
- В `cli` добавляется функция `versionText()` (в `CliArgs.hpp/.cpp`), возвращающая строку версии; `CliParseResult::Status` получает значение `Version`; `parseCliArgs` распознаёт `--version` до разбора конфига/файла; `main` печатает версию и возвращает 0. `helpText()` включает `--version`.
- Альтернатива — генерируемый `config.h` через `configure_file`: отвергнута как лишний файл ради одной строки; compile definition проще и работает с MSVC при экранировании кавычек.

### Самодостаточность exe

- Задать в корневом `CMakeLists.txt` `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"` (статический CRT `/MT`). Тогда exe и ZIP/установщик не требуют VC++ Redistributable на чистой машине, как self-contained сборки LogGrokX. Альтернатива — оставить `/MD` и класть redist в установщик: сложнее и увеличивает установщик.

### Установщик

- `installer/parserlog.native.iss`: `PrivilegesRequired=lowest`, `PrivilegesRequiredOverridesAllowed=dialog`, `DefaultDirName={autopf}\parserlog.native` (per-user по умолчанию, Program Files при выборе all-users), `ArchitecturesAllowed`/`ArchitecturesInstallIn64BitMode` параметризуются через `/D` (`x64compatible` / `x86compatible` и пустая строка для x86 на 64-битной ОС), отдельные `AppId` для x64 и x86, `ChangesEnvironment=yes`, `OutputBaseFilename=parserlog.native-{#MyAppVersion}-{#MyArchSuffix}-setup`.
- `[Files]`: только `parserlog.native_cli.exe` (и при наличии сопутствующих файлов — по списку).
- `[Tasks]`/`[Icons]`/ассоциаций нет.
- `PATH`: изменяется через `[Registry]`/`[Code]` в зависимости от режима установки — `HKCU\Environment` для per-user, `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment` для all-users, тип `expandsz`. При установке каталог добавляется, только если его ещё нет (без дублирования); при удалении удаляется только запись, добавленная установщиком, остальные элементы `PATH` сохраняются. Пустой/отсутствующий `PATH` обрабатывается корректно.
- Альтернатива — `[Registry] ValueData: "{olddata};{app}"` без кода: плохо переживает деинсталляцию и дубликаты, поэтому отвергнута.

### Артефакты и подпись

- Имена: `parserlog.native-<version>-x64-setup.exe`, `parserlog.native-<version>-x86-setup.exe`, `parserlog.native-<version>-win-x64.zip`, `parserlog.native-<version>-win-x86.zip`, `SHA256SUMS.txt`.
- Подпись — как в LogGrokX: `signtool.exe` из Windows Kits, если заданы `CODESIGN_CERTIFICATE` (base64 pfx) и `CODESIGN_CERTIFICATE_PASSWORD`; иначе шаг пропускается. Подписываются `*-setup.exe` до генерации `SHA256SUMS.txt`.
- `SHA256SUMS.txt` генерируется после подписи и архивов, формат `<HASH>  <name>`.

## Risks / Trade-offs

- [Сборка под Win32 может выявить непортируемые места в CLI] → проверить локально/в первом прогоне `release.yml`; при необходимости добавить x86 в матрицу тестов до релиза.
- [Правка `PATH` в реестре может повредить пользовательскую среду] → читать существующее значение, дописывать только отсутствующий каталог, при удалении убирать только свою запись, широковещательное уведомление через `ChangesEnvironment=yes`.
- [Inno Setup через Chocolatey может измениться/быть недоступен] → версия закреплена (`6.7.1`), как в LogGrokX; при сбое установки job падает явно.
- [Несовпадение версии из-за кэша/кавычек compile definition] → smoke-тест сверяет `--version` с ожидаемой версией до публикации.
- [Длинный `PATH` пользователя] → правка через код без потери существующих записей; при невозможности записи установщик не должен портить значение.
- [Отсутствие секретов подписи] → штатный пропуск шага, неподписанные установщики всё равно публикуются.

## Migration Plan

Изменение аддитивное: существующие локальные команды сборки и тестов не меняются, дефолтная версия локальной сборки — `0.0.0-dev`. Откат — удаление новых файлов и правок версии/CMake; уже опубликованные релизы остаются на GitHub.
