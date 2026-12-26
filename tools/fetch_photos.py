#!/usr/bin/env python3
"""Offline Photo Library generator for LUAW Aircraft Photos.

Extracts all 68 Aircraft Types from Line Up and Wait.exe (embedded Godot 4 PCK)
or a local aircraft_types.json file, downloads real aircraft photographs from
Wikimedia Commons into <out_dir>/<ICAO>.jpg, records attribution.json, and
generates a dark-themed HTML contact sheet (preview.html).
"""

from __future__ import annotations

import argparse
import html
import io
import json
import re
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any, Callable

DEFAULT_GAME_EXE: Path | None = None
DEFAULT_OUT_DIR = Path("aircraft_photos")
WIKIMEDIA_API_URL = "https://commons.wikimedia.org/w/api.php"
WIKIPEDIA_API_URL = "https://en.wikipedia.org/w/api.php"
USER_AGENT = "LUAW-Aircraft-Photos/1.0 (https://github.com/efimovnikita/luaw-aircraft-photos; offline photo library builder)"

PCK_MAGIC = b"GDPC"
PACK_REL_FILEBASE = 1 << 1
AIRCRAFT_TYPES_PCK_PATH = "data/aircraft_types.json"

ALLOWED_MIMES = {"image/jpeg", "image/jpg", "image/png", "image/webp"}
IMAGE_EXTENSIONS = (".jpg", ".jpeg", ".png", ".webp")

REJECT_TITLE_RE = re.compile(
    r"\b("
    r"diagram|schematic|drawing|3-view|three-view|blueprint|silhouette|"
    r"icon|logo|map|chart|graph|coat of arms|patch|badge|insignia|emblem|"
    r"cockpit|instrument panel|flight deck|cabin|interior|seat|lavatory|"
    r"scale model|model kit|diecast|toy|lego|"
    r"cutaway|profile|stamp|flag|painting|artwork|poster|brochure|manual|"
    r"crash|wreck|accident|debris|burnt|destroyed|scrap|boneyard|graveyard|"
    r"svg|vector|table|infographic|comparison|line art|wireframe"
    r")\b",
    re.IGNORECASE,
)

WIKIPEDIA_TITLES: dict[str, str] = {
    "TUG": "Pushback tractor",
    "A20N": "Airbus A320neo family",
    "A21N": "Airbus A320neo family",
    "B737": "Boeing 737 Next Generation",
    "B738": "Boeing 737 Next Generation",
    "B744": "Boeing 747-400",
    "B772": "Boeing 777",
    "BCS3": "Airbus A220",
    "BT67": "Basler BT-67",
    "C17": "Boeing C-17 Globemaster III",
    "CL60": "Bombardier Challenger 600 series",
    "E190": "Embraer E-Jet family",
    "EC35": "Eurocopter EC135",
    "GLF5": "Gulfstream G550",
    "K35R": "Boeing KC-135 Stratotanker",
    "SW4": "Fairchild Swearingen Metroliner",
}

SPECIAL_QUERIES: dict[str, list[str]] = {
    "TUG": [
        "aircraft pushback tug",
        "pushback tractor airport",
        "airplane tow tug",
    ],
    "BT67": [
        "Basler BT-67",
        "Basler BT-67 aircraft",
    ],
    "K35R": [
        "Boeing KC-135 Stratotanker",
        "KC-135R aircraft",
    ],
    "C17": [
        "Boeing C-17 Globemaster III",
        "C-17 aircraft",
    ],
    "SW4": [
        "Fairchild Swearingen Metroliner",
        "Fairchild Metro III aircraft",
    ],
    "LJ75": [
        "Learjet 75",
        "Learjet 75 aircraft",
    ],
}


def strip_html_tags(text: str) -> str:
    if not text:
        return ""
    return re.sub(r"<[^>]+>", "", html.unescape(text)).strip()


def filter_aircraft_types(raw: dict[str, Any]) -> dict[str, dict[str, Any]]:
    result: dict[str, dict[str, Any]] = {}
    for key, value in raw.items():
        if key.startswith("_") or not isinstance(value, dict):
            continue
        result[key.upper()] = value
    return result


