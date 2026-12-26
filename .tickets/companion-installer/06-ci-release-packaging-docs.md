# 06: CI/Release пайплайн, `packaging/README.txt`, обновление `build.ps1` и документации

**What to build:** Завершить инфраструктуру сборки, упаковки и публикации релизов по полной аналогии с `luaw-mistral-voice`: настроить GitHub Actions workflow для автоматической MSVC-сборки, тестов, аудита `VERSIONINFO`/ZIP и публикации GitHub Releases по тегу `v*`, добавить `packaging/README.txt`, обновить локальный `build.ps1` и англоязычный `README.md`.

**Blocked by:** 03: Настройки (`aircraft_photos.json`), открытие папки и просмотр логов (`aircraft_photos.log`), 05: Онлайн-поиск 3 превьюшек на Wikimedia Commons и скачивание в Photo Manager

**Status:** ready-for-agent

- [ ] Добавлен `.github/workflows/release.yml` на `windows-latest`: сборка MSVC x64 Release без UPX с инъекцией `LUAW_VERSION` из тега `vX.Y.Z`, прогон `ctest`, проверка Win32 `VERSIONINFO` обоих бинарников (`luaw-aircraft-photos.exe` и `libluawgeometry.windows.template_release.x86_64.dll`), упаковка `LUAW-Aircraft-Photos-<tag>-win64.zip`, проверка отсутствия запрещённых файлов игры/секретов, генерация `SHA256SUMS.txt` и публикация GitHub Release по тегам `v*`.
- [ ] Релизный ZIP содержит ровно `luaw-aircraft-photos.exe`, `payload/libluawgeometry.windows.template_release.x86_64.dll`, `payload/aircraft_photos/*.jpg` (68 файлов), `payload/aircraft_photos/attribution.json` и `README.txt`.
- [ ] Добавлен `packaging/README.txt` с краткой инструкцией для Steam-игроков (распаковка целиком, запуск `luaw-aircraft-photos.exe`, Install / Re-apply после патча Steam / Restore Original, Photo Manager, проверка `SHA256SUMS.txt`).
- [ ] Обновлён `build.ps1`: собирает оба таргета (DLL + Companion App), поддерживает `-Test`, `-Install`, `-Restore`, `-GameDir`, `-Version`.
- [ ] Обновлён `README.md`: инструкция установки для Steam-игроков через `luaw-aircraft-photos.exe`, описание **Photo Manager** (локальные файлы + on-demand Wikimedia Commons), обновлённый раздел **Privacy** (0 сетевых запросов в прокси-DLL, только on-demand Wikimedia в Companion App), а также разделы **Releases / SignPath.io / Nexus Mods** по образцу `luaw-mistral-voice`.
- [ ] Локально пройдена полная проверка: `.\build.ps1 -Test -Version 1.0.0`, проверка `VERSIONINFO` обоих бинарников и тестовая проверка структуры релизного ZIP.
