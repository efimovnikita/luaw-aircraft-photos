# 01: Каркас C++17, vendored зависимости и zero-resident HTTP-сервер Companion App

**What to build:** Подготовить сборку `luaw-aircraft-photos.exe` рядом с существующей C-библиотекой прокси-DLL и реализовать минимальный рабочий zero-resident **Companion App**: локальный HTTP-сервер на `127.0.0.1:<ephemeral>` со встроенной HTML-страницей, защитой CSRF, single-instance поведением (повторный запуск открывает уже существующую вкладку), SSE/heartbeat и автовыходом через ~7 секунд после закрытия браузера.

**Blocked by:** None (can start immediately)

**Status:** ready-for-agent

- [ ] Сборка через CMake (MSVC x64, static CRT `/MT`, C + C++17) собирает как существующую прокси-DLL (`libluawgeometry.windows.template_release.x86_64.dll`), так и исполняемый файл `luaw-aircraft-photos.exe` с встроенным манифестом `asInvoker` и Win32 `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos Companion"`, `FileVersion = "<LUAW_VERSION>.0"`).
- [ ] Существующие C-тесты `test_photo_core` продолжают собираться и проходить в `ctest` без изменений рантайм-кода прокси-DLL.
- [ ] `CompanionServer` биндится строго к `127.0.0.1` на эфемерный порт, отдаёт встроенную HTML-страницу по `GET /` с инъекцией `<meta name="csrf-token" content="...">` и отклоняет мутирующие запросы (`POST`/`DELETE`) без валидного заголовка `X-CSRF-Token` кодом `403`.
- [ ] Реализованы `GET /api/events` (SSE), `POST /api/heartbeat`, `POST /api/shutdown` и auto-exit watchdog (сервер корректно завершается по истечении настраиваемого таймаута после отключения последнего клиента).
- [ ] Точка входа `wWinMain` использует именованный мьютекс `Local\LUAW_Aircraft_Photos_Companion` и файл `ui.port` в `%LOCALAPPDATA%\luaw-aircraft-photos\`, открывает URL в системном браузере и при повторном запуске переоткрывает существующую вкладку вместо создания дубликата процесса.
- [ ] Интеграционный тест `test_companion` в `ctest` проверяет старт сервера, выдачу `GET /` с CSRF-токеном, отказ без CSRF, `/api/shutdown` и срабатывание auto-exit watchdog.
