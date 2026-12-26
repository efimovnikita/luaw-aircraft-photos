# 0002 — Offline Photo Library next to game executable with operator override fallback

Status: accepted

Photo Assets are stored locally in `aircraft_photos/` next to `Line Up and Wait.exe` (mirroring the existing `mistral_voice_cache/` layout) and resolved strictly offline in order `<ICAO>_<OPERATOR>` → `<ICAO>` → Photo Placeholder. Because the simulator defines exactly 68 Aircraft Types, a one-time offline collection script (fetching from Wikimedia Commons with an HTML contact sheet for visual review) guarantees 100% coverage, zero runtime network latency, and trivial manual replacement by the user.

## Considered Options

- **Runtime online image lookup with disk cache**: Adds HTTP/TLS and scraping fragility inside the C GDExtension DLL, causes loading delays during active ATC shifts, and risks mismatched or watermarked results.
- **Store photos inside the repository only**: Keeps the Steam folder cleaner, but breaks consistency with the existing `mistral_voice_cache/` convention; an optional `photos_dir` field in `aircraft_photos.json` still allows redirecting to an external folder if desired.
- **Hide the Photo Trigger when a file is missing**: Prevents users from seeing the Tech Summary and makes it harder to notice which `<ICAO>` file is missing from disk.

## Consequences

- The runtime mod DLL needs no networking stack at all—only local filesystem lookup and Godot's `Image.load_from_file` + `ImageTexture.create_from_image`.
- The Photo Window always opens and displays the Tech Summary even when an image file is missing or deleted, showing a clear Photo Placeholder with the missing ICAO code.
