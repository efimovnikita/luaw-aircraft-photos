# 0003 — Commit the 68-photo library directly in Git alongside attribution metadata

Status: accepted

We commit the baseline 68 JPEG files (`aircraft_photos/*.jpg`, ~6.76 MB total) and `aircraft_photos/attribution.json` directly into the Git repository rather than downloading them during CI builds or distributing them via an external host. The codebase is licensed under MIT while the bundled photographs remain under their respective Wikimedia Commons licenses (CC BY, CC BY-SA, and Public Domain) documented in `attribution.json`.

## Considered Options

- **Fetch photos on demand in CI (`tools/fetch_photos.py`)**: Keeps binary assets out of Git history, but makes builds non-reproducible and fragile against Wikimedia Commons rate limits or upstream file renames.
- **Separate photo pack archive / external mirror**: Adds installation friction and splits a small (~6.76 MB) asset set across multiple downloads.
- **Commit `aircraft_photos/*.jpg` + `attribution.json` in Git (chosen)**: Guarantees fully reproducible, offline-capable builds (including future signed CI releases) and lets contributors inspect or replace individual aircraft photos via standard pull requests.

## Consequences

- `LICENSE` and `README.md` must explicitly state that MIT applies to source code while `aircraft_photos/*.jpg` follow the licenses and credits recorded in `aircraft_photos/attribution.json`.
- Generated developer preview files (such as `aircraft_photos/preview.html`) remain excluded via `.gitignore`.
