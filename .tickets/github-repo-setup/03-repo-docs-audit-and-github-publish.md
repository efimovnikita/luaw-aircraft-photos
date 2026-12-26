# 03: Оформление репозитория (README.md, LICENSE, .gitignore), аудит и публикация на GitHub

**What to build:** Оформить репозиторий по образцу `luaw-mistral-voice` (англоязычный `README.md`, `LICENSE` MIT, строгий `.gitignore`), инициализировать Git (`main`), провести аудит индекса на отсутствие запрещённых артефактов и локальных путей, сделать первичный коммит и опубликовать публичный репозиторий `efimovnikita/luaw-aircraft-photos` на GitHub (без CI и релизных тегов — они запланированы на следующий этап вместе с установщиком).

**Blocked by:** 02: Единый build.ps1 (автопоиск Steam, безопасный -Install/-Restore) и aircraft_photos.example.json

**Status:** ready-for-agent

- [ ] Создан `LICENSE` (MIT License, Copyright (c) 2026 Nikita Efimov) и `.gitignore`, исключающий `backup/`, `build/`, `build-*/`, `dist/`, `*.dll`, `*.exe`, `*.lib`, `*.exp`, `*.obj`, `*.pdb`, `*.bak`, `*.log`, `*.zip`, `aircraft_photos.json`, `aircraft_photos/preview.html`, `__pycache__/`, `*.pyc`.
- [ ] Создан англоязычный `README.md` в стиле `luaw-mistral-voice` с описанием мода, инструкцией локальной сборки/установки (`.\build.ps1 -Install` / `-Restore`), заметкой о планируемом standalone-установщике и GitHub Releases, разделами Configuration (`aircraft_photos.example.json`), Custom Operator Overrides, Building Locally, Photo Collection Tool, Privacy и License & Photo Attribution (MIT для кода, Wikimedia Commons по `attribution.json` для фото).
- [ ] Инициализирован Git (`main`); аудит `git ls-files` подтверждает: 0 запрещённых файлов (`backup/`, оригинальные DLL игры, артефакты сборки, `preview.html`, `__pycache__/`, `smoke_proxy.c`, `deploy.ps1`, `restore_backup.ps1`), 0 локальных путей (`X:\Steam`, `C:\Users\--`) в коде/скриптах/README, и присутствуют все 68 JPG + `attribution.json`, `LICENSE`, `README.md`, `aircraft_photos.example.json`, `CMakeLists.txt`, `docs/`, `GLOSSARY.md`, `.tickets/`.
- [ ] Создан публичный репозиторий `efimovnikita/luaw-aircraft-photos` на GitHub (`gh repo create --public`) и ветка `main` успешно отправлена (`gh repo view efimovnikita/luaw-aircraft-photos` подтверждает доступность).
