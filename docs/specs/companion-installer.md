# Spec: `luaw-aircraft-photos` — Companion App, Photo Manager & Steam Distribution

## Problem Statement

Мод **LUAW Aircraft Photos** для *Line Up and Wait* уже имеет стабильную нативную прокси-DLL (`libluawgeometry.windows.template_release.x86_64.dll`), 68 собранных фотографий и юнит-тесты `photo_core`, однако для обычных Steam-игроков установка и настройка остаются недоступными без среды разработки:
- Для установки требуются локальный компилятор MSVC/MinGW, CMake и запуск `build.ps1 -Install` из PowerShell.
- Отсутствуют готовые бинарные релизы на GitHub (ZIP-архив с `SHA256SUMS.txt` и автоматическая CI-сборка).
- После обновлений *Line Up and Wait* в Steam оригинальная DLL перезаписывает прокси-мод, и у игрока нет простого способа в один клик переустановить мод (*Re-apply*) или откатить оригинал (*Restore Original*).
- Чтобы заменить базовую фотографию самолёта или добавить пользовательскую ливрею (**Operator Override** `<ICAO>_<OPERATOR>.<ext>`), игроку приходится вручную искать папку игры, соблюдать соглашения именования, подбирать и сохранять файлы вручную.
- Нет визуального способа просмотреть 68 встроенных фото, сбросить сохранённую позицию **Photo Window** (`aircraft_photos.json`) или скопировать диагностический лог `aircraft_photos.log`.

## Solution

Построить для `luaw-aircraft-photos` полноценное **Companion App** (`luaw-aircraft-photos.exe`) и релизный пайплайн по полной аналогии с родственным репозиторием `efimovnikita/luaw-mistral-voice`:
1. **Zero-resident Companion App (`luaw-aircraft-photos.exe`) на C++17** — одно исполняемое приложение с локальным HTTP-сервером (`cpp-httplib` на `127.0.0.1:<ephemeral>`), встроенным веб-интерфейсом (`index.html`), автоматическим открытием системного браузера, защитой от повторного запуска (single-instance) и автоматическим завершением через ~7 секунд после закрытия вкладки (ничего не висит в трее и памяти во время игры).
2. **Безопасная установка, откат и диагностика** — автопоиск Steam-папки игры (реестр + `libraryfolders.vdf` + `appmanifest_*.acf`), инспекция прокси-DLL и **Original DLL Backup** (`.orig.dll`) через Win32 `VERSIONINFO` + BCrypt SHA-256 без вызова `LoadLibrary`, неразрушающая синхронизация 68 базовых фото + `attribution.json` из отдельной папки `payload/`, управление `aircraft_photos.json` и просмотр `aircraft_photos.log` без каких-либо изменений в работающем `src/gdext_proxy.c`.
3. **Встроенный Photo Manager** — галерея всех 68 **Aircraft Type** с поиском, read-only предпросмотром до установки, локальной загрузкой и удалением **Operator Override** (`<ICAO>_<OPERATOR>.<ext>`), заменой базовых фото `<ICAO>.<ext>` и откатом *Reset to default*, а также опциональным on-demand поиском 3 горизонтальных превьюшек через Wikimedia Commons API (WinHTTP только в Companion App, прокси-DLL остаётся 100% оффлайн) с обновлением `<GameDir>\aircraft_photos\attribution.json`.
4. **CI / Release и дистрибуция** — `.github/workflows/release.yml` на `windows-latest` (MSVC x64, static CRT `/MT`, `asInvoker` manifest, Win32 `VERSIONINFO`, без UPX), `ctest` (включая `test_photo_core` и `test_companion` с dummy fixture DLLs), упаковка `LUAW-Aircraft-Photos-vX.Y.Z-win64.zip` + `SHA256SUMS.txt` + `packaging/README.txt` и публикация GitHub Release по тегу `v*`.

