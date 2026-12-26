# Spec: Публикация и оформление GitHub-репозитория `luaw-aircraft-photos`

## Problem Statement
Мод **LUAW Aircraft Photos** для *Line Up and Wait* уже работает локально (нативная прокси-DLL для `libluawgeometry`, 68 собранных фотографий воздушных судов, юнит-тесты `photo_core`), однако проект существует только как неинициализированная локальная папка:
- отсутствует Git-репозиторий, `.gitignore`, `LICENSE`, `README.md` и пример конфигурации;
- в рабочей директории смешаны исходный код, артефакты сборки (`*.dll`, `*.obj`, `*.lib`, `*.exp`), прототип `smoke_proxy.c` и копия оригинальной проприетарной DLL игры в `backup/`;
- сборка и установка используют прямой вызов `cl` в `build.ps1` без Win32 `VERSIONINFO` и отдельные скрипты `deploy.ps1` / `restore_backup.ps1` с захардкоженными локальными путями (`X:\Steam\...`, `C:\Users\--\...`);
- структура проекта расходится с родственным публичным репозиторием `efimovnikita/luaw-mistral-voice`, что мешает единому стилю сопровождения и подготовке базы под будущий Companion-установщик и CI/Release pipeline.

## Solution
Привести `luaw-aircraft-photos` к стандартам оформления, сборки и гигиены репозитория `efimovnikita/luaw-mistral-voice`, перевести сборку на `CMakeLists.txt` с встроенным ресурсом Win32 `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos"`) и `ctest`, объединить сборку/тестирование/установку/откат в едином `build.ps1` с автопоиском Steam, оформить англоязычный `README.md` и лицензии, провести аудит рабочего дерева и опубликовать публичный репозиторий `efimovnikita/luaw-aircraft-photos` (ветка `main`) на GitHub.

## User Stories
1. Как владелец проекта, я хочу, чтобы публичный репозиторий `efimovnikita/luaw-aircraft-photos` по структуре, лицензии и стилю документации соответствовал `efimovnikita/luaw-mistral-voice`, чтобы оба моих мода для *Line Up and Wait* выглядели как единое семейство проектов.
2. Как владелец проекта, я хочу гарантированно исключить из Git оригинальную DLL игры (`backup/`), локальные артефакты сборки, кэши Python и сгенерированный `aircraft_photos/preview.html`, чтобы в публичную историю не попали чужие бинарники и локальный мусор.
3. Как разработчик или контрибьютор, я хочу собирать мод и запускать юнит-тесты одной командой `.\build.ps1 -Test` (или напрямую через `cmake` + `ctest`) на любой Windows x64 машине без захардкоженных путей, чтобы проект воспроизводимо собирался из коробки.
4. Как разработчик, я хочу, чтобы собранная прокси-DLL `libluawgeometry.windows.template_release.x86_64.dll` содержала Win32 `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos"`, `FileVersion = "<X.Y.Z>.0"`), чтобы и `build.ps1`, и будущий Companion-установщик могли безопасно отличать прокси-DLL от оригинальной DLL игры.
5. Как разработчик, я хочу устанавливать мод в *Line Up and Wait* командой `.\build.ps1 -Install` с автопоиском папки Steam (или явным `-GameDir`), чтобы скрипт автоматически сохранял оригинал как `.orig.dll`, копировал прокси-DLL, синхронизировал 68 фотографий + `attribution.json` и создавал дефолтный `aircraft_photos.json` без перезаписи пользовательских файлов.
6. Как пользователь локальной сборки, я хочу, чтобы повторный запуск `.\build.ps1 -Install` не затирал `.orig.dll` нашей прокси-DLL, а при обновлении игры в Steam (когда Steam заменяет DLL новым оригиналом) безопасно обновлял `.orig.dll` перед установкой прокси.
7. Как пользователь локальной сборки, я хочу иметь возможность откатить оригинальную DLL игры командой `.\build.ps1 -Restore`, чтобы чисто удалить прокси и вернуть игру в исходное состояние.
8. Как посетитель GitHub-репозитория, я хочу видеть понятный англоязычный `README.md` с описанием возможностей мода, честной инструкцией по текущей локальной установке (и заметкой о планируемом standalone-установщике и GitHub Releases), форматом `aircraft_photos.example.json`, инструкцией по добавлению своих ливрей (`<ICAO>_<OPERATOR>.<ext>`), политикой приватности (100% оффлайн, без телеметрии) и атрибуцией фотографий Wikimedia Commons.
9. Как пользователь и правообладатель контента, я хочу, чтобы 68 фотографий в `aircraft_photos/` и метаданные `aircraft_photos/attribution.json` хранились прямо в репозитории с явным разделением лицензий: MIT для исходного кода и лицензии Wikimedia Commons (CC BY / CC BY-SA / Public Domain) для изображений.
10. Как разработчик, я хочу, чтобы устаревшие прототипы и скрипты (`smoke_proxy.c`, `deploy.ps1`, `restore_backup.ps1`) были удалены до первого коммита, чтобы в истории Git не было мёртвого кода и локальных путей.