def extract_aircraft_types_from_pck(exe_path: str | Path) -> dict[str, dict[str, Any]]:
    """Extract data/aircraft_types.json from an embedded Godot 4 PCK executable."""
    path = Path(exe_path)
    file_size = path.stat().st_size

    with path.open("rb") as f:
        # Check tail for embedded PCK
        f.seek(file_size - 12)
        pck_size, magic = struct.unpack("<Q4s", f.read(12))
        if magic == PCK_MAGIC:
            pck_start = file_size - pck_size - 12
        else:
            # Maybe standalone .pck
            f.seek(0)
            if f.read(4) == PCK_MAGIC:
                pck_start = 0
            else:
                raise ValueError(f"No Godot PCK archive found in {path}")

        f.seek(pck_start)
        header_magic = f.read(4)
        if header_magic != PCK_MAGIC:
            raise ValueError(f"Invalid PCK header magic at offset {pck_start} in {path}")

        fmt_ver, _maj, _min, _patch, flags = struct.unpack("<IIIII", f.read(20))
        files_base = struct.unpack("<Q", f.read(8))[0]

        if fmt_ver >= 3:
            dir_offset = struct.unpack("<Q", f.read(8))[0]
            f.seek(pck_start + dir_offset)
        else:
            # PCK v2: 16 reserved uint32 (64 bytes)
            f.seek(pck_start + 4 + 20 + 8 + 64)

        file_count = struct.unpack("<I", f.read(4))[0]
        target_norm = AIRCRAFT_TYPES_PCK_PATH.lower()

        for _ in range(file_count):
            path_len = struct.unpack("<I", f.read(4))[0]
            entry_path = f.read(path_len).rstrip(b"\x00").decode("utf-8", "replace")
            offset, size = struct.unpack("<QQ", f.read(16))
            _md5 = f.read(16)
            _entry_flags = struct.unpack("<I", f.read(4))[0]

            if entry_path.replace("\\", "/").lstrip("/").lower() == target_norm:
                abs_offset = (
                    pck_start + files_base + offset
                    if (flags & PACK_REL_FILEBASE)
                    else pck_start + offset
                )
                f.seek(abs_offset)
                raw_bytes = f.read(size)
                data = json.loads(raw_bytes.decode("utf-8"))
                return filter_aircraft_types(data)

    raise FileNotFoundError(f"{AIRCRAFT_TYPES_PCK_PATH} not found inside {path}")


def load_aircraft_types(source_path: str | Path) -> dict[str, dict[str, Any]]:
    """Load Aircraft Types from either a local JSON file or a Godot .exe/.pck."""
    path = Path(source_path)
    if path.suffix.lower() == ".json":
        data = json.loads(path.read_text(encoding="utf-8"))
        return filter_aircraft_types(data)
    return extract_aircraft_types_from_pck(path)


def build_search_queries(icao: str, info: dict[str, Any]) -> list[str]:
    """Build ordered Wikimedia Commons search queries for an Aircraft Type."""
    code = icao.upper()
    if code in SPECIAL_QUERIES:
        return list(SPECIAL_QUERIES[code])

    name = str(info.get("name", "")).strip()
    shape = str(info.get("shape", "")).strip().lower()
    queries: list[str] = []

    if name:
        if shape == "helicopter":
            queries.append(f"{name} helicopter")
            queries.append(name)
        elif shape == "tug":
            queries.append(f"aircraft pushback {name}")
            queries.append("aircraft pushback tug")
        else:
            queries.append(f"{name} aircraft")
            queries.append(name)

    queries.append(f"{code} aircraft")
    # Deduplicate while preserving order
    seen: set[str] = set()
    deduped: list[str] = []
    for q in queries:
        ql = q.lower()
        if ql not in seen:
            seen.add(ql)
            deduped.append(q)
    return deduped


