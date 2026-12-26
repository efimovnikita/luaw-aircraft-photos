# Line Up and Wait — Aircraft Photos Mod

Native GDExtension proxy for `libluawgeometry.windows.template_release.x86_64.dll` in **Line Up and Wait** (Godot 4.8), paired with a zero-resident **Companion App** (`luaw-aircraft-photos.exe`).  
Adds a compact **Photo Trigger** button to the native Flight Card header and opens a non-modal, draggable **Photo Window** showing a real-world aircraft photograph and a concise **Tech Summary** for the currently selected flight — without modifying `Line Up and Wait.exe`.

## Features

- **Zero-resident Companion App (`luaw-aircraft-photos.exe`)** — local HTTP server on `127.0.0.1:<ephemeral>` with CSRF protection, single-instance handling, automatic browser launch, and auto-exit ~7 seconds after closing the tab. Nothing stays running in the background or system tray while you play.
- **Built-in Photo Manager** — browse all 68 bundled Aircraft Types (including read-only preview before installing), replace any base photo (`<ICAO>.<ext>`), manage **Operator Overrides** (`<ICAO>_<OPERATOR>.<ext>`), reset customized types back to default, and optionally fetch 3 landscape previews on demand from **Wikimedia Commons**.
- **Offline library of all 68 Aircraft Types** — bundled in `payload/aircraft_photos/` (`<ICAO>.jpg`) with source and license metadata in `attribution.json`. Covers airliners, general aviation, military aircraft, helicopters, and ground vehicles (`TUG`).
- **Non-modal, draggable Photo Window (~420×320 px)** — does not pause the simulation, updates live when switching flights, remembers its last position across restarts, and closes manually or on shift exit.
- **Tech Summary** — concise reference readout beneath each photo sourced directly from the simulator's own aircraft data (name, engine class, wake category, dimensions, speeds, and runway limits).
- **Safe DLL backup & restore** — Win32 `VERSIONINFO` inspection (`ProductName = "LUAW Aircraft Photos"`) + BCrypt SHA-256 (without `LoadLibrary`) prevents `.orig.dll` from ever being overwritten by the proxy DLL, blocks unsafe installs if `.orig.dll` is missing, and detects Steam game updates.
- **Compatible with [`luaw-mistral-voice`](https://github.com/efimovnikita/luaw-mistral-voice)** — proxies `libluawgeometry`, completely separate from `libluawvoice`, with distinct mutexes, `%LOCALAPPDATA%` folders, and ephemeral ports.

---

## Installation (Steam Players)

1. Download **`LUAW-Aircraft-Photos-vX.Y.Z-win64.zip`** from the [GitHub Releases](https://github.com/efimovnikita/luaw-aircraft-photos/releases) page (and optionally verify its hash against `SHA256SUMS.txt`).
2. Extract the **entire** archive to any folder (keep the `payload/` folder next to `luaw-aircraft-photos.exe`).
3. Run **`luaw-aircraft-photos.exe`**. It opens the Companion App UI in your default browser.
4. Confirm the auto-detected *Line Up and Wait* folder (or click **Browse** to select it manually) and click **Install / Enable**:
   - Backs up the original `libluawgeometry.windows.template_release.x86_64.dll` to `.orig.dll`.
   - Installs the proxy DLL from `payload/`.
   - Non-destructively copies missing baseline photos and `attribution.json` into `<GameDir>\aircraft_photos\`.
   - Creates `<GameDir>\aircraft_photos.json` if it does not already exist.
5. Close the browser tab and launch *Line Up and Wait* from Steam.

### After a Steam Game Update

If Steam updates the game and overwrites the proxy DLL with a new original file:
1. Open **`luaw-aircraft-photos.exe`**.
2. Click **Re-apply**.

The new original DLL safely refreshes `.orig.dll` before the proxy is re-installed, while preserving your `aircraft_photos.json`, custom photos, and Operator Overrides.

### Restoring Original Game Files

Open **`luaw-aircraft-photos.exe`** and click **Restore Original** (restores the original DLL from `.orig.dll` and removes `.orig.dll`, while keeping your `aircraft_photos/` folder and `aircraft_photos.json`). You can also use Steam's *Properties → Installed Files → Verify integrity of game files*.

---

## Photo Manager & Operator Overrides

Inside the **Photo Manager** section of `luaw-aircraft-photos.exe`:
- **Read-only preview before install:** browse all 68 bundled aircraft types straight from `payload/aircraft_photos/` before modifying your game folder.
- **Custom base photos (`<ICAO>.<ext>`):** upload a local `.jpg`, `.jpeg`, `.png`, or `.webp` file (up to 10 MB, magic-byte verified), or click **Reset to Default** to restore the original image and `attribution.json` entry.
- **Operator Overrides (`<ICAO>_<OPERATOR>.<ext>`):** add airline/operator-specific liveries (for example `A320_DLH.jpg`) and delete them anytime. Resolution priority in game is:
  1. `<ICAO>_<OPERATOR>.<ext>`
  2. `<ICAO>.<ext>`
  3. Built-in Photo Placeholder with the missing ICAO code
- **Find Online (Wikimedia Commons):** explicitly click **Find Online** on any aircraft type to retrieve up to 3 landscape previews (with **Show 3 more** pagination) and install your choice in one click with automatic `attribution.json` updates.

---

## Settings & Logs

- **`<GameDir>\aircraft_photos.json`** — edit `photos_dir` or click **Reset Photo Window Position** (`window_x = -1`, `window_y = -1`). Default schema (see [`aircraft_photos.example.json`](aircraft_photos.example.json)):
  ```json
  {
    "window_x": -1,
    "window_y": -1,
    "photos_dir": "aircraft_photos"
  }
  ```
- **Open Photo Library Folder** — opens the resolved `photos_dir` in Windows Explorer.
- **Logs** — view and copy the tail of `<GameDir>\aircraft_photos.log` for bug reports.

---

## Privacy

- **Proxy DLL (`libluawgeometry.windows.template_release.x86_64.dll`):** **100% offline.** During gameplay it makes **0 network requests** and has no telemetry, analytics, or crash reporting.
- **Companion App (`luaw-aircraft-photos.exe`):** binds strictly to `127.0.0.1` with CSRF protection. It contacts `commons.wikimedia.org` / `upload.wikimedia.org` **only** when you explicitly click **Find Online** or select a preview image to download. No background requests or telemetry exist.
- **Developer script:** [`tools/fetch_photos.py`](tools/fetch_photos.py) contacts Wikimedia Commons / Wikipedia APIs only when run manually.

---

## Releases, Code Signing & Distribution

- **GitHub Releases:** tagged `v*` pushes automatically build both binaries on `windows-latest` (MSVC x64, static CRT `/MT`, `asInvoker` manifest, Win32 `VERSIONINFO`, no UPX), run `ctest`, audit the release ZIP contents (confirming all 68 baseline photos and no proprietary game files), and publish `LUAW-Aircraft-Photos-vX.Y.Z-win64.zip` + `SHA256SUMS.txt`.
- **SignPath.io readiness:** the build configuration and separate `payload/` layout are ready for open-source code signing via SignPath.io (matching `luaw-mistral-voice`).
- **Nexus Mods:** release archives contain zero proprietary *Line Up and Wait* files and can be redistributed alongside GitHub Releases.

---

## Building Locally (Developers)

Requirements: Windows x64, CMake 3.20+, Visual Studio Build Tools (MSVC x64).

```powershell
# Build Release (DLL + Companion App, default build dir: build-msvc)
.\build.ps1

# Build and run unit + integration tests (ctest) with explicit version
.\build.ps1 -Test -Version 1.0.0

# Build and install proxy DLL + baseline photos into Steam folder
.\build.ps1 -Install -GameDir "C:\Path\To\Line Up and Wait"

# Restore original game DLL from .orig.dll
.\build.ps1 -Restore
```

Or invoke CMake directly:

```powershell
cmake -S . -B build-msvc -A x64 -DLUAW_VERSION=1.0.0 -DBUILD_TESTING=ON
cmake --build build-msvc --config Release --parallel
ctest --test-dir build-msvc --build-config Release --output-on-failure
```

---

## Photo Collection Tool (`tools/fetch_photos.py`)

```powershell
python tools/fetch_photos.py --source "C:\Path\To\Line Up and Wait.exe" --validate-only
python tools/fetch_photos.py --source "C:\Path\To\Line Up and Wait.exe" --preview-only
python -m unittest tools/test_fetch_photos.py
```

---

## License & Photo Attribution

- **Source code:** [MIT License](LICENSE) — Copyright (c) 2026 Nikita Efimov.
- **Aircraft photographs (`aircraft_photos/*.jpg`):** sourced from **Wikimedia Commons** under their original licenses (CC BY, CC BY-SA, or Public Domain). Full metadata is stored in [`aircraft_photos/attribution.json`](aircraft_photos/attribution.json).
- **Game files:** this repository does **not** include any proprietary *Line Up and Wait* binaries or assets.
