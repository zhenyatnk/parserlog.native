# AGENTS.md

Руководство для агентов и разработчиков, работающих с репозиторием `parserlog.native`.

## О проекте

`parserlog.native_cli` — интерактивный терминальный просмотрщик trace-логов: поиск по регулярному выражению ECMAScript с подсветкой совпадений, двухпанельный экран (окружение выделенной строки + список совпадений), копирование окружения и пометки групп. C++17, CMake ≥ 3.21, без внешних зависимостей на этапе сборки (googletest закреплён в репозитории, JSON разбирается собственным парсером `cli/src/Json.*`).

Основная платформа — Windows (MSVC, статический CRT). POSIX-пути (`mmap`, ANSI-терминал, буфер обмена через `wl-copy`/`xclip`/`xsel`) присутствуют в коде, но CI проверяет только Windows.

Полное описание поведения — `README.md`; краткий перечень возможностей — `FEATURES.md`.

## Команды

Сборка всегда out-of-source (in-source запрещён настройкой CMake); стандартный каталог — `.build/` (в `.gitignore`). Все команды — из корня репозитория.

```powershell
# Конфигурация
cmake -S . -B .build -G "Visual Studio 18 2026" -A x64
#   версия сборки: добавить -DPARSERLOG_VERSION=1.2.3 (по умолчанию 0.0.0-dev)

# Сборка
cmake --build .build --config Release --parallel

# Все тесты (наборы: parserlog.native_model, parserlog.native_core, parserlog.native_cli, parserlog.native_cli_functional, parserlog.native_console)
ctest --test-dir .build -C Release --output-on-failure

# Без opt-in набора псевдоконсоли (так делают workflow)
ctest --test-dir .build -C Release -LE console --output-on-failure

# Только набор псевдоконсоли / только процессные функциональные тесты
ctest --test-dir .build -C Release -L console --output-on-failure
ctest --test-dir .build -C Release -R functional --output-on-failure

# Один тест или набор
.build\bin\Release\parserlog.native_cli_test.exe --gtest_filter=CliArgsTest.*
```

- Результаты: исполняемые файлы и тестовые exe — `.build/bin/<Config>/`, статические библиотеки — `.build/lib/<Config>/`. Для отладочной сборки замените `Release` на `Debug`.
- Тесты выполняются за несколько секунд; перед завершением работы сборка и тесты в Release должны проходить.
- Запуск: `.build\bin\Release\parserlog.native_cli.exe <файл лога>`. Интерактивный режим требует терминала; для проверок без терминала используйте `--help` и `--version`.

## Структура репозитория

| Каталог | Содержимое |
| --- | --- |
| `model/` | Статическая библиотека `parserlog.native_model`: структуры данных `LineInfo`, `ThreadInfo`. Заголовки в `model/include/parserlog.native/model/`. |
| `core/` | Статическая библиотека `parserlog.native_core` (зависит от `model`): ранние итераторы и функции разбора (`LinesIterator`, `isLogFormat`, `GetLineInfo`, `GetThreadsInfo`). Источники — только `core/src/Iterators/`. |
| `cli/` | Приложение: библиотека `parserlog.native_cli_lib` (все `cli/src/*.cpp`, кроме `main.cpp`), исполняемый файл `parserlog.native_cli` (`cli/src/main.cpp`), тесты `cli/test/` (unit и in-process, glob нерекурсивный), процессные функциональные тесты `cli/test/functional/` (запускают настоящий exe без консоли) и сценарии в псевдоконсоли `cli/test/console/` (только WIN32, opt-in). Заголовки в `cli/include/cli/`. |
| `installer/` | Скрипт Inno Setup `parserlog.native.iss`; берёт готовый `.exe` из `installer/publish-x64` или `installer/publish-x86`. |
| `.github/workflows/` | `run-tests.yml`, `release.yml`, `build_upload.yml` (см. «CI и релизы»). |
| `openspec/` | Спецификации OpenSpec: актуальные — `openspec/specs/trace-search-cli/spec.md` и `openspec/specs/release-pipeline/spec.md`; завершённые изменения — `openspec/changes/archive/`. |
| `third_party/googletest` | Vendored googletest 1.18.0 (закреплённый коммит, без локальных правок). |
| `README.md`, `FEATURES.md` | Документация пользователя на русском. |

## Где что менять