def filter_and_rank_candidates(
    pages: dict[str, Any],
    target_width: int = 800,
    query_hint: str = "",
) -> list[dict[str, Any]]:
    """Filter out non-photo/SVG/diagram/portrait/tiny results and rank candidates."""
    hint_tokens = [
        tok for tok in re.findall(r"[a-z0-9]+", query_hint.lower()) if len(tok) >= 2
    ]
    candidates: list[dict[str, Any]] = []

    for page in pages.values():
        title = str(page.get("title", ""))
        imageinfo_list = page.get("imageinfo") or []
        if not imageinfo_list:
            continue
        ii = imageinfo_list[0]

        mime = str(ii.get("mime", "")).lower()
        if mime not in ALLOWED_MIMES:
            continue

        if title.lower().endswith(".svg") or REJECT_TITLE_RE.search(title):
            continue

        width = int(ii.get("width") or 0)
        height = int(ii.get("height") or 0)
        if width < 400 or height < 250:
            continue

        aspect = width / height
        if aspect < 1.05 or aspect > 2.6:
            continue

        extmeta = ii.get("extmetadata") or {}
        license_name = strip_html_tags(
            str((extmeta.get("LicenseShortName") or {}).get("value", ""))
        ) or strip_html_tags(str((extmeta.get("UsageTerms") or {}).get("value", "")))
        artist = strip_html_tags(str((extmeta.get("Artist") or {}).get("value", "")))

        thumburl = str(ii.get("thumburl") or "")
        orig_url = str(ii.get("url") or "")
        download_url = thumburl if thumburl and width > target_width else (orig_url or thumburl)
        if not download_url:
            continue

        source_url = str(ii.get("descriptionurl") or "")

        # Score: prefer 3:2 / 16:9 landscape, JPEG, width >= target_width, matching tokens
        score = 0.0
        score -= abs(aspect - 1.5) * 40.0
        if 1.25 <= aspect <= 1.85:
            score += 20.0
        if mime in ("image/jpeg", "image/jpg"):
            score += 25.0
        if width >= target_width:
            score += 15.0
        if width >= 1200:
            score += 5.0

        title_low = title.lower()
        for tok in hint_tokens:
            if tok in title_low:
                score += 10.0

        # Slightly prefer exterior aviation phrasing
        if any(w in title_low for w in ("landing", "takeoff", "taxi", "apron", "airport")):
            score += 6.0

        # Slightly discourage Wikipedia-style "closeup" or "nose" or "tail" if full shots exist
        if any(w in title_low for w in ("detail", "closeup", "close-up", "wingtip", "engine cowling", "wheel")):
            score -= 18.0

        candidates.append(
            {
                "title": title,
                "download_url": download_url,
                "source_url": source_url,
                "license": license_name or "Unknown",
                "artist": artist,
                "width": width,
                "height": height,
                "mime": mime,
                "score": score,
            }
        )

    candidates.sort(key=lambda c: c["score"], reverse=True)
    return candidates


def _http_get_bytes(url: str, timeout: int = 30, max_retries: int = 3) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    last_err: Exception | None = None
    for attempt in range(max_retries):
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                return resp.read()
        except urllib.error.HTTPError as err:
            last_err = err
            if err.code in (429, 500, 502, 503, 504) and attempt < max_retries - 1:
                retry_after = err.headers.get("Retry-After")
                wait = float(retry_after) if retry_after and retry_after.isdigit() else (2.0 * (attempt + 1))
                time.sleep(min(wait, 15.0))
                continue
            raise
        except (urllib.error.URLError, TimeoutError) as err:
            last_err = err
            if attempt < max_retries - 1:
                time.sleep(1.5 * (attempt + 1))
                continue
            raise
    assert last_err is not None
    raise last_err


def fetch_wikimedia_candidates(
    query: str,
    target_width: int = 800,
    limit: int = 25,
    http_get: Callable[[str], bytes] = _http_get_bytes,
) -> list[dict[str, Any]]:
    params = urllib.parse.urlencode(
        {
            "action": "query",
            "format": "json",
            "generator": "search",
            "gsrnamespace": "6",
            "gsrsearch": query,
            "gsrlimit": str(limit),
            "prop": "imageinfo",
            "iiprop": "url|size|mime|extmetadata",
            "iiurlwidth": str(target_width),
            "iiextmetadatafilter": "LicenseShortName|UsageTerms|Artist",
        }
    )
    url = f"{WIKIMEDIA_API_URL}?{params}"
    payload = json.loads(http_get(url).decode("utf-8"))
    if "error" in payload:
        err = payload["error"]
        code = err.get("code", "unknown") if isinstance(err, dict) else "unknown"
        info = err.get("info", str(err)) if isinstance(err, dict) else str(err)
        raise RuntimeError(f"Wikimedia API error ({code}): {info}")
    pages = (payload.get("query") or {}).get("pages") or {}
    return filter_and_rank_candidates(pages, target_width=target_width, query_hint=query)


