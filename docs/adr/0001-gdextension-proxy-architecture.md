# 0001 — Proxy `libluawgeometry` via GDExtension instead of patching `.pck` or `libluawvoice`

Status: accepted

We integrate the mod as a native Windows x86_64 GDExtension proxy DLL replacing `libluawgeometry.windows.template_release.x86_64.dll` (forwarding `luaw_geometry_init` to the renamed original `.orig.dll`) and interacting with the live Godot 4.8 `SceneTree` via `register_main_loop_callbacks` and hash-free `variant_call`. This keeps the 420 MB game executable untouched, survives most Steam updates without repacking, and avoids any conflict with the user's existing Mistral TTS mod in `libluawvoice`.

## Considered Options

- **Patch the embedded `.pck` inside `Line Up and Wait.exe`**: Cleanest native GDScript integration into `FlightPanel.show_flight`, but breaks on every Steam update and requires repacking a 420 MB binary.
- **Extend `libluawvoice` directly**: Couples two unrelated mods (TTS audio and UI photos) into one DLL and risks breaking the working voice-over setup.
- **External `override.cfg` + GDScript autoload**: Unverified in this release export and less deterministic than a proven GDExtension entry point.
- **Proxy `libluawgeometry` via GDExtension (chosen)**: Zero external DLL dependencies in `luaw_geometry.gdextension`, isolated from `libluawvoice`, and verified via smoke test on Godot 4.8.

## Consequences

- `deploy.ps1` and `restore_backup.ps1` must maintain an intact backup of the original `libluawgeometry` DLL (verified by SHA-256).
- Because we do not hardcode Godot 4.8 method bind hashes, all engine calls go through `variant_call` / `classdb_construct_object2`, trading a negligible per-call overhead for cross-patch ABI resilience.