- **`cli` не зависит от `model` и `core`.** Весь код приложения — разбор формата и конфигурации (`LogFormatParser`, `FormatConfig`, `JsonConfigLoader`, `Json`), файл и индекс строк (`FileView`, `LineMap`), поиск (`SearchEngine`, `SearchMatcher`, `SearchController`), интерфейс (`App`, `ScreenComposer`, `TableView`, `Terminal`, `Navigator`, `ContextBuilder`, `GroupMarks`, `CopyTextBuilder`, `Clipboard`) — находится в `cli/`. Новую функциональность CLI добавляйте туда. `model` и `core` — legacy-код, который по-прежнему собирается и тестируется, но CLI не используется: не связывайте с ним `cli` и не переименовывайте в нём символы без необходимости.
- CMake собирает списки файлов через `file(GLOB ... CONFIGURE_DEPENDS)`: новый `.hpp`/`.cpp` в существующих каталогах подхватывается при следующей сборке, правки `CMakeLists.txt` не нужны. Новые цели, каталоги или файлы вне glob'ов (например, `core/src/` вне `Iterators/`) требуют правки CMake.
- Платформо-зависимый код (`Terminal.cpp`, `Clipboard.cpp`, `FileView.cpp`) разделён `#ifdef _WIN32` / POSIX внутри одного файла; Windows-заголовки подключаются с определённым `NOMINMAX`.
- Терминальный слой разделён на «обвязку» и «чистые функции»: `cli/src/TerminalDecoder.*` содержит декодеры клавиш (`decodeWin32KeyRecord` — TU под `#ifdef _WIN32`; POSIX-декодер `decodePosixKey`/`decodeEscapeSequence` над интерфейсом `ByteSource` — платформо-нейтральный, собирается и тестируется на всех платформах) и построение VT-строки кадра `composeVtFrame` (`std::wstring` на Windows, `std::string` на POSIX). `PlatformTerminal` только читает записи/байты и пишет результат; новую логику разбора ввода или отрисовки добавляйте в `TerminalDecoder.*` как чистую функцию с тестом (`Win32KeyDecoderTest`, `PosixKeyDecoderTest`, `VtFrameTest`), а не в `Terminal.cpp`.
- `PARSERLOG_VERSION` компилируется в `parserlog.native_cli_lib` и (для сверки) в `parserlog.native_cli_functional_test`; `--version` печатает его в stdout без лишнего текста — CI сверяет вывод посимвольно.
- `third_party/googletest` не редактировать; процедура обновления описана в `third_party/README.md`.

## Соглашения по коду

- Отступ — 4 пробела, Allman-скобки (открывающая на новой строке), `#pragma once` вместо include-гардов.
- Порядок include: собственный заголовок, пустая строка, заголовки проекта, пустая строка, стандартная библиотека.
- Пространства имён вложенные: `parserlog { namespace native { namespace cli {`; закрывающие скобки — с комментарием (`} // namespace cli`), как в `cli/`. Файловые помощники — в анонимном пространстве имён.
- В `cli/`: классы и типы — `PascalCase`, функции и методы — `camelCase` (`parseCliArgs`, `groupsInFileOrder`), поля — `m_PascalCase`, параметры — `camelCase` без префиксов, `enum class` с `PascalCase`-значениями. В `model`/`core` сохранён легаси-стиль (`aString`, `GetLineInfo`).
- Ссылки — `const T &name`. Ошибки: исключения (`ConfigError`) для конфигурации, `std::error_code` для файловой системы, `bool` + выходная строка для `LogDocument::open`.
- Строки для пользователя (справка, ошибки, статусы, заголовки областей) — на русском, файлы в UTF-8; в `main` на Windows выставляется `SetConsoleOutputCP(CP_UTF8)`. Тесты проверяют конкретные русские подстроки справки и сообщений, поэтому изменение текста интерфейса может затронуть тесты, README и спецификацию.

## Тесты