def _extract_pageimage_candidate(pages: dict[str, Any]) -> dict[str, Any] | None:
    for page in pages.values():
        thumb = page.get("thumbnail") or {}
        src = str(thumb.get("source") or "")
        pageimage = str(page.get("pageimage") or "")
        if not src or not pageimage:
            continue
        if pageimage.lower().endswith(".svg") or REJECT_TITLE_RE.search(pageimage):
            continue
        width = int(thumb.get("width") or 0)
        height = int(thumb.get("height") or 0)
        if width and height:
            aspect = width / height
            if aspect < 1.05 or aspect > 2.6:
                continue
        return {
            "title": f"File:{pageimage}",
            "download_url": src,
            "source_url": f"https://commons.wikimedia.org/wiki/File:{urllib.parse.quote(pageimage)}",
            "license": "Wikimedia Commons (see source)",
            "artist": "",
            "width": width,
            "height": height,
            "mime": "image/jpeg",
            "score": 1.0,
        }
    return None


def fetch_wikipedia_pageimage(
    icao: str,
    info: dict[str, Any],
    target_width: int = 800,
    http_get: Callable[[str], bytes] = _http_get_bytes,
) -> dict[str, Any] | None:
    code = icao.upper()
    title = WIKIPEDIA_TITLES.get(code) or str(info.get("name", "")).strip()
    if not title:
        return None

    # 1) Direct article title lookup (follows redirects)
    params = urllib.parse.urlencode(
        {
            "action": "query",
            "format": "json",
            "redirects": "1",
            "prop": "pageimages",
            "pithumbsize": str(target_width),
            "titles": title,
        }
    )
    payload = json.loads(http_get(f"{WIKIPEDIA_API_URL}?{params}").decode("utf-8"))
    pages = (payload.get("query") or {}).get("pages") or {}
    candidate = _extract_pageimage_candidate(pages)
    if candidate:
        return candidate

    # 2) Search fallback on English Wikipedia
    search_params = urllib.parse.urlencode(
        {
            "action": "query",
            "format": "json",
            "generator": "search",
            "gsrsearch": title,
            "gsrlimit": "3",
            "prop": "pageimages",
            "pithumbsize": str(target_width),
        }
    )
    payload = json.loads(http_get(f"{WIKIPEDIA_API_URL}?{search_params}").decode("utf-8"))
    pages = (payload.get("query") or {}).get("pages") or {}
    return _extract_pageimage_candidate(pages)


def find_best_candidate(
    icao: str,
    info: dict[str, Any],
    target_width: int = 800,
    http_get: Callable[[str], bytes] = _http_get_bytes,
) -> dict[str, Any] | None:
    queries = build_search_queries(icao, info)
    last_err: Exception | None = None
    for query in queries:
        try:
            candidates = fetch_wikimedia_candidates(query, target_width=target_width, http_get=http_get)
            if candidates:
                return candidates[0]
        except Exception as err:
            last_err = err
    try:
        wp_candidate = fetch_wikipedia_pageimage(icao, info, target_width=target_width, http_get=http_get)
        if wp_candidate:
            return wp_candidate
    except Exception as err:
        last_err = err
    if last_err is not None:
        raise last_err
    return None


def is_valid_image_bytes(data: bytes) -> bool:
    if len(data) < 12:
        return False
    # JPEG
    if data[:3] == b"\xff\xd8\xff":
        return True
    # PNG
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return True
    # WEBP
    if data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        return True
    return False


def _ensure_jpeg_bytes(data: bytes) -> bytes:
    """If downloaded bytes are PNG/WEBP and Pillow is available, convert to JPEG."""
    if data[:3] == b"\xff\xd8\xff":
        return data
    try:
        from PIL import Image

        with Image.open(io.BytesIO(data)) as img:
            rgb = img.convert("RGB")
            buf = io.BytesIO()
            rgb.save(buf, format="JPEG", quality=88, optimize=True)
            return buf.getvalue()
    except ImportError:
        return data


