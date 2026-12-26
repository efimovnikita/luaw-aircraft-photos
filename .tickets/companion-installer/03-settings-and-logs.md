# 03: Настройки (`aircraft_photos.json`), открытие папки и просмотр логов (`aircraft_photos.log`)

**What to build:** Дать игроку возможность через **Companion App** просматривать и изменять настройки в `<GameDir>\aircraft_photos.json` (`photos_dir` и сброс сохранённой позиции **Photo Window**), открывать папку **Photo Library** в Проводнике Windows, а также читать и копировать диагностический лог `<GameDir>\aircraft_photos.log`.

**Blocked by:** 02: Steam auto-detect, инспекция `.orig.dll`, Install / Re-apply / Restore и синхронизация Photo Library

**Status:** ready-for-agent

- [ ] `GET /api/config` читает `<GameDir>\aircraft_photos.json` (или возвращает значения по умолчанию при отсутствии файла) вместе с вычисленным эффективным путём `resolved_photos_dir`.
- [ ] `POST /api/config` обновляет `photos_dir` и/или сбрасывает позицию **Photo Window** (`reset_window_pos: true` -> `window_x = -1, window_y = -1`), сохраняя валидный JSON в `<GameDir>\aircraft_photos.json` (совместимый с `photo_config_load`).
- [ ] `POST /api/open-photos-dir` открывает эффективную папку `photos_dir` в Проводнике Windows (или возвращает понятную ошибку, если папка ещё не создана).
- [ ] `GET /api/logs` возвращает последние N строк (по умолчанию 200) из `<GameDir>\aircraft_photos.log` (и корректный пустой/информативный ответ, если лог ещё не создавался).
- [ ] Веб-интерфейс содержит секции **Settings** (поле `photos_dir`, *Save*, *Reset Photo Window Position*, *Open Photo Library Folder*) и **Logs** (просмотр хвоста лога, *Refresh*, *Copy*).
- [ ] Интеграционные тесты в `test_companion` проверяют чтение/запись `aircraft_photos.json`, сброс координат окна в `(-1, -1)` и чтение хвоста `aircraft_photos.log`.
