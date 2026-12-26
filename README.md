# Line Up and Wait — Aircraft Photos Mod

Native GDExtension proxy for `libluawgeometry.windows.template_release.x86_64.dll` in **Line Up and Wait** (Godot 4.8).  
Adds a compact **Photo Trigger** button to the native Flight Card header and opens a non-modal, draggable **Photo Window** showing a real-world aircraft photograph and a concise **Tech Summary** for the currently selected flight — 100% offline, without modifying `Line Up and Wait.exe`.

## Features

- **Offline library of all 68 Aircraft Types** — bundled in `aircraft_photos/` (`<ICAO>.jpg`) with source and license metadata in `aircraft_photos/attribution.json`. Covers airliners, general aviation, military aircraft, helicopters, and ground vehicles (`TUG`).
- **Non-modal, draggable Photo Window (~420×320 px)** — does not pause the simulation, updates live when switching flights, remembers its last position across restarts, and closes manually or on shift exit.
- **Tech Summary** — concise reference readout beneath each photo sourced directly from the simulator's own aircraft data (name, engine class, wake category, dimensions, speeds, and runway limits).
- **Safe Photo Placeholder** — if a photo is missing for a flight type, the window displays a clean placeholder with the ICAO code while keeping the Tech Summary accessible.
- **Compatible with [`luaw-mistral-voice`](https://github.com/efimovnikita/luaw-mistral-voice)** — proxies `libluawgeometry`, completely separate from `libluawvoice`, so both mods run side by side without conflicts.
- **Safe DLL backup & restore** — Win32 `VERSIONINFO` inspection (`ProductName = "LUAW Aircraft Photos"`) prevents `.orig.dll` from ever being overwritten by the proxy DLL and detects Steam game updates.

---

## Installation

> **Note:** A standalone Companion installer (`luaw-aircraft-photos.exe`) and prebuilt GitHub Releases are planned for the next release. For now, install by building locally with [`build.ps1`](build.ps1).

Requirements:
- Windows x64
- CMake 3.20+
- MSVC Build Tools (Visual Studio 2022, recommended) or MinGW-w64 `gcc`

```powershell
# Clone the repository
git clone https://github.com/efimovnikita/luaw-aircraft-photos.git
cd luaw-aircraft-photos

# Build, run unit tests, and install into your auto-detected Steam folder
.\build.ps1 -Install
```

What `.\build.ps1 -Install` does:
1. Auto-detects *Line Up and Wait* via the Windows Steam Registry and `libraryfolders.vdf` (override with `-GameDir "C:\Path\To\Line Up and Wait"`).
2. Saves the original `libluawgeometry.windows.template_release.x86_64.dll` to `libluawgeometry.windows.template_release.x86_64.orig.dll` (only when the existing DLL is not already this proxy).
3. Copies the built proxy DLL into the game folder.
4. Copies `aircraft_photos/*.jpg` and `aircraft_photos/attribution.json` into `<GameDir>\aircraft_photos\`, **preserving** any files you already customized and skipping `preview.html`.
5. Creates `<GameDir>\aircraft_photos.json` from `aircraft_photos.example.json` if it does not already exist.

### After a Steam Game Update

Steam updates may overwrite `libluawgeometry.windows.template_release.x86_64.dll` with the latest original file. Re-run:

```powershell
.\build.ps1 -Install
```

Because the updated file no longer has `ProductName = "LUAW Aircraft Photos"`, `build.ps1` automatically refreshes `.orig.dll` with the new original before re-installing the proxy, while preserving your `aircraft_photos.json` and custom photos.

### Restoring Original Game Files

```powershell
.\build.ps1 -Restore
```

Restores `libluawgeometry.windows.template_release.x86_64.dll` from `.orig.dll` and removes `.orig.dll`. You can also use Steam's *Properties -> Installed Files -> Verify integrity of game files*.

---

## Custom Operator / Livery Overrides

To show a specific airline livery or custom photo for a flight, place an image file in `<GameDir>\aircraft_photos\` using the naming pattern:

```text
<ICAO>_<OPERATOR>.<ext>
```

Supported extensions: `.jpg`, `.jpeg`, `.png`, `.webp`.

Resolution priority:
1. Operator-specific file (`<ICAO>_<OPERATOR>.<ext>`)
2. Type-generic file (`<ICAO>.<ext>`)
3. Built-in Photo Placeholder with the missing ICAO code

Example: placing `A320_DLH.jpg` displays a Lufthansa A320 for Lufthansa flights while falling back to `A320.jpg` for all other A320 operators. Re-running `.\build.ps1 -Install` never overwrites your existing files.

---

## Configuration (`aircraft_photos.json`)

The configuration file lives in `<GameDir>\aircraft_photos.json`. Default schema (see [`aircraft_photos.example.json`](aircraft_photos.example.json)):

```json
{
  "window_x": -1,
  "window_y": -1,
  "photos_dir": "aircraft_photos"
}
```

| Field | Default | Description |
| --- | --- | --- |
| `window_x` | `-1` | Last saved horizontal position of the Photo Window (`-1` uses the default placement). |
| `window_y` | `-1` | Last saved vertical position of the Photo Window (`-1` uses the default placement). |
| `photos_dir` | `"aircraft_photos"` | Path to the local Photo Library directory (relative to the game folder or absolute). |

---

## Building Locally (Developers)

```powershell
# Build Release (CMake, default build dir: build-msvc)
.\build.ps1

# Build and run unit tests (ctest)
.\build.ps1 -Test

# Build and install into an explicit game directory and version
.\build.ps1 -Install -GameDir "C:\Path\To\Line Up and Wait" -Version 1.0.0

# Restore original game DLL from .orig.dll
.\build.ps1 -Restore
```

Or invoke CMake directly:

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64 -DLUAW_VERSION=1.0.0 -DBUILD_TESTING=ON
cmake --build build-msvc --config Release --parallel
ctest --test-dir build-msvc --build-config Release --output-on-failure
```

The built DLL (`libluawgeometry.windows.template_release.x86_64.dll`) embeds Win32 `VERSIONINFO` with `ProductName = "LUAW Aircraft Photos"` and `FileVersion = "<X.Y.Z>.0"`.

---

## Photo Collection Tool (`tools/fetch_photos.py`)

The offline photo library in `aircraft_photos/` was built using [`tools/fetch_photos.py`](tools/fetch_photos.py), which reads the 68 Aircraft Types from `Line Up and Wait.exe` (embedded Godot 4 PCK) or a local `aircraft_types.json`, downloads appropriately licensed landscape photographs from Wikimedia Commons, writes `attribution.json`, and generates an optional local contact sheet (`aircraft_photos/preview.html`, ignored by Git).

```powershell
# Validate the bundled library against your game executable
python tools/fetch_photos.py --source "C:\Path\To\Line Up and Wait.exe" --validate-only

# Regenerate the local HTML contact sheet without re-downloading images
python tools/fetch_photos.py --source "C:\Path\To\Line Up and Wait.exe" --preview-only

# Run Python unit tests
python -m unittest tools/test_fetch_photos.py
```

Set `LUAW_GAME_EXE` to enable the optional live-executable PCK extraction test when running `tools/test_fetch_photos.py`.

---

## Privacy

- **100% offline at runtime:** The proxy DLL (`libluawgeometry.windows.template_release.x86_64.dll`) makes zero network requests and has no telemetry, analytics, or crash reporting.
- **No external dependencies:** All 68 baseline photographs are read locally from `aircraft_photos/`.
- **Optional developer tool:** Only [`tools/fetch_photos.py`](tools/fetch_photos.py) contacts Wikimedia Commons / Wikipedia APIs, and only when run manually to rebuild or update the photo library.

---

## License & Photo Attribution

- **Source code:** Licensed under the [MIT License](LICENSE) — Copyright (c) 2026 Nikita Efimov.
- **Aircraft photographs (`aircraft_photos/*.jpg`):** Not covered by the MIT License. Each image is sourced from **Wikimedia Commons** under its original license (CC BY, CC BY-SA, or Public Domain). Full source URLs, titles, and licenses for every image are recorded in [`aircraft_photos/attribution.json`](aircraft_photos/attribution.json).
- **Game files:** This repository does **not** include any proprietary *Line Up and Wait* binaries or assets.