def download_photo(
    url: str,
    dest_path: str | Path,
    http_get: Callable[[str], bytes] = _http_get_bytes,
) -> None:
    data = http_get(url)
    if not is_valid_image_bytes(data):
        raise ValueError(f"Downloaded payload from {url} is not a valid image")
    jpeg_data = _ensure_jpeg_bytes(data)
    out = Path(dest_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_suffix(out.suffix + ".tmp")
    tmp.write_bytes(jpeg_data)
    tmp.replace(out)


def load_attribution(path: str | Path) -> dict[str, dict[str, Any]]:
    p = Path(path)
    if not p.exists():
        return {}
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def generate_attribution(path: str | Path, attribution: dict[str, dict[str, Any]]) -> None:
    p = Path(path)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(attribution, indent=2, ensure_ascii=False, sort_keys=True), encoding="utf-8")


def sync_library(
    aircraft_types: dict[str, dict[str, Any]],
    out_dir: str | Path,
    *,
    force: bool = False,
    target_width: int = 800,
    delay: float = 0.25,
    only: set[str] | None = None,
    limit: int | None = None,
    candidate_finder: Callable[..., dict[str, Any] | None] = find_best_candidate,
    downloader: Callable[[str, str | Path], None] = download_photo,
    progress: Callable[[str], None] | None = None,
) -> dict[str, dict[str, Any]]:
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)

    attr_path = out / "attribution.json"
    attribution = load_attribution(attr_path)

    processed = 0
    for icao, info in aircraft_types.items():
        if only is not None and icao not in only:
            continue
        if limit is not None and processed >= limit:
            break

        dest = out / f"{icao}.jpg"
        existing = dest.exists() and dest.stat().st_size > 0
        if existing and not force:
            prev = attribution.get(icao, {})
            attribution[icao] = {
                "file": dest.name,
                "name": info.get("name", icao),
                "status": "skipped_existing",
                "title": prev.get("title", ""),
                "source_url": prev.get("source_url", ""),
                "download_url": prev.get("download_url", ""),
                "license": prev.get("license", ""),
                "artist": prev.get("artist", ""),
            }
            if progress:
                progress(f"[SKIP] {icao}: already exists")
            processed += 1
            continue

        try:
            candidate = candidate_finder(icao, info, target_width=target_width)
            if not candidate:
                attribution[icao] = {
                    "file": dest.name,
                    "name": info.get("name", icao),
                    "status": "missing",
                    "source_url": "",
                    "license": "",
                }
                if progress:
                    progress(f"[MISS] {icao}: no suitable Wikimedia Commons photo found")
            else:
                downloader(candidate["download_url"], dest)
                attribution[icao] = {
                    "file": dest.name,
                    "name": info.get("name", icao),
                    "status": "downloaded",
                    "title": candidate.get("title", ""),
                    "source_url": candidate.get("source_url", ""),
                    "download_url": candidate.get("download_url", ""),
                    "license": candidate.get("license", ""),
                    "artist": candidate.get("artist", ""),
                }
                if progress:
                    progress(f"[ OK ] {icao}: {candidate.get('title', '')}")
        except Exception as err:
            attribution[icao] = {
                "file": dest.name,
                "name": info.get("name", icao),
                "status": "error",
                "error": str(err),
                "source_url": "",
                "license": "",
            }
            if progress:
                progress(f"[ERR ] {icao}: {err}")

        processed += 1
        generate_attribution(attr_path, attribution)
        if delay > 0:
            time.sleep(delay)

    return attribution


