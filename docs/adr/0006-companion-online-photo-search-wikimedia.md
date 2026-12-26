# 0006 — Restrict online photo search to on-demand Wikimedia Commons lookups via WinHTTP in Companion App only

Status: accepted

The Companion App supports replacing baseline Aircraft Type photos and adding Operator Overrides via on-demand Wikimedia Commons API (`commons.wikimedia.org/w/api.php`) searches over WinHTTP, presenting up to 3 landscape preview candidates per query (with pagination for additional candidates) and saving the chosen image after magic-byte and 10 MB size validation while updating `<GameDir>\aircraft_photos\attribution.json`. The runtime proxy DLL (`libluawgeometry.windows.template_release.x86_64.dll`) remains 100% offline with zero network code, and the Companion App makes network requests strictly on explicit user action.

## Considered Options

- **Wikimedia Commons + arbitrary `https://` URL download**: More flexible for obscure liveries, but introduces open-ended URL fetching, inconsistent licensing metadata, and broader SSRF/content-handling surface for minimal gain over local file upload.
- **Third-party aviation/photo APIs (Planespotters, Flickr, Openverse)**: Requires API keys, stricter rate limits, or non-uniform licensing terms compared to Wikimedia Commons.
- **Strictly offline Companion App (local file upload only)**: Simpler, but forces players to manually search, download, and upload alternative aircraft photos outside the app.

## Consequences

- `luaw_companion_lib` links `winhttp` for Wikimedia Commons API queries and image downloads; `luaw_photos` (the game proxy DLL) stays completely network-free.
- Privacy guarantees remain clear: zero background requests, zero telemetry, and external traffic goes exclusively to `commons.wikimedia.org` / `upload.wikimedia.org` when the user explicitly searches for or downloads a photo.
- Local `<GameDir>\aircraft_photos\attribution.json` tracks updated metadata (`artist`, `license`, `source_url`, or `user_upload`) for customized baseline photos and restores original entries on *Reset to default*.
