# Proposal

## Why

В проекте нет автоматического запуска тестов, сборки установщика и публикации релизов: проверки и упаковка выполняются вручную, а узнаваемой версии у CLI нет. Нужно повторить проверенный процесс LogGrokX, адаптированный к C++/CMake CLI под Windows x64 и x86.

## What Changes

- Добавляется GitHub Actions workflow `run-tests.yml`: сборка и запуск CTest в Debug и Release (x64) на push/PR в `master`, публикация GTest XML-отчётов артефактом и отдельная проверка компиляции Inno Setup-скрипта.
- Добавляется workflow `build_upload.yml` (`workflow_dispatch`): Release-сборка, тесты и загрузка артефакта сборки.
- Добавляется workflow `release.yml` (тег `v*` или `workflow_dispatch` с версией): валидация SemVer, тесты, сборка x64 и x86, smoke-тест версии, ZIP-архивы, два установщика Inno Setup, опциональная подпись кода, `SHA256SUMS.txt` и GitHub Release.
- Добавляется Inno Setup-скрипт `installer/parserlog.native.iss`: установка `parserlog.native_cli.exe`, добавление каталога установки в `PATH`, per-user по умолчанию с опцией all-users, стандартный деинсталлятор; без ярлыков и файловых ассоциаций.
- В CMake и CLI добавляется версия: `-DPARSERLOG_VERSION` (по умолчанию `0.0.0-dev`), флаг `--version`, вывод версии в `--help` и smoke-проверка в релизе.
- README дополняется разделами о тестировании, установке и релизах.

Вне рамок: автообновление внутри CLI, бенчмарки, отчёт покрытия, ярлыки и файловые ассоциации, Linux/macOS.

## Capabilities

### New Capabilities
- `release-pipeline`: автоматические тесты, сборка артефактов и установщиков, версионирование и публикация GitHub-релизов.

### Modified Capabilities
- `trace-search-cli`: добавляется аргумент `--version`, выводящий версию сборки и завершающийся с кодом 0; описание справки `--help` дополняется упоминанием `--version`.

## Impact

- Новые файлы: `.github/workflows/run-tests.yml`, `.github/workflows/build_upload.yml`, `.github/workflows/release.yml`, `installer/parserlog.native.iss`, версия в CMake/CLI.
- Изменяемые файлы: `CMakeLists.txt`, `cli/CMakeLists.txt`, `cli/include/cli/CliArgs.hpp`, `cli/src/CliArgs.cpp`, `cli/src/main.cpp`, тесты `cli/test/CliArgs_test.cpp`, `README.md`.
- Внешние зависимости CI: GitHub Actions (checkout, upload-artifact, softprops/action-gh-release), Inno Setup 6.7.1 через Chocolatey, опциональные секреты `CODESIGN_CERTIFICATE` и `CODESIGN_CERTIFICATE_PASSWORD`.
