# 04: Photo Manager — галерея 68 типов ВС, локальная загрузка, Operator Overrides и Reset to default

**What to build:** Реализовать полноценный локальный **Photo Manager** в **Companion App**: галерею всех 68 **Aircraft Type** с поиском и фильтрацией (в режиме read-only предпросмотра из `payload/aircraft_photos/` до установки и в полном режиме редактирования после установки), локальную загрузку изображений для замены базового `<ICAO>.<ext>` и добавления **Operator Override** (`<ICAO>_<OPERATOR>.<ext>`), удаление ливрей и сброс базового фото обратно к оригиналу с синхронизацией `attribution.json`.

**Blocked by:** 02: Steam auto-detect, инспекция `.orig.dll`, Install / Re-apply / Restore и синхронизация Photo Library

**Status:** ready-for-agent

- [ ] `GET /api/photos` возвращает список всех 68 **Aircraft Type** (`icao`, `name`, текущее базовое фото, признак кастомизации, `attribution`, список **Operator Override**) и флаг `read_only = true`, если мод ещё не установлен (данные берутся из `payload/aircraft_photos/`).
- [ ] `GET /api/photos/image` безопасно отдаёт файл изображения из установленной библиотеки или `payload` с корректным `Content-Type` и отклоняет любые попытки path traversal (`..`, `/`, `\`).
- [ ] `POST /api/photos/upload` поддерживает загрузку базового фото `<ICAO>.<ext>` и **Operator Override** `<ICAO>_<OPERATOR>.<ext>`: нормализует `ICAO` и `OPERATOR` через `photo_sanitize_token`, проверяет расширение (`.jpg`, `.jpeg`, `.png`, `.webp`), валидирует magic bytes (JPEG/PNG/WebP) на соответствие расширению, ограничивает размер файла `10 МБ`, атомарно записывает файл и удаляет конфликтующий старый файл с тем же ключом и другим расширением.
- [ ] При замене базового фото локальным файлом обновляется запись в `<GameDir>\aircraft_photos\attribution.json` (`status = "user_upload"`, `license = "Custom (local file)"`, сохраняя `name` типа ВС).
- [ ] `DELETE /api/photos/override` удаляет указанный **Operator Override**, а `POST /api/photos/reset-base` восстанавливает оригинальный `<ICAO>.jpg` и запись в `attribution.json` из `payload/aircraft_photos/` (удаляя кастомный файл с любым расширением).
- [ ] Веб-интерфейс содержит секцию **Photo Manager**: баннер *Read-only preview* до установки, поиск/фильтры, сетку карточек 68 типов ВС и панель деталей с загрузкой базового фото, *Reset to Default*, списком **Operator Overrides** (с удалением) и формой добавления новой ливреи.
- [ ] Интеграционные тесты в `test_companion` проверяют read-only режим до установки, выдачу изображений и защиту от path traversal, валидацию magic bytes / поддельного расширения / лимита 10 МБ, смену расширения без дублей, CRUD для Operator Overrides и *Reset to default* с откатом `attribution.json`.