## Implementation Decisions

### 1. Система сборки и Win32 `VERSIONINFO` (ADR-0004)
- Добавить `CMakeLists.txt` (CMake 3.20+, язык `C`, `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"`, опция `LUAW_VERSION` по умолчанию `"1.0.0"`, `include(CTest)`).
- Собрать статическую/общую структуру таргетов:
  - `photo_core` (STATIC): `src/photo_core.c` с публичным include-путём `src`.
  - `luaw_photos` (SHARED): `src/gdext_proxy.c` + сгенерированный `luaw_photos.rc`, линкуется с `photo_core`; свойства `PREFIX ""` и `OUTPUT_NAME "libluawgeometry.windows.template_release.x86_64"`.
  - При `BUILD_TESTING=ON`: исполняемый файл `test_photo_core` (`tests/test_photo_core.c`, линкуется с `photo_core`), регистрируемый в `ctest` как `test_photo_core`.
  - Компиляция на MSVC с `/W4 /utf-8` (на MinGW при наличии — `-Wall -Wextra` и статическая линковка).
- Добавить шаблон ресурса `src/luaw_photos.rc.in` по образцу `luaw-mistral-voice/src/dll/luaw_voice.rc.in`:
  - `CompanyName`: `"LUAW Aircraft Photos"`
  - `FileDescription`: `"Aircraft Photo Viewer GDExtension Proxy for Line Up and Wait"`
  - `InternalName`: `"libluawgeometry"`
  - `OriginalFilename`: `"libluawgeometry.windows.template_release.x86_64.dll"`
  - `ProductName`: `"LUAW Aircraft Photos"`
  - `FileVersion` / `ProductVersion`: `"@PROJECT_VERSION@.0"`

### 2. Единый `build.ps1` и удаление устаревших скриптов (ADR-0004)
- Заменить текущий `build.ps1` на скрипт по образцу `luaw-mistral-voice/build.ps1` с параметрами:
  - `-Install`, `-Restore`, `-Test`, `-GameDir`, `-Config` (по умолчанию `Release`), `-BuildDir` (по умолчанию `build-msvc`), `-Version`.