Терминология спецификации опирается на [GLOSSARY.md](file:///C:/Users/--/source/repos/luaw-aircraft-photos/GLOSSARY.md) и архитектурные решения [ADR-0001](file:///C:/Users/--/source/repos/luaw-aircraft-photos/docs/adr/0001-gdextension-proxy-architecture.md)–[ADR-0006](file:///C:/Users/--/source/repos/luaw-aircraft-photos/docs/adr/0006-companion-online-photo-search-wikimedia.md).

---

## User Stories

### Запуск и жизненный цикл Companion App
1. Как Steam-игрок, я хочу скачать `LUAW-Aircraft-Photos-vX.Y.Z-win64.zip`, распаковать архив и запустить `luaw-aircraft-photos.exe` без установки компиляторов, Git, Python или PowerShell.
2. Как игрок, я хочу, чтобы `luaw-aircraft-photos.exe` открывал веб-интерфейс в моём системном браузере и автоматически завершался примерно через 7 секунд после закрытия вкладки, чтобы во время игры ничего не висело в памяти или системном трее.
3. Как игрок, я хочу, чтобы повторный запуск `luaw-aircraft-photos.exe` при уже работающем экземпляре просто открывал вкладку с текущим локальным URL, а не создавал дубликат процесса.
4. Как игрок, я хочу, чтобы локальный HTTP-сервер слушал строго `127.0.0.1` и защищал все изменяющие запросы (`POST`/`DELETE`) случайным CSRF-токеном, чтобы сторонние сайты не могли изменять файлы игры.

### Поиск игры, установка, Re-apply и откат
5. Как игрок, я хочу, чтобы Companion App автоматически находил папку *Line Up and Wait* через реестр Steam, `libraryfolders.vdf` и `appmanifest_*.acf`, а также позволял указать и сохранить путь вручную.
6. Как игрок, я хочу видеть точный статус прокси-DLL в папке игры (без загрузки DLL через `LoadLibrary`): *Original Game DLL*, *Active (vX.Y.Z)*, *Update Available*, *Overwritten by Steam (Re-apply needed)*, *Restored* или *Broken (Proxy without `.orig.dll`)*, а также статус синхронизации 68 базовых фотографий.
7. Как игрок, я хочу в один клик нажать **Install / Enable**, чтобы Companion App сохранил оригинал в `libluawgeometry.windows.template_release.x86_64.orig.dll`, скопировал прокси-DLL из `payload/`, неразрушающе скопировал недостающие фото + `attribution.json` из `payload/aircraft_photos/` и создал `aircraft_photos.json` при отсутствии.
8. Как игрок, я хочу после обновления *Line Up and Wait* в Steam открыть Companion App и нажать **Re-apply**, чтобы свежий оригинал игры безопасно обновил `.orig.dll`, прокси-DLL установилась поверх, а все мои настройки и пользовательские фотографии остались нетронутыми.
9. Как игрок, я хочу быть защищённым от поломки форвардинга: если в папке игры уже лежит прокси-DLL (`ProductName = "LUAW Aircraft Photos"`), но `.orig.dll` отсутствует, установка/переустановка должна блокироваться с понятной инструкцией запустить в Steam *Verify integrity of game files*.
10. Как игрок, я хочу в один клик нажать **Restore Original**, чтобы вернуть оригинальную `libluawgeometry.windows.template_release.x86_64.dll` из `.orig.dll` и удалить `.orig.dll`, при этом сохранив папку `aircraft_photos/` и конфиг `aircraft_photos.json`.

### Photo Manager (галерея, локальные загрузки и Wikimedia Commons)
11. Как игрок, я хочу ещё до нажатия *Install / Enable* видеть в Photo Manager read-only галерею всех 68 встроенных типов ВС из `payload/aircraft_photos/` с понятным баннером, что для редактирования нужно сначала установить мод.
12. Как игрок, я хочу после установки искать и фильтровать 68 **Aircraft Type** по ICAO-коду, названию ВС или наличию **Operator Override**, видя для каждого типа текущее базовое фото, источник/лицензию и список добавленных ливрей.
13. Как игрок, я хочу заменить базовое фото любого типа ВС (`<ICAO>.<ext>`) своим файлом (`.jpg`, `.jpeg`, `.png`, `.webp`) прямо из браузера, а при желании нажать **Reset to default**, чтобы вернуть исходное фото и запись атрибуции из `payload/aircraft_photos/`.
14. Как игрок, я хочу добавлять **Operator Override** (`<ICAO>_<OPERATOR>.<ext>`, например `A320_DLH.jpg`) загрузкой собственного файла и удалять ненужные Operator Overrides прямо из карточки типа ВС.
15. Как игрок, я хочу для любого типа ВС (или при добавлении Operator Override) нажать **Find online**, получить до **3 горизонтальных превьюшек** с Wikimedia Commons (с возможностью отредактировать поисковый запрос и нажать **Show 3 more** для следующей тройки) и одним кликом установить понравившееся фото.
16. Как игрок, я хочу, чтобы при выборе фото с Wikimedia Commons или загрузке своего файла Companion App проверял формат по magic bytes (JPEG/PNG/WebP), ограничивал размер файла `10 МБ`, санитизировал `ICAO`/`OPERATOR`, удалял конфликтующий старый файл с тем же ключом и другим расширением, а при замене базового фото обновлял метаданные в `<GameDir>\aircraft_photos\attribution.json`.

### Настройки и диагностика
17. Как игрок, я хочу редактировать `photos_dir` в `<GameDir>\aircraft_photos.json`, одной кнопкой сбрасывать позицию **Photo Window** (`window_x = -1`, `window_y = -1`) и открывать папку **Photo Library** в Проводнике Windows.
18. Как игрок, я хочу просматривать последние строки `<GameDir>\aircraft_photos.log` и копировать их в буфер обмена для баг-репорта.

### Сборка, безопасность и релизы
19. Как игрок, я хочу, чтобы релизный архив не вызывал ложных срабатываний антивируса как dropper: прокси-DLL и 68 фото лежат рядом в `payload/`, а оба бинарника собраны MSVC x64 с Win32 `VERSIONINFO` и манифестом `asInvoker` без UPX.
20. Как мейнтейнер, я хочу, чтобы GitHub Actions на `windows-latest` автоматически собирал оба бинарника, прогонял `ctest`, проверял `VERSIONINFO` и состав ZIP (без файлов игры), генерировал `SHA256SUMS.txt` и публиковал GitHub Release по тегу `v*`.
21. Как разработчик, я хочу, чтобы локальный `build.ps1` собирал и прокси-DLL, и Companion App, прогонял все тесты (`-Test`), а также поддерживал `-Install` / `-Restore`.

---

## Implementation Decisions

### 1. Модульная структура репозитория (C для DLL + C++17 для Companion App)

`CMakeLists.txt` переходит на `LANGUAGES C CXX` (`CMAKE_CXX_STANDARD 17`, статический MSVC CRT `/MT`). Существующие `src/photo_core.c`, `src/photo_core.h`, `src/gdext_proxy.c` и `tests/test_photo_core.c` остаются на C и **не меняют рантайм-поведение прокси-DLL**.

```text
luaw-aircraft-photos/
├── cmake/
│   └── embed_html.cmake               # Конвертация web_assets/index.html в byte-array header (как в luaw-mistral-voice)
├── packaging/
│   └── README.txt                     # Инструкция для игроков внутри релизного ZIP
├── src/
│   ├── photo_core.h/.c                # Без изменений (C): photo_sanitize_token, photo_config_load/save, FSM и др.
│   ├── gdext_proxy.c                  # Без изменений (C): GDExtension proxy для libluawgeometry
│   ├── luaw_photos.rc.in              # Win32 VERSIONINFO для DLL (ProductName = "LUAW Aircraft Photos")
│   ├── core/                          # Общий C++17 слой для Companion App и тестов
│   │   ├── steam_locator.hpp/.cpp     # Поиск Steam (реестр + libraryfolders.vdf + appmanifest_*.acf)
│   │   ├── dll_inspector.hpp/.cpp     # Win32 VERSIONINFO + BCrypt SHA-256 + Install/Re-apply/Restore для .orig.dll
│   │   ├── photo_library.hpp/.cpp     # Синхронизация 68 фото, сканирование каталога, magic-byte валидация, CRUD, attribution.json
│   │   └── wikimedia_client.hpp/.cpp  # On-demand WinHTTP клиент к Wikimedia Commons API (поиск 3 превью + скачивание)
│   └── companion/
│       ├── main.cpp                   # wWinMain, single-instance mutex, ui.port, ShellExecuteW, auto-exit
│       ├── api_routes.hpp/.cpp        # CompanionServer на cpp-httplib (127.0.0.1, CSRF, SSE/heartbeat, REST API)
│       ├── web_assets/
│       │   └── index.html             # Ванильный HTML/CSS/JS интерфейс в стиле luaw-mistral-voice
│       ├── companion.rc.in            # Win32 VERSIONINFO + встроенный manifest
│       └── companion.manifest         # Win32 asInvoker manifest
├── third_party/
│   ├── nlohmann/json.hpp              # Header-only JSON (как в luaw-mistral-voice)
│   └── httplib.h                      # Header-only cpp-httplib (как в luaw-mistral-voice)
├── tests/
│   ├── test_photo_core.c              # Существующие C юнит-тесты
│   ├── test_companion.cpp             # Интеграционные и юнит-тесты Companion App, DLL inspector, Photo Library, Wikimedia mock
│   └── fixtures/
│       ├── dummy_dll.cpp
│       ├── original_v1.rc
│       ├── original_v2.rc
│       ├── mod_v100.rc
│       └── mod_v110.rc
├── .github/workflows/release.yml      # CI/CD: MSVC x64 Release, ctest, VERSIONINFO/ZIP audit, SHA256SUMS.txt, GitHub Release
├── CMakeLists.txt
├── build.ps1
└── README.md
```

### 2. Хранение данных и границы (ADR-0005)

| Сущность | Путь | Владелец |
| --- | --- | --- |
| Прокси-DLL | `<GameDir>\libluawgeometry.windows.template_release.x86_64.dll` | Companion / `build.ps1` |
| **Original DLL Backup** | `<GameDir>\libluawgeometry.windows.template_release.x86_64.orig.dll` | Companion / `build.ps1` (читается `gdext_proxy.c`) |
| Конфиг мода | `<GameDir>\aircraft_photos.json` | `gdext_proxy.c` + Companion |
| Лог мода | `<GameDir>\aircraft_photos.log` | `gdext_proxy.c` (читается Companion) |
| **Photo Library** | `<GameDir>\<photos_dir>\` (по умолчанию `<GameDir>\aircraft_photos\`) | `gdext_proxy.c` + Companion |
| Служебные файлы Companion | `%LOCALAPPDATA%\luaw-aircraft-photos\ui.port`, `companion_state.json` (ручной `game_dir`) | Только Companion |

- `kSingleInstanceMutexName = L"Local\\LUAW_Aircraft_Photos_Companion"`.
- Относительный `photos_dir` из `aircraft_photos.json` резолвится относительно `<GameDir>`, абсолютный — используется как есть (совпадает с `gdext_proxy.c`).

### 3. Контракт `dll_inspector` для прокси-DLL и `.orig.dll`

- `kModProductName = "LUAW Aircraft Photos"`
- `kTargetDllName = L"libluawgeometry.windows.template_release.x86_64.dll"`
- `kOrigDllName = L"libluawgeometry.windows.template_release.x86_64.orig.dll"`

Состояния (`DllStatus`):
- `GameDirNotFound` — папка игры не задана или не существует.
- `DllMissing` — в папке нет `libluawgeometry...dll` (и нет `.orig.dll`).
- `OriginalGameDll` — стоит оригинальная DLL игры (`ProductName != "LUAW Aircraft Photos"`), `.orig.dll` отсутствует.
- `ProxyActive` — стоит наша прокси-DLL (`ProductName == "LUAW Aircraft Photos"`), `.orig.dll` присутствует, версия/SHA-256 совпадают с `payload` (или `payload` отсутствует).
- `UpdateAvailable` — стоит наша прокси-DLL и `.orig.dll` присутствует, но версия или SHA-256 отличаются от `payload`.
- `OverwrittenBySteam` — стоит оригинальная DLL игры (`ProductName != "LUAW Aircraft Photos"`), и при этом `.orig.dll` уже существует (Steam затёр прокси обновлением).
- `BrokenMissingOrig` — стоит наша прокси-DLL (`ProductName == "LUAW Aircraft Photos"`), но `.orig.dll` отсутствует (форвардинг сломан).

Инварианты операций:
- **`install_or_reapply`**:
  - Если статус `BrokenMissingOrig` -> возврат ошибки `ok = false` с инструкцией выполнить *Steam -> Verify integrity of game files* (никогда не затирать и не ломать дальше).
  - Если целевая DLL не является нашей прокси-DLL -> создать/обновить `.orig.dll` через `CopyFileW` (если `.orig.dll` нет или SHA-256 отличается).
  - Скопировать `payload/libluawgeometry.windows.template_release.x86_64.dll` в целевую DLL через `CopyFileW`.
  - Неразрушающе синхронизировать `payload/aircraft_photos/*.jpg` и `payload/aircraft_photos/attribution.json` в эффективный `photos_dir` (пропуская любые уже существующие файлы, игнорируя `preview.html`).
  - Если `<GameDir>\aircraft_photos.json` отсутствует -> создать с дефолтными значениями (`window_x: -1`, `window_y: -1`, `photos_dir: "aircraft_photos"`).
- **`restore_original`**:
  - Требует наличия `.orig.dll`; копирует `.orig.dll` поверх целевой DLL через `CopyFileW` и удаляет `.orig.dll`.
  - **Не удаляет** `aircraft_photos/` и `aircraft_photos.json`.

### 4. Контракт `photo_library` и валидация загрузок

- **Поддерживаемые форматы**: `.jpg`, `.jpeg`, `.png`, `.webp`.
- **Максимальный размер файла**: `10 * 1024 * 1024` байт (10 МБ).
- **Проверка magic bytes** (без сторонних декодеров):
  - JPEG: `FF D8 FF`
  - PNG: `89 50 4E 47 0D 0A 1A 0A`
  - WebP: `RIFF` (байты 0..3) + `WEBP` (байты 8..11)
  - Фактический формат по magic bytes должен соответствовать расширению (`.jpg`/`.jpeg` <-> JPEG, `.png` <-> PNG, `.webp` <-> WebP).
- **Санитизация идентификаторов**: `ICAO` и `OPERATOR` нормализуются через `photo_sanitize_token` (из `photo_core.c`), запрещены пустые значения, `..`, `/`, `\`, `_` внутри токена.
- **Разрешение конфликтов расширений**: при сохранении `<ICAO>.<ext>` или `<ICAO>_<OPERATOR>.<ext>` все ранее существовавшие файлы с тем же базовым ключом и другими поддерживаемыми расширениями удаляются атомарно (запись во временный файл `.tmp` -> переименование -> удаление старых расширений).
- **Каталог и атрибуция (`attribution.json`)**:
  - Базовый список 68 типов формируется из `<photos_dir>/attribution.json` (если установлен) с fallback на `payload/aircraft_photos/attribution.json` (read-only режим до установки или при отсутствии локального файла).
  - При замене базового фото `<ICAO>` локальным файлом: в `<photos_dir>/attribution.json` обновляются `file`, `artist = ""`, `license = "Custom (local file)"`, `source_url = ""`, `status = "user_upload"` (поле `name` сохраняется).
  - При замене базового фото `<ICAO>` с Wikimedia Commons: обновляются `file`, `title`, `artist`, `license`, `source_url`, `status = "wikimedia_custom"` (поле `name` сохраняется).
  - При *Reset to default* для `<ICAO>`: удаляются текущие `<ICAO>.{jpg,jpeg,png,webp}`, копируется оригинальный `<ICAO>.jpg` из `payload/aircraft_photos/`, и запись `<ICAO>` в `<photos_dir>/attribution.json` восстанавливается из `payload/aircraft_photos/attribution.json`.

### 5. Контракт `wikimedia_client` (ADR-0006)

- Использует исключительно WinHTTP (`winhttp.lib`) в `luaw_companion_lib` (с поддержкой системного прокси WinHTTP, как в `luaw-mistral-voice`).
- `WikimediaEndpoint` конфигурируется в `CompanionOptions` (по умолчанию `https://commons.wikimedia.org/w/api.php`, в тестах подменяется на локальный `http://127.0.0.1:<mock_port>`).
- `User-Agent`: `LUAW-Aircraft-Photos/<version> (https://github.com/efimovnikita/luaw-aircraft-photos)`.
- **Поиск (`search_candidates(query, offset, limit=3)`)**:
  - Запрос к Wikimedia Commons `action=query&generator=search&gsrnamespace=6&gsrsearch=<query>&gsrlimit=12&gsroffset=<offset>&prop=imageinfo&iiprop=url|size|mime|extmetadata&iiurlwidth=960&format=json`.
  - Фильтрация кандидатов:
    - MIME из `image/jpeg`, `image/png`, `image/webp`;
    - Горизонтальная ориентация (`width > height`, `width >= 400`);
    - Исключение очевидных не-фото (SVG, диаграммы, схемы, эмблемы в заголовке).
  - Возвращает до `3` кандидатов (`title`, `thumb_url`, `download_url`, `width`, `height`, `mime`, `artist`, `license`, `source_url`) + `next_offset` / `has_more` для кнопки *Show 3 more*.
- **Скачивание (`download_image(url)`)**:
  - Разрешает скачивание только с доверенных хостов Wikimedia (`upload.wikimedia.org`, `thumb.wikimedia.org`, `commons.wikimedia.org`; в тестах — с хоста `WikimediaEndpoint`).
  - Ограничивает тело ответа `10 МБ`, проверяет HTTP 200 и magic bytes перед передачей в `photo_library`.

### 6. REST API Companion App (`api_routes.hpp/.cpp`)

Все маршруты привязаны строго к `127.0.0.1`. Все `POST` и `DELETE` требуют заголовок `X-CSRF-Token`.

| Метод и путь | Назначение |
| --- | --- |
| `GET /` | Отдача встроенного `index.html` с инъекцией `<meta name="csrf-token" content="...">` |
| `GET /api/events` | SSE-поток для отслеживания активных вкладок и auto-exit watchdog (~7 с) |
| `POST /api/heartbeat` | Резервный keep-alive для auto-exit watchdog |
| `POST /api/shutdown` | Явная остановка сервера |
| `GET /api/status` | `game_dir`, `game_dir_source` (`manual`/`auto`/`none`), `dll_status`, версии/SHA-256, `payload_available`, `backup_exists`, `photos_installed_count`, `photos_baseline_count`, `photos_dir_exists`, `companion_version` |
| `POST /api/game-dir` | Установка/проверка ручного пути к игре (`{ "game_dir": "..." }`), сохранение в `%LOCALAPPDATA%\luaw-aircraft-photos\companion_state.json` |
| `POST /api/browse-game-dir` | Нативный Win32 диалог выбора папки (`IFileOpenDialog` / `SHBrowseForFolderW`) |
| `POST /api/install` | Установка / Re-apply прокси-DLL + неразрушающая синхронизация `aircraft_photos/` + создание `aircraft_photos.json` |
| `POST /api/restore` | Восстановление оригинальной DLL из `.orig.dll` и удаление `.orig.dll` (фото и конфиг сохраняются) |
| `GET /api/config` | Чтение `<GameDir>\aircraft_photos.json` (или дефолтов) + эффективный путь `resolved_photos_dir` |
| `POST /api/config` | Обновление `photos_dir` и/или сброс позиции окна (`reset_window_pos: true` -> `window_x = -1, window_y = -1`) |
| `POST /api/open-photos-dir` | Открытие эффективной папки `photos_dir` в Проводнике Windows (`ShellExecuteW`) |
| `GET /api/logs` | Чтение последних N строк (по умолчанию 200) из `<GameDir>\aircraft_photos.log` |
| `GET /api/photos` | Список 68 типов ВС (`icao`, `name`, `base_file`, `is_custom_base`, `has_payload_default`, `attribution`, `overrides[]`) + флаг `read_only` (если мод не установлен) |
| `GET /api/photos/image?file=<name>&source=<installed\|payload>` | Безопасная выдача изображения (проверка имени файла без разделителей пути, корректный `Content-Type`) |
| `POST /api/photos/upload` | Загрузка локального файла (multipart/form-data или raw + query/headers: `icao`, опционально `operator`, `filename`, бинарное тело) для замены базового фото или создания Operator Override |
| `DELETE /api/photos/override?icao=<ICAO>&operator=<OP>` | Удаление конкретного Operator Override |
| `POST /api/photos/reset-base` | Сброс базового `<ICAO>` к оригиналу из `payload/aircraft_photos/` + восстановление записи в `attribution.json` (`{ "icao": "A320" }`) |
| `GET /api/photos/search?query=<q>&offset=<n>` | On-demand поиск 3 горизонтальных превьюшек на Wikimedia Commons |
| `POST /api/photos/download` | Скачивание выбранной превьюшки Wikimedia Commons и сохранение как базового фото или Operator Override (`{ "icao", "operator", "download_url", "title", "artist", "license", "source_url" }`) |

### 7. Веб-интерфейс (`src/companion/web_assets/index.html`)

Тёмная тема и визуальный язык полностью наследуются от `luaw-mistral-voice/src/companion/web_assets/index.html` (`--bg: #0f141b`, `--card: #161d27`, `--accent: #3b82f6`, карточки, бейджи статусов, чистый ванильный JS без фреймворков и сборщиков).
Секции UI:
1. **Header**: название `LUAW Aircraft Photos`, версия Companion App, бейдж состояния подключения.
2. **Install & Status**: поле папки игры + *Browse* + *Auto-detect*, бейдж статуса DLL + статус синхронизации фото (`68/68`), кнопки **Install / Enable** / **Re-apply** и **Restore Original**.
3. **Photo Manager**:
   - Баннер *Read-only preview* до установки мода.
   - Поиск по ICAO/названию + фильтр (*All* / *Customized* / *With Operator Overrides*).
   - Сетка карточек 68 типов ВС (превью фото, ICAO, название, бейдж *Custom*, счётчик ливрей).
   - Модальная/раскрывающаяся панель деталей выбранного типа ВС:
     - Текущее базовое фото + автор/лицензия; кнопки **Upload Custom Photo**, **Find Online (Wikimedia)**, **Reset to Default**.
     - Блок **Find Online**: редактируемая строка запроса (по умолчанию `<Aircraft Name>` или `<Aircraft Name> <Operator>`), 3 превью-карточки с разрешением/лицензией, клик «Use this photo» и кнопка **Show 3 more**.
     - Блок **Operator Overrides**: список текущих ливрей с превью и кнопкой **Delete** + форма добавления новой ливреи (поле `Operator` ICAO-кода, например `DLH`, выбор локального файла ИЛИ поиск 3 превьюшек на Wikimedia).
4. **Settings**: редактирование `photos_dir`, кнопка **Save**, кнопка **Reset Photo Window Position**, кнопка **Open Photo Library Folder**.
5. **Logs**: просмотр хвоста `aircraft_photos.log`, кнопки **Refresh** и **Copy**.

### 8. Релизная упаковка и GitHub Actions (`.github/workflows/release.yml`)

- Триггеры: `push` (`main`/`master`, теги `v*`), `pull_request` (`main`/`master`).
- Сборка на `windows-latest`, MSVC x64 (`-A x64`), `-DLUAW_VERSION=<semver>`, `-DBUILD_TESTING=ON`, `Release`, без UPX.
- Прогон `ctest --test-dir build --build-config Release --output-on-failure`.
- Проверка Win32 `VERSIONINFO` у обоих бинарников:
  - `luaw-aircraft-photos.exe`: `FileVersion == "<semver>.0"`, `ProductName == "LUAW Aircraft Photos Companion"`.
  - `libluawgeometry.windows.template_release.x86_64.dll`: `FileVersion == "<semver>.0"`, `ProductName == "LUAW Aircraft Photos"`.
- Структура архива `LUAW-Aircraft-Photos-<tag>-win64.zip`:
  ```text
  luaw-aircraft-photos.exe
  payload/libluawgeometry.windows.template_release.x86_64.dll
  payload/aircraft_photos/*.jpg          (68 файлов)
  payload/aircraft_photos/attribution.json
  README.txt
  ```
- Проверка отсутствия запрещённых файлов (`Line Up and Wait.exe`, `*.orig.dll`, `*.bak`, `*.log`, `aircraft_photos.json`, `preview.html`).
- Генерация `SHA256SUMS.txt` (хэши архива, `.exe` и `payload/*.dll`).
- Публикация GitHub Release через `softprops/action-gh-release@v2` на тегах `v*`.
- Обновление `build.ps1` (сборка обоих таргетов, `-Test`, `-Install`, `-Restore`) и `README.md` (инструкция для Steam-игроков через Companion App, Privacy с явным разделением 100% оффлайн DLL и on-demand Wikimedia в Companion App, SignPath.io и Nexus Mods).

---

## Testing Decisions

### Определение хорошего теста
Хороший тест проверяет **внешне наблюдаемое поведение и инварианты системы** (HTTP-ответы, состояние файловой системы, Win32 `VERSIONINFO`, защиту от порчи `.orig.dll` и path traversal), не зависит от внутренних деталей реализации, полностью изолирован от реальной папки Steam и реального интернета, и воспроизводимо проходит в `ctest` на `windows-latest`.

### Согласованные швы тестирования (Test Seams)
1. **Главный шов — интеграционный HTTP-шов `CompanionServer` (`tests/test_companion.cpp` в `ctest`)**:
   - Запускает реальный `CompanionServer` на `127.0.0.1:<ephemeral>` с изолированными временными директориями (`game_dir`, `payload/`, `storage_env`), 4 реальными dummy fixture DLL (`original_v1`, `original_v2`, `mod_v100`, `mod_v110` с Win32 `VERSIONINFO`) и локальным mock HTTP-сервером Wikimedia Commons (`httplib::Server`).
   - Проверяемые сценарии:
     - `GET /` (инъекция CSRF-токена), отказ `403` без CSRF на `POST`/`DELETE`, auto-exit watchdog и `POST /api/shutdown`.
     - Парсинг `libraryfolders.vdf` и `appmanifest_*.acf` (`steam_locator`).
     - Полный жизненный цикл DLL и Photo Library: `OriginalGameDll` -> `POST /api/install` (создание `.orig.dll`, синхронизация фото, создание `aircraft_photos.json`) -> `ProxyActive` -> повторный install (сохранение `.orig.dll`, пользовательских фото и конфига) -> подмена на `original_v2` (`OverwrittenBySteam`) -> `POST /api/install` (обновление `.orig.dll` на `original_v2`) -> `UpdateAvailable` (`mod_v110`) -> `BrokenMissingOrig` (блокировка установки) -> `POST /api/restore` (восстановление оригинала, удаление `.orig.dll`, сохранение фото и конфига).
     - Photo Manager: `GET /api/photos` до установки (`read_only = true`, превью из `payload`) и после установки; `GET /api/photos/image` (и защита от `../` path traversal); загрузка базового фото и `<ICAO>_<OPERATOR>.<ext>` (валидация JPEG/PNG/WebP magic bytes, отклонение поддельного расширения и файла >10 МБ, санитизация токенов, удаление старого расширения); удаление Operator Override; *Reset to default* базового фото с откатом `attribution.json`.
     - Онлайн-поиск Wikimedia Commons через локальный mock: `GET /api/photos/search` (фильтрация вертикальных/неподдерживаемых файлов, возврат ровно 3 превьюшек, пагинация `offset`) и `POST /api/photos/download` (скачивание, проверка magic bytes, обновление `attribution.json`, отклонение недоверенных хостов).
     - Настройки и логи: `GET/POST /api/config` (`photos_dir`, сброс позиции окна в `(-1, -1)`), `GET /api/logs`.
2. **Шов сборки и упаковки (`ctest` + CI-проверки)**:
   - Прохождение существующего `test_photo_core` и нового `test_companion` через `ctest`.
   - Проверка Win32 `VERSIONINFO` обоих бинарников (`luaw-aircraft-photos.exe` и `libluawgeometry...dll`).
   - Проверка структуры релизного ZIP (наличие `.exe`, `payload/<dll>`, 68 `.jpg`, `attribution.json`, `README.txt` и отсутствие запрещённых файлов) и `SHA256SUMS.txt`.

### Покрываемые модули и существующие конвенции
- Покрытие: `steam_locator`, `dll_inspector`, `photo_library`, `wikimedia_client`, `api_routes` (`CompanionServer`) + существующий `photo_core`.
- Конвенция: прямая аналогия с `luaw-mistral-voice/tests/test_companion.cpp` и `tests/fixtures/*.rc` (без внешних тест-фреймворков, стандартный `ctest`).

---

## Out of Scope

- Любые изменения в рантайме прокси-DLL (`src/gdext_proxy.c`) или перенос `aircraft_photos.json` / `aircraft_photos.log` в `%APPDATA%` / `%LOCALAPPDATA%`.
- Загрузка изображений по произвольным сторонним `https://` URL (кроме Wikimedia Commons) и интеграция с платными/API-key фотостоками.
- Клиентский или серверный ресайз/перекодирование изображений (библиотеки вроде libjpeg/libpng/stb_image).
- Режим полного удаления пользовательских фото и конфига при *Restore Original*.
- Иконка в системном трее, автозапуск с Windows или обёртка запуска Steam (`--launch %command%`).
- Интеграция с `tools/fetch_photos.py` внутрь Companion App (Python-скрипт остаётся отдельным инструментом разработчика).

---

## Further Notes

- **Приватность**: в `README.md` и `packaging/README.txt` необходимо чётко разделять сетевой профиль: прокси-DLL (`libluawgeometry...dll`) во время игры совершает **0 сетевых запросов**; Companion App обращается к `commons.wikimedia.org` / `upload.wikimedia.org` **исключительно** по явному клику пользователя (*Find online* / выбор превьюшки), без телеметрии и фоновой активности.
- **Подпись кода (SignPath.io)**: архитектура сборки (MSVC x64, static CRT, `asInvoker`, `VERSIONINFO`, отдельный `payload/`, без UPX, публичный GitHub Actions) сразу готова к подключению бесплатной OSS-подписи SignPath.io по аналогии с `luaw-mistral-voice`.
- **Обратная совместимость с `luaw-mistral-voice`**: оба мода проксируют разные DLL (`libluawgeometry` и `libluawvoice`), используют разные мьютексы, разные папки в `%LOCALAPPDATA%` и эфемерные порты на `127.0.0.1`, поэтому могут запускаться и работать одновременно без конфликтов.
