# 01: CMake-сборка, Win32 VERSIONINFO и прогон ctest

**What to build:** Перевести сборку прокси-DLL (`libluawgeometry.windows.template_release.x86_64.dll`) и юнит-тестов `test_photo_core` на `CMakeLists.txt` (MSVC x64, static CRT `/MT`, `ctest`) со встроенным Win32 `VERSIONINFO` (`ProductName = "LUAW Aircraft Photos"`, `FileVersion = "<X.Y.Z>.0"`, версия задаётся через `LUAW_VERSION`), а также удалить устаревший прототип `smoke_proxy.c` и временные артефакты компиляции из корня репозитория.

**Blocked by:** None (can start immediately)

**Status:** ready-for-agent

- [ ] `cmake -S . -B build-msvc -A x64 -DLUAW_VERSION=1.0.0 -DBUILD_TESTING=ON` и `cmake --build build-msvc --config Release --parallel` завершаются без ошибок и предупреждений на `/W4`.
- [ ] `ctest --test-dir build-msvc --build-config Release --output-on-failure` запускает и успешно проходит `test_photo_core`.
- [ ] Собранная `libluawgeometry.windows.template_release.x86_64.dll` имеет Win32 `VERSIONINFO` с `ProductName == "LUAW Aircraft Photos"`, `FileVersion == "1.0.0.0"`, `OriginalFilename == "libluawgeometry.windows.template_release.x86_64.dll"` и не зависит от внешней MSVC Runtime DLL (static CRT `/MT`).
- [ ] Устаревший `smoke_proxy.c` и временные файлы сборки в корне (`*.dll`, `*.exp`, `*.lib`, `*.obj`) удалены.
