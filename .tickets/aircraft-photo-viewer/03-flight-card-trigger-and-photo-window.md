# 03: Tracer Bullet в игре — `Photo Trigger` в `Flight Card` и открытие `Photo Window`

**What to build:** Реализовать первый живой сквозной срез внутри *Line Up and Wait*: GDExtension proxy-DLL для `libluawgeometry` находит нативную `Flight Card` (`FlightPanel`), встраивает компактную кнопку `Photo Trigger` (~24×24 px) справа в заголовке `heading`, по клику открывает немодальное `Photo Window` (~420×320 px в тёмном стиле HUD слева от `Flight Card`), загружает реальную картинку из `Photo Library` через `Image.load_from_file` (или показывает `Photo Placeholder` с отсутствующим ICAO-кодом) и закрывается крестиком или повторным кликом по `Photo Trigger`.

**Blocked by:** 01

**Status:** done

- [x] Прокси-DLL загружает оригинальную `libluawgeometry.windows.template_release.x86_64.orig.dll` без ошибок и не затрагивает голосовой мод `libluawvoice`.
- [x] При выборе `Flight` в смене справа в заголовке `heading` внутри `FlightPanel` отображается компактная кнопка `Photo Trigger` (~24×24 px, `FOCUS_NONE`), не сдвигающая список команд.
- [x] Клик по `Photo Trigger` открывает немодальное `Photo Window` (~420×320 px) в тёмном полупрозрачном стиле HUD слева от `Flight Card` без постановки симуляции на паузу и без блокировки кликов по карте за пределами окна.
- [x] Внутри `Photo Window` отображается заголовок (позывной / тип ВС + кнопка закрытия `×`) и `TextureRect` (~400×240 px с сохранением пропорций), загружающий `Photo Asset` через `Image.load_from_file` + `ImageTexture.create_from_image` с кэшированием текущей текстуры.
- [x] Если файл фото для текущего `Aircraft Type` отсутствует на диске, окно всё равно открывается и показывает аккуратный `Photo Placeholder` с указанием отсутствующего ICAO-кода.
- [x] Окно закрывается кнопкой `×` и повторным кликом по `Photo Trigger`; в `aircraft_photos.log` нет ошибок `variant_call`.