def generate_preview_html(
    aircraft_types: dict[str, dict[str, Any]],
    out_dir: str | Path,
    attribution: dict[str, dict[str, Any]],
) -> Path:
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    preview_path = out / "preview.html"

    total = len(aircraft_types)
    present_count = 0
    cards_html: list[str] = []

    for icao in sorted(aircraft_types.keys()):
        info = aircraft_types[icao]
        name = str(info.get("name", icao))
        shape = str(info.get("shape", ""))
        engines = str(info.get("engines", ""))
        wake = str(info.get("wake", ""))
        attr = attribution.get(icao, {})
        img_file = out / f"{icao}.jpg"
        has_file = img_file.exists() and img_file.stat().st_size > 0
        if has_file:
            present_count += 1

        status = str(attr.get("status") or ("present" if has_file else "missing"))
        source_url = str(attr.get("source_url") or "")
        license_text = str(attr.get("license") or "")

        if has_file:
            img_block = f'<img src="{html.escape(img_file.name)}" alt="{html.escape(icao)}" loading="lazy">'
        else:
            img_block = f'<div class="placeholder">No photo: {html.escape(icao)}</div>'

        meta_parts = [p for p in (shape, engines, wake) if p]
        meta_line = " · ".join(meta_parts)

        source_link = (
            f'<a href="{html.escape(source_url)}" target="_blank" rel="noopener">Wikimedia</a>'
            if source_url
            else ""
        )
        license_html = html.escape(license_text) if license_text else "—"
        footer_right = f"{source_link} ({license_html})" if source_link else license_html

        badge_cls = "ok" if status in ("downloaded", "skipped_existing", "present") else "bad"

        cards_html.append(
            f"""    <article class="card {badge_cls}">
      <div class="img-wrap">{img_block}</div>
      <div class="body">
        <div class="row">
          <strong class="icao">{html.escape(icao)}</strong>
          <span class="badge {badge_cls}">{html.escape(status)}</span>
        </div>
        <div class="name">{html.escape(name)}</div>
        <div class="meta">{html.escape(meta_line)}</div>
        <div class="source">{footer_right}</div>
      </div>
    </article>"""
        )

    doc = f"""<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>LUAW Aircraft Photos — Contact Sheet ({present_count}/{total})</title>
  <style>
    :root {{
      color-scheme: dark;
      --bg: #0e1217;
      --card: #161c24;
      --border: #2a3441;
      --text: #e6edf3;
      --muted: #8b949e;
      --ok: #2ea043;
      --bad: #da3633;
      --accent: #58a6ff;
    }}
    * {{ box-sizing: border-box; }}
    body {{
      margin: 0;
      padding: 20px;
      background: var(--bg);
      color: var(--text);
      font-family: system-ui, -apple-system, Segoe UI, Roboto, sans-serif;
    }}
    header {{
      display: flex;
      justify-content: space-between;
      align-items: baseline;
      flex-wrap: wrap;
      gap: 12px;
      margin-bottom: 18px;
      border-bottom: 1px solid var(--border);
      padding-bottom: 12px;
    }}
    h1 {{ margin: 0; font-size: 20px; }}
    .summary {{ color: var(--muted); font-size: 14px; }}
    .grid {{
      display: grid;
      grid-template-columns: repeat(auto-fill, minmax(260px, 1fr));
      gap: 14px;
    }}
    .card {{
      background: var(--card);
      border: 1px solid var(--border);
      border-radius: 8px;
      overflow: hidden;
      display: flex;
      flex-direction: column;
    }}
    .card.bad {{ border-color: rgba(218, 54, 51, 0.7); }}
    .img-wrap {{
      aspect-ratio: 16 / 10;
      background: #0a0d12;
      display: flex;
      align-items: center;
      justify-content: center;
      overflow: hidden;
    }}
    .img-wrap img {{
      width: 100%;
      height: 100%;
      object-fit: cover;
      display: block;
    }}
    .placeholder {{
      color: var(--muted);
      font-size: 13px;
    }}
    .body {{
      padding: 10px 12px;
      display: flex;
      flex-direction: column;
      gap: 4px;
    }}
    .row {{
      display: flex;
      justify-content: space-between;
      align-items: center;
      gap: 8px;
    }}
    .icao {{ font-size: 16px; letter-spacing: 0.4px; }}
    .badge {{
      font-size: 11px;
      padding: 2px 6px;
      border-radius: 4px;
      background: #21262d;
      color: var(--muted);
    }}
    .badge.ok {{ background: rgba(46, 160, 67, 0.2); color: #56d364; }}
    .badge.bad {{ background: rgba(218, 54, 51, 0.2); color: #ff7b72; }}
    .name {{ font-size: 13px; color: var(--text); }}
    .meta {{ font-size: 11px; color: var(--muted); }}
    .source {{ font-size: 11px; color: var(--muted); margin-top: 2px; }}
    a {{ color: var(--accent); text-decoration: none; }}
    a:hover {{ text-decoration: underline; }}
  </style>
</head>
<body>
  <header>
    <h1>LUAW Aircraft Photos — Contact Sheet</h1>
    <div class="summary">{present_count} / {total} photos present</div>
  </header>
  <main class="grid">
{chr(10).join(cards_html)}
  </main>
</body>
</html>
"""
    preview_path.write_text(doc, encoding="utf-8")
    return preview_path


