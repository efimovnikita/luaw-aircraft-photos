# 02: Steam auto-detect, инспекция `.orig.dll`, Install / Re-apply / Restore и синхронизация Photo Library

**What to build:** Реализовать полный сквозной сценарий установки, переустановки после обновлений Steam и отката мода через **Companion App**: автоопределение папки *Line Up and Wait* в Steam (с возможностью ручного выбора и сохранения пути), определение точного состояния прокси-DLL и **Original DLL Backup** (`.orig.dll`) без вызова `LoadLibrary`, неразрушающую синхронизацию 68 базовых фотографий + `attribution.json` + дефолтного `aircraft_photos.json` и секцию **Install & Status** в веб-интерфейсе.

**Blocked by:** 01: Каркас C++17, vendored зависимости и zero-resident HTTP-сервер Companion App

**Status:** ready-for-agent

- [ ] Автопоиск Steam находит *Line Up and Wait* через реестр Windows, `libraryfolders.vdf` и `appmanifest_*.acf`, а `POST /api/game-dir` и `POST /api/browse-game-dir` позволяют указать и сохранить ручной путь в `%LOCALAPPDATA%\luaw-aircraft-photos\companion_state.json`.
- [ ] Инспекция DLL по Win32 `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos"`) и BCrypt SHA-256 точно различает состояния: `GameDirNotFound`, `DllMissing`, `OriginalGameDll`, `ProxyActive`, `UpdateAvailable`, `OverwrittenBySteam` и `BrokenMissingOrig` (прокси-DLL без `.orig.dll`).
- [ ] `GET /api/status` возвращает путь к игре, источник пути (`manual`/`auto`/`none`), статус DLL, версии/SHA-256 установленной и `payload` DLL, наличие `.orig.dll`, статус синхронизации базовых фото и версию Companion App.
- [ ] `POST /api/install` безопасно создаёт/обновляет `.orig.dll` только если целевая DLL не является нашей прокси-DLL, блокирует установку с понятной ошибкой при статусе `BrokenMissingOrig`, копирует прокси-DLL из `payload/` через `CopyFileW`, неразрушающе копирует недостающие `.jpg` и `attribution.json` из `payload/aircraft_photos/` (пропуская существующие файлы и `preview.html`) и создаёт `aircraft_photos.json` при отсутствии.
- [ ] `POST /api/restore` восстанавливает оригинальную `libluawgeometry...dll` из `.orig.dll` и удаляет `.orig.dll`, сохраняя **Photo Library** (`aircraft_photos/`) и `aircraft_photos.json`.
- [ ] Веб-интерфейс отображает секцию **Install & Status** (папка игры, *Browse*, *Auto-detect*, бейдж статуса DLL, счётчик фото, кнопки **Install / Enable** / **Re-apply** и **Restore Original**).
- [ ] В `test_companion` (с 4 реальными dummy fixture DLL: `original_v1`, `original_v2`, `mod_v100`, `mod_v110`) покрыты парсинг VDF/ACF и весь жизненный цикл: первичная установка, повторная установка, патч Steam (`OverwrittenBySteam`), обновление версии (`UpdateAvailable`), блокировка `BrokenMissingOrig` и откат `Restore`.
