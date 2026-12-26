# 05: Онлайн-поиск 3 превьюшек на Wikimedia Commons и скачивание в Photo Manager

**What to build:** Добавить в **Photo Manager** возможность по явному запросу пользователя искать альтернативные фотографии на Wikimedia Commons (как для базового **Aircraft Type**, так и для **Operator Override**), получать до 3 горизонтальных превьюшек с пагинацией (*Show 3 more*) и устанавливать выбранное фото в один клик через бэкенд Companion App с обновлением `attribution.json` (при сохранении 100% оффлайн-режима прокси-DLL).

**Blocked by:** 04: Photo Manager — галерея 68 типов ВС, локальная загрузка, Operator Overrides и Reset to default

**Status:** ready-for-agent

- [ ] On-demand WinHTTP-клиент (`wikimedia_client`) обращается к конфигурируемому `WikimediaEndpoint` (по умолчанию `https://commons.wikimedia.org/w/api.php`, с поддержкой системного прокси WinHTTP), фильтрует только горизонтальные JPEG/PNG/WebP (`width > height`, `width >= 400`, без схем/SVG) и возвращает до 3 кандидатов с `title`, `thumb_url`, `download_url`, размерами, автором, лицензией, `source_url` и флагом/смещением пагинации.
- [ ] `GET /api/photos/search?query=<q>&offset=<n>` возвращает до 3 отфильтрованных превьюшек и параметры для загрузки следующей тройки (*Show 3 more*), не совершая никаких фоновых сетевых запросов без действия пользователя.
- [ ] `POST /api/photos/download` разрешает скачивание только с доверенных хостов Wikimedia (или тестового mock-хоста), ограничивает размер ответа `10 МБ`, валидирует magic bytes, сохраняет файл как базовое фото или **Operator Override** (удаляя конфликтующее старое расширение) и при замене базового фото обновляет `<GameDir>\aircraft_photos\attribution.json` (`artist`, `license`, `source_url`, `status = "wikimedia_custom"`).
- [ ] В панели деталей **Photo Manager** в веб-интерфейсе добавлен блок **Find Online (Wikimedia)** с редактируемой строкой запроса (автозаполнение названием ВС и оператором), отображением 3 превьюшек с метаданными, выбором фото в один клик и кнопкой **Show 3 more**.
- [ ] Прокси-DLL (`libluawgeometry...dll`) не линкуется с `winhttp` и остаётся полностью оффлайн.
- [ ] Интеграционные тесты в `test_companion` против локального mock HTTP-сервера Wikimedia проверяют фильтрацию вертикальных/неподдерживаемых файлов, выдачу 3 превьюшек + пагинацию, успешное скачивание и обновление `attribution.json`, а также отклонение недоверенных хостов и битых/слишком больших ответов.
