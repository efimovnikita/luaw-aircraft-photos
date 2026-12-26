# 0005 — Build Companion App as a zero-resident C++17 local HTTP server with separate payload and game-directory storage

Status: accepted

We build the Companion App (`luaw-aircraft-photos.exe`) as a single zero-resident C++17 executable serving an embedded HTML/CSS/JS UI on `127.0.0.1` via `cpp-httplib` (matching `luaw-mistral-voice`), shipping `payload/libluawgeometry.windows.template_release.x86_64.dll` and `payload/aircraft_photos/` as separate files next to the executable. Unlike `luaw-mistral-voice`, runtime configuration (`aircraft_photos.json`), logs (`aircraft_photos.log`), and the Photo Library remain inside `<GameDir>\`, while `%LOCALAPPDATA%\luaw-aircraft-photos\` stores only Companion-local state (`ui.port` and saved manual `game_dir`).

## Considered Options

- **Tauri / Electron / Win32+WebView2 native window**: Eliminates the browser tab, but adds extra toolchains/runtimes or heavy COM boilerplate and breaks parity with `luaw-mistral-voice`.
- **Single `.exe` with embedded DLL and photos**: Simpler archive layout, but triggers Windows Defender "Trojan Dropper / DLL sideloading" heuristics when an unsigned binary drops a DLL next to a game executable.
- **Move `aircraft_photos.json` and `aircraft_photos.log` to `%APPDATA%` / `%LOCALAPPDATA%` + Portable Mode**: Matches `luaw-mistral-voice`'s storage layout, but is unnecessary for a 100% offline mod with no secrets or disk cache and would require modifying the already-stable C proxy DLL (`gdext_proxy.c`).

## Consequences

- `CMakeLists.txt` enables `LANGUAGES C CXX` (C for the proxy DLL and `photo_core`, C++17 for the Companion App and shared Steam/DLL inspection core).
- `gdext_proxy.c` requires zero runtime changes; Companion App edits `<GameDir>\aircraft_photos.json`, reads `<GameDir>\aircraft_photos.log`, and manages `<GameDir>\aircraft_photos\` directly.
- Release archives package `luaw-aircraft-photos.exe`, `payload/libluawgeometry.windows.template_release.x86_64.dll`, `payload/aircraft_photos/`, and `README.txt` cleanly with MSVC x64 (no UPX) and `SHA256SUMS.txt`.