- Автопоиск папки *Line Up and Wait* через реестр Windows (`HKCU:\Software\Valve\Steam`, `HKLM:\SOFTWARE\WOW6432Node\Valve\Steam`, `HKLM:\SOFTWARE\Valve\Steam`), `libraryfolders.vdf` и `appmanifest_*.acf`.
- Логика `-Install` для прокси-DLL:
  - Целевая DLL: `$GameDir\libluawgeometry.windows.template_release.x86_64.dll`.
  - Оригинальная DLL: `$GameDir\libluawgeometry.windows.template_release.x86_64.orig.dll`.
  - Если целевая DLL существует и её `VersionInfo.ProductName -ne "LUAW Aircraft Photos"` — считать её оригиналом игры и скопировать в `.orig.dll` (если `.orig.dll` отсутствует или отличается по SHA-256).
  - Если целевая DLL уже имеет `ProductName -eq "LUAW Aircraft Photos"` — НЕ перезаписывать `.orig.dll`; если при этом `.orig.dll` отсутствует, прервать установку с понятной ошибкой (чтобы не сломать форвардинг).
  - Скопировать собранную прокси-DLL на место целевой DLL.
  - Синхронизировать `aircraft_photos\*.jpg` и `aircraft_photos\attribution.json` в `$GameDir\aircraft_photos\`, **пропуская** уже существующие файлы пользователя и не копируя `preview.html`.
  - Если `$GameDir\aircraft_photos.json` отсутствует — создать его из `aircraft_photos.example.json` (если существует — сохранить без изменений).
- Логика `-Restore`:
  - Проверить наличие `.orig.dll`; скопировать `.orig.dll` обратно на место целевой DLL и удалить `.orig.dll`.
- Удалить устаревшие файлы из рабочего дерева: `deploy.ps1`, `restore_backup.ps1`, `smoke_proxy.c`, а также оставшиеся в корне временные файлы компиляции (`*.dll`, `*.exp`, `*.lib`, `*.obj`).

### 3. Конфигурация, лицензии и документация (ADR-0003)
- Добавить `LICENSE` (MIT License, Copyright (c) 2026 Nikita Efimov) — для исходного кода.
- Добавить `aircraft_photos.example.json` в корень репозитория:
  ```json
  {
    "window_x": -1,
    "window_y": -1,
    "photos_dir": "aircraft_photos"
  }
  ```
- Добавить `.gitignore`, закрывающий:
  - `build/`, `build-*/`, `dist/`, `backup/`
  - `*.dll`, `*.exe`, `*.lib`, `*.exp`, `*.obj`, `*.pdb`, `*.bak`, `*.log`, `*.zip`
  - `aircraft_photos.json`, `aircraft_photos/preview.html`
  - `__pycache__/`, `*.pyc`, `.pytest_cache/`
- Написать англоязычный `README.md` по структуре и тону `luaw-mistral-voice/README.md`, честно отражающий текущий этап:
  - Краткое описание мода (GDExtension proxy для `libluawgeometry`, оффлайн-библиотека 68 типов, Tech Summary, немодальное окно, совместимость с `luaw-mistral-voice`).
  - Текущий способ установки через локальную сборку (`.\build.ps1 -Install`, восстановление `.\build.ps1 -Restore`, поведение после обновления Steam) + явная заметка, что standalone Companion-установщик и готовые GitHub Releases запланированы на следующий этап.
  - Разделы: **Custom Operator / Livery Overrides** (`<ICAO>_<OPERATOR>.<ext>`), **Configuration (`aircraft_photos.json`)**, **Building Locally (Developers)**, **Photo Collection Tool (`tools/fetch_photos.py`)**, **Privacy** (строго оффлайн, 0 сетевых запросов и телеметрии), **License & Photo Attribution** (код — MIT, 68 фотографий — Wikimedia Commons по `aircraft_photos/attribution.json`).
- Сохранить в репозитории: `src/`, `tests/`, `tools/`, `aircraft_photos/*.jpg`, `aircraft_photos/attribution.json`, `docs/` (включая `adr/0001`–`0004` и `specs/`), `GLOSSARY.md`, `.tickets/`.

### 4. Инициализация Git и публикация на GitHub
- Инициализировать Git с веткой `main` (`git init -b main`).
- Выполнить аудит индекса (`git status`, `git ls-files`, поиск локальных путей/секретов).
- Сделать первичный коммит и создать публичный репозиторий `efimovnikita/luaw-aircraft-photos` через `gh repo create luaw-aircraft-photos --public --source=. --remote=origin --push` с описанием проекта.

## Testing Decisions
- **Определение хорошего теста**: проверяет внешне наблюдаемый контракт (успешная сборка и прохождение `ctest`, корректные Win32 `VERSIONINFO` метаданные бинарника, безопасные переходы состояния директории игры при `-Install`/`-Restore`, чистота индекса Git и доступность публичного репозитория), без привязки к внутренним деталям реализации.
- **Согласованные швы тестирования (test seams)**:
  1. **Шов сборки и метаданных (`.\build.ps1 -Test -Version 1.0.0`)**:
     - Конфигурация и сборка `CMakeLists.txt` (MSVC x64, Release, static CRT `/MT`);
     - Прохождение всех тестов `ctest` (`test_photo_core`);
     - Инспекция `VersionInfo` собранной DLL: `ProductName == "LUAW Aircraft Photos"`, `FileVersion == "1.0.0.0"`.
  2. **Шов установки и отката (`.\build.ps1 -Install` / `-Restore` на изолированной временной директории `-GameDir <temp>`)**:
     - Первичная установка на директорию с фиктивной «оригинальной» DLL: создаётся `.orig.dll`, устанавливается прокси-DLL, копируются 68 JPG + `attribution.json` (без `preview.html`), создаётся `aircraft_photos.json`.
     - Повторная установка (идемпотентность): `.orig.dll` сохраняет исходный хэш и не перезаписывается прокси-DLL; пользовательский файл в `aircraft_photos/` и изменённый `aircraft_photos.json` сохраняются.
     - Симуляция обновления Steam: подмена целевой DLL новым «оригиналом» + повторный `-Install` -> `.orig.dll` обновляется новым оригиналом, прокси устанавливается поверх.
     - Откат `-Restore`: целевая DLL восстанавливается из `.orig.dll`, файл `.orig.dll` удаляется.
  3. **Шов гигиены репозитория и публикации (`git ls-files` + `gh repo view`)**:
     - В `git ls-files` ровно 0 запрещённых артефактов (`backup/`, `*.dll`, `*.exe`, `*.obj`, `*.lib`, `*.exp`, `preview.html`, `__pycache__/`, `smoke_proxy.c`, `deploy.ps1`, `restore_backup.ps1`);
     - В отслеживаемых файлах нет локальных путей разработчика (`X:\Steam`, `C:\Users\--`);
     - Присутствуют 68 JPG + `attribution.json`, `LICENSE`, `README.md`, `aircraft_photos.example.json`, `CMakeLists.txt`;
     - Репозиторий `efimovnikita/luaw-aircraft-photos` создан как публичный, ветка `main` запушена.
- **Покрытие модулей**: `CMakeLists.txt`, `src/luaw_photos.rc.in`, `src/photo_core.c` (через существующий `tests/test_photo_core.c`), `build.ps1`, `.gitignore`, структура репозитория.

## Out of Scope
- Разработка и упаковка standalone Companion-установщика (`luaw-aircraft-photos.exe`) — запланировано на следующую итерацию.
- Настройка GitHub Actions (`.github/workflows/release.yml`), автоматическая упаковка ZIP + `SHA256SUMS.txt` и публикация первого GitHub Release (`v1.0.0`) — будет добавлено вместе с установщиком.
- Интеграция SignPath.io / Code Signing Policy и зеркалирование на Nexus Mods — отложено до появления бинарных релизов.
- Изменения функциональности самой прокси-DLL (`src/gdext_proxy.c`, `src/photo_core.c`) или замена фотографий в `aircraft_photos/`.

## Further Notes
- Принятый формат `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos"`, `FileVersion = "X.Y.Z.0"`) и единый `CMakeLists.txt` напрямую готовят базу для следующего этапа — добавления C++ Companion-установщика и GitHub Actions release pipeline по образцу `luaw-mistral-voice`.
- Локальная папка `backup/` с оригинальной DLL игры остаётся на диске разработчика как не отслеживаемая (через `.gitignore`), чтобы при необходимости её можно было использовать локально, не рискуя закоммитить в Git.
