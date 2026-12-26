# 02: Единый build.ps1 (автопоиск Steam, безопасный -Install/-Restore) и aircraft_photos.example.json

**What to build:** Объединить сборку, тестирование, установку и откат в единый `build.ps1` (`-Test`, `-Install`, `-Restore`, `-GameDir`, `-Config`, `-BuildDir`, `-Version`) по образцу `luaw-mistral-voice`, с автопоиском папки *Line Up and Wait* через Steam, безопасным созданием/обновлением `.orig.dll` по проверке Win32 `VERSIONINFO` (без зависимости от локального `backup/`), неразрушающей синхронизацией 68 фото + `attribution.json` и созданием дефолтного `aircraft_photos.json` из `aircraft_photos.example.json`; удалить устаревшие `deploy.ps1` и `restore_backup.ps1`.

**Blocked by:** 01: CMake-сборка, Win32 VERSIONINFO и прогон ctest

**Status:** ready-for-agent

- [ ] В корне создан `aircraft_photos.example.json` со схемой по умолчанию (`window_x: -1`, `window_y: -1`, `photos_dir: "aircraft_photos"`).
- [ ] `.\build.ps1 -Test -Version 1.0.0` собирает проект через CMake, прогоняет `ctest` и проверяет наличие собранной DLL.
- [ ] На изолированной временной директории `-GameDir <temp>` с фиктивной оригинальной DLL первичная установка `.\build.ps1 -Install -GameDir <temp>` сохраняет оригинал в `.orig.dll`, устанавливает прокси-DLL, копирует 68 JPG + `attribution.json` (пропуская `preview.html`) и создаёт `aircraft_photos.json`.
- [ ] Повторная установка `.\build.ps1 -Install -GameDir <temp>` не перезаписывает `.orig.dll` прокси-библиотекой и сохраняет пользовательские файлы в `aircraft_photos/` и изменённый `aircraft_photos.json`.
- [ ] При симуляции обновления Steam (подмене целевой DLL на новый «оригинал» с другим `ProductName`) повторный `-Install` обновляет `.orig.dll` новым оригиналом перед копированием прокси.
- [ ] Команда `.\build.ps1 -Restore -GameDir <temp>` восстанавливает целевую DLL из `.orig.dll` и удаляет `.orig.dll`.
- [ ] Устаревшие скрипты `deploy.ps1` и `restore_backup.ps1` удалены; в `build.ps1` нет захардкоженных локальных путей (`X:\Steam`, `C:\Users\--`).
