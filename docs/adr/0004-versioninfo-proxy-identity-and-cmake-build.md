# 0004 — Use CMake + Win32 VERSIONINFO for proxy DLL identity instead of repo-local DLL backups

Status: accepted

We migrate the build from direct `cl` invocation to `CMakeLists.txt` (MSVC x64, `ctest`) with an embedded Win32 `VERSIONINFO` resource (`ProductName = "LUAW Aircraft Photos"`, `FileVersion` injected from `LUAW_VERSION`), and consolidate installation/restoration into `build.ps1` with Steam auto-discovery. Instead of keeping a repo-local `backup/` copy and hardcoded SHA-256 of the game's original `libluawgeometry` DLL (as noted in the initial prototype in ADR-0001), `build.ps1` and the upcoming Companion Installer inspect `VERSIONINFO` to distinguish our proxy DLL from the original game DLL before creating or updating `.orig.dll`.

## Considered Options

- **Keep repo-local `backup/` DLL + SHA-256 check (`deploy.ps1` / `restore_backup.ps1`)**: Cannot be published in a public GitHub repository because it contains a copyrighted game binary, and breaks whenever Steam updates the original DLL.
- **Direct `cl` + `rc.exe` in `build.ps1` without CMake**: Slightly fewer files, but diverges from the sibling `luaw-mistral-voice` repository and complicates future CI/Companion App integration.
- **CMake + Win32 `VERSIONINFO` + unified `build.ps1` (chosen)**: Keeps the public repository 100% free of game binaries, matches `luaw-mistral-voice` conventions, and provides a clean `VERSIONINFO` contract for the future Companion Installer.

## Consequences

- `deploy.ps1`, `restore_backup.ps1`, and `smoke_proxy.c` are removed; `backup/` is excluded via `.gitignore`.
- Any installed `libluawgeometry.windows.template_release.x86_64.dll` whose `VERSIONINFO.ProductName` is not `"LUAW Aircraft Photos"` is treated as an original game DLL and safely preserved as `.orig.dll`.