def validate_library(out_dir: str | Path, expected_icaos: list[str] | set[str]) -> list[str]:
    """Validate that out_dir contains valid non-empty images for all ICAOs and preview.html."""
    out = Path(out_dir)
    errors: list[str] = []

    if not out.exists():
        return [f"Output directory does not exist: {out}"]

    preview = out / "preview.html"
    if not preview.exists() or preview.stat().st_size == 0:
        errors.append("Missing or empty preview.html")

    for icao in sorted(expected_icaos):
        found: Path | None = None
        for ext in IMAGE_EXTENSIONS:
            candidate = out / f"{icao}{ext}"
            if candidate.exists():
                found = candidate
                break
        if found is None:
            errors.append(f"{icao}: missing image file")
            continue
        data = found.read_bytes()
        if not data:
            errors.append(f"{icao}: empty image file ({found.name})")
        elif not is_valid_image_bytes(data):
            errors.append(f"{icao}: invalid image header ({found.name})")

    return errors


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Build offline LUAW Aircraft Photos library from Wikimedia Commons.")
    parser.add_argument(
        "--source",
        type=Path,
        default=DEFAULT_GAME_EXE,
        required=DEFAULT_GAME_EXE is None,
        help="Path to Line Up and Wait.exe (embedded PCK) or local aircraft_types.json",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=DEFAULT_OUT_DIR,
        help="Destination folder for <ICAO>.jpg, attribution.json, and preview.html",
    )
    parser.add_argument("--force", action="store_true", help="Overwrite existing <ICAO>.jpg files")
    parser.add_argument("--width", type=int, default=800, help="Target thumbnail width in pixels (default: 800)")
    parser.add_argument("--delay", type=float, default=0.5, help="Delay between requests in seconds (default: 0.5)")
    parser.add_argument("--only", type=str, default="", help="Comma-separated ICAO codes to fetch (e.g. A320,EC35,TUG)")
    parser.add_argument("--limit", type=int, default=None, help="Maximum number of types to process")
    parser.add_argument("--preview-only", action="store_true", help="Only regenerate preview.html from existing files")
    parser.add_argument("--validate-only", action="store_true", help="Only validate the output directory")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    aircraft_types = load_aircraft_types(args.source)
    print(f"Loaded {len(aircraft_types)} Aircraft Types from {args.source}")

    if args.validate_only:
        errors = validate_library(args.out_dir, list(aircraft_types.keys()))
        if errors:
            for err in errors:
                print(f"[FAIL] {err}")
            return 1
        print(f"[OK] Library valid: {len(aircraft_types)} images and preview.html present in {args.out_dir}")
        return 0

    attr_path = args.out_dir / "attribution.json"
    if args.preview_only:
        attribution = load_attribution(attr_path)
    else:
        only = {s.strip().upper() for s in args.only.split(",") if s.strip()} if args.only else None
        attribution = sync_library(
            aircraft_types,
            args.out_dir,
            force=args.force,
            target_width=args.width,
            delay=args.delay,
            only=only,
            limit=args.limit,
            progress=print,
        )
        generate_attribution(attr_path, attribution)

    preview_path = generate_preview_html(aircraft_types, args.out_dir, attribution)
    print(f"Wrote contact sheet: {preview_path}")

    errors = validate_library(args.out_dir, list(aircraft_types.keys()))
    if errors:
        print(f"Validation warnings/errors ({len(errors)}):")
        for err in errors[:20]:
            print(f"  - {err}")
        if len(errors) > 20:
            print(f"  ... and {len(errors) - 20} more")
        return 1

    print(f"All {len(aircraft_types)} aircraft photos validated successfully.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
