# Tasks

## 1. Версия сборки и CLI

- [x] 1.1 В корневом `CMakeLists.txt` добавить `PARSERLOG_VERSION` (CACHE STRING, по умолчанию `0.0.0-dev`), статический CRT `CMAKE_MSVC_RUNTIME_LIBRARY` для MSVC и передать версию в `parserlog.native_cli_lib` через compile definition; проверить сборку x64 Debug/Release и отсутствие зависимости exe от `VCRUNTIME140.dll` (`dumpbin /dependents`)
- [x] 1.2 В `CliArgs` добавить `versionText()`, статус `Version` в `CliParseResult` и разбор `--version` до загрузки конфига/файла; вывести `--version` в `helpText()` и обработать статус в `main.cpp`; проверить, что `parserlog.native_cli --version` печатает `0.0.0-dev` и возвращает 0 без файла лога
- [x] 1.3 Добавить тесты в `cli/test/CliArgs_test.cpp` на `--version`, приоритет над файлом/конфигом и упоминание в `--help`; проверить прохождение `ctest --test-dir .build -C Release --output-on-failure`
- [x] 1.4 Проверить сборку с `-DPARSERLOG_VERSION=1.2.3` и вывод `--version` = `1.2.3`, а также сборку под Win32 (`-A Win32`); исправить выявленные несовместимости, если есть

## 2. Установщик Inno Setup

- [x] 2.1 Создать `installer/parserlog.native.iss`: параметры `/D` для версии, архитектуры, `AppId` и каталога исходников; установка `parserlog.native_cli.exe`, `PrivilegesRequired=lowest`, `PrivilegesRequiredOverridesAllowed=dialog`, per-user по умолчанию и all-users через `{autopf}`, без `[Icons]` и файловых ассоциаций; проверить компиляцию через `ISCC.exe` со stub-exe для x64 и x86
- [x] 2.2 Реализовать добавление каталога установки в `PATH` (HKCU для per-user, HKLM для all-users, тип `expandsz`, без дубликатов, `ChangesEnvironment=yes`) и удаление только своей записи при деинсталляции; проверить установку/удаление на локальной машине и сохранность остальных элементов `PATH`
- [x] 2.3 Проверить, что установщик не создаёт ярлыки и ассоциации, а деинсталлятор доступен в списке установленных программ; зафиксировать результат проверки

## 3. GitHub Actions workflows

- [x] 3.1 Создать `.github/workflows/run-tests.yml`: push/PR в `master`, матрица Debug/Release x64 (configure, build, ctest), загрузка XML-отчётов GTest артефактом `test-results-<Cfg>`, отдельный job `installer_compile` с Inno Setup 6.7.1 и stub-exe; проверить синтаксис YAML и локальный прогон эквивалентных команд
- [x] 3.2 Создать `.github/workflows/build_upload.yml`: `workflow_dispatch`, Release-сборка x64, тесты, загрузка артефакта `parserlog.native-build-<run_number>`; проверить синтаксис YAML
- [x] 3.3 Создать `.github/workflows/release.yml`: триггеры `v*` и `workflow_dispatch(version)`, валидация SemVer и вычисление тега/prerelease, тесты, сборка x64 и Win32 с `-DPARSERLOG_VERSION`, smoke-тест `--version`, ZIP-архивы, два установщика, опциональная подпись по секретам `CODESIGN_*`, `SHA256SUMS.txt`, публикация GitHub Release с артефактами; проверить синтаксис YAML и логику определения версии на примерах `v1.2.3`, `1.2.3-beta.1`, `bad`
- [x] 3.4 Обновить `README.md`: разделы о тестировании (`ctest` и CI), установке через setup/архив, `--version`, выпуске релиза по тегу и ручном запуске; проверить, что приведённые команды соответствуют скриптам и CMake

## 4. Интеграционная проверка

- [x] 4.1 Выполнить чистую локальную сборку x64 Debug/Release и Win32 Release, прогнать все CTest-наборы и smoke-проверку `--version`; убедиться, что все команды из README и workflow работают
- [x] 4.2 Проверить установщики x64/x86 на локальной машине (установка, `PATH`, запуск `parserlog.native_cli --help` и `--version` из нового терминала, деинсталляция); убедиться, что `SHA256SUMS.txt` соответствует сгенерированным файлам на тестовой сборке

## Workflow follow-up

- Запушить изменение и убедиться, что `run-tests.yml` проходит на GitHub Actions (push/PR).
- После проверки CI создать тестовый тег/ручной запуск `release.yml` для проверки публикации релиза.
- Архивировать изменение после выполнения задач и проверок.