- GTest, обычные `TEST(Suite, Name)`; набор называется `<Тема>Test` (`CliArgsTest`, `NavigatorTest`, `TableViewTest`, `GroupMarksTest`, `CopyTextBuilderTest`, `LineFormatterTest` и др.). Файл теста — `cli/test/<Тема>_test.cpp`, начинается с include тестируемого заголовка.
- В каждом наборе свой `test/main.cpp`. Вспомогательные `TempFile`, `TempDir`, `writeFile`, `uniquePath` — в `cli/test/TestUtil.hpp` (пространство имён `parserlog::native::cli::test`); временные файлы создаются в системном каталоге temp.
- Пользовательские сценарии пишутся через помощник `cli/test/ScenarioHarness.hpp` (`ScenarioEnv` — лог во временном файле, `HarnessTerminal`, `FakeClipboard`, `App`; `Scenario` — шаги `press/type/enter/applyPattern/resize` и ожидания `expectScreenContains/expectRowStyle/expectClipboardText/...`). Каждое ожидание нумеруется; при падении печатается номер шага, ожидание и дамп экрана (текст + карта стилей `.` `H` `S` `X` `M` `E` `#` `s`). Тестовые логи — в `cli/test/ScenarioData.hpp`, сценарии из ручного чек-листа — в `ScenarioHarness_test.cpp`; существующие `IntegrationTest` не переписываются.
- Эталонные экраны — `cli/test/golden/*.txt` (UTF-8, LF; дамп кадра из `ScenarioHarness.hpp`), набор `GoldenScreenTest`. При расхождении тест падает с построчным диффом; обновить эталоны после намеренного изменения интерфейса — `$env:PARSERLOG_UPDATE_SNAPSHOTS=1` перед запуском `parserlog.native_cli_test.exe --gtest_filter=GoldenScreenTest.*`, затем прогнать без переменной и проверить дифф эталонов в PR.
- Тесты покрывают аргументы CLI, конфигурацию, разбор формата, поиск, модели интерфейса и интеграцию (`Integration_test.cpp`). Новое поведение CLI сопровождайте тестом в соответствующем файле.
- Процессные функциональные тесты — в `cli/test/functional/` (отдельный exe `parserlog.native_cli_functional_test`, CTest-набор `parserlog.native_cli_functional` с меткой `functional`). Они запускают настоящий `parserlog.native_cli.exe` без консоли через `ProcessRunner.hpp` (пайпы, `DETACHED_PROCESS`, таймаут с `TerminateProcess`); путь к exe приходит первым аргументом тестового exe, ожидаемая версия — через compile definition `PARSERLOG_VERSION`. В подкаталоги `cli/test/` попадают только свои цели: glob `parserlog.native_cli_test` нерекурсивный.
- Сценарии в настоящей псевдоконсоли — в `cli/test/console/` (только `WIN32`; exe `parserlog.native_console_test`, CTest-набор `parserlog.native_console` с меткой `console`). `PseudoConsole.hpp` оборачивает `CreatePseudoConsole`/`ResizePseudoConsole` и запуск процесса (`STARTF_USESTDHANDLES` с NULL-дескрипторами — иначе дочерний процесс получает невалидные значения дескрипторов родителя, см. «Результат спайка» в `openspec/changes/.../design.md`), `VtScreen.hpp` — толлерантный VT-эмулятор, `ConsoleSession` — ожидания «пока не содержит X» с таймаутом. Сценарии с `Ctrl+C` при выделенной строке пишут в реальный буфер обмена (побочный эффект задокументирован в README); чтение и сверка буфера — отдельный сценарий. Набор opt-in: workflow запускают `ctest -LE console`, вручную — `ctest -L console`.
- XML-отчёты `*_test.xml` пишутся в каталог сборки (`model`/`core`/`cli` — в `.build/<цел>/`, `functional`/`console` — рядом с exe в `.build/bin/<Config>/`) и публикуются в CI как артефакты.

## Документация и спецификации

- `README.md` — исчерпывающее описание поведения (аргументы, JSON-схема конфига, экран, горячие клавиши, POSIX-ограничения, производительность). `FEATURES.md` — краткий перечень со ссылками на разделы README. Код, документация и спецификация держатся синхронными: при изменении видимого пользователю поведения обновляйте соответствующий раздел README (и `FEATURES.md`, если меняется перечень возможностей).
- Нетривиальные изменения поведения велись через OpenSpec (см. `openspec/changes/archive/`). Для новых изменений такого рода используйте workflow OpenSpec (proposal → specs/design → tasks → apply → archive). Требования в спецификациях — на русском, в формате Requirement/Scenario.
- Сообщения коммитов — на русском в повелительном наклонении («Добавить …», «Упростить …», «Переименовать …»). Работа идёт через pull request в `master` со squash-merge, в заголовке — номер PR.

## CI и релизы

- `run-tests.yml` — на push и pull request в `master`: сборка x64 в Debug и Release, CTest с `ctest -LE console` (набор псевдоконсоли `parserlog.native_console` — opt-in, запускается вручную), артефакты `test-results-Debug`/`test-results-Release`; отдельный job компилирует `installer/parserlog.native.iss` с заглушкой exe и версией `0.0.0` (Inno Setup 6.7.1).
- `release.yml` — по тегу `v*` или вручную с параметром `version`: проверка SemVer, сборка x64 и Win32 с `PARSERLOG_VERSION`, тесты (`ctest -LE console`), сверка `--version`, установщики (из `installer/publish-x64` и `publish-x86`), zip-архивы, `SHA256SUMS.txt`, GitHub Release (версия с суффиксом вроде `-beta.1` публикуется как prerelease). Подпись установщиков — только при заданных секретах `CODESIGN_CERTIFICATE*`.
- `build_upload.yml` — ручная Release-сборка x64 с тестами (`ctest -LE console`), артефакт `parserlog.native-build-<номер запуска>`.
- Каталоги сборки и артефактов (`.build/`, `build-x64/`, `build-x86/`, `artifacts/`, `installer/publish-*/`) находятся в `.gitignore` — не коммитить их содержимое.

## Чего избегать

- Не добавлять внешние зависимости через `FetchContent` или менеджеры пакетов — сборка должна оставаться офлайн, зависимости закрепляются в `third_party/`.
- Не менять формат вывода `--version`, коды возврата CLI (0 — успех, `--help`, `--version`; 1 — ошибка конфигурации или открытия файла; 2 — ошибка аргументов), имена целей CMake и тестов CTest — на них опираются CI, README и спецификация.
- Не редактировать `third_party/googletest`.
- Не изменять поведение, описанное в `openspec/specs`, без обновления спецификации.
