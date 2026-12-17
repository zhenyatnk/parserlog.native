# Сторонние зависимости

## googletest

- Источник: <https://github.com/google/googletest.git>
- Закреплённый коммит: `784e0bed096412f1ce2e623283478ad0019411a8`
- Версия: 1.18.0 (`GOOGLETEST_VERSION` в `googletest/CMakeLists.txt`)
- Каталог: `third_party/googletest` (полное дерево исходников без `.git`, с `LICENSE`)
- Локальные правки: отсутствуют

Проект подключает `googletest` через `add_subdirectory(third_party/googletest)` и собирает только библиотеку `gtest` (`BUILD_GMOCK OFF`, `INSTALL_GTEST OFF`). Для обновления нужно заменить каталог `third_party/googletest` деревом нового коммита и обновить поля выше.
