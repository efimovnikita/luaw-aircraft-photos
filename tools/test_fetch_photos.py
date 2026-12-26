import json
import os
import tempfile
import unittest
from pathlib import Path

from tools import fetch_photos

GAME_EXE_ENV = os.environ.get("LUAW_GAME_EXE", "").strip()
GAME_EXE = Path(GAME_EXE_ENV) if GAME_EXE_ENV else None
MINIMAL_JPEG = b"\xff\xd8\xff\xe0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00\xff\xd9"


class TestExtractAircraftTypes(unittest.TestCase):
    def test_load_from_local_json_strips_metadata_keys(self):
        sample = {
            "_comment": "ignored",
            "A320": {"name": "Airbus A320", "shape": "narrowbody", "engines": "jet"},
            "EC35": {"name": "Airbus H135", "shape": "helicopter", "engines": "turboshaft"},
            "TUG": {"name": "Tug", "shape": "tug", "engines": ""},
        }
        with tempfile.TemporaryDirectory() as tmp:
            json_path = Path(tmp) / "aircraft_types.json"
            json_path.write_text(json.dumps(sample), encoding="utf-8")

            types = fetch_photos.load_aircraft_types(json_path)

        self.assertEqual(set(types.keys()), {"A320", "EC35", "TUG"})
        self.assertEqual(types["A320"]["name"], "Airbus A320")

    @unittest.skipUnless(
        GAME_EXE is not None and GAME_EXE.is_file(),
        "Set LUAW_GAME_EXE to Line Up and Wait.exe to run live PCK extraction test",
    )
    def test_extract_68_types_from_embedded_pck(self):
        assert GAME_EXE is not None
        types = fetch_photos.extract_aircraft_types_from_pck(GAME_EXE)

        self.assertEqual(len(types), 68)
        self.assertNotIn("_comment", types)
        for required in ("A320", "C172", "EC35", "R44", "B407", "TUG"):
            self.assertIn(required, types)
            self.assertIn("name", types[required])


class TestCandidateFiltering(unittest.TestCase):
    def test_build_search_queries_handles_tug_and_aircraft(self):
        tug_queries = fetch_photos.build_search_queries("TUG", {"name": "Tug", "shape": "tug"})
        self.assertTrue(any("pushback" in q.lower() for q in tug_queries))

        a320_queries = fetch_photos.build_search_queries(
            "A320", {"name": "Airbus A320", "shape": "narrowbody"}
        )
        self.assertTrue(any("Airbus A320" in q for q in a320_queries))

        heli_queries = fetch_photos.build_search_queries(
            "EC35", {"name": "Airbus H135", "shape": "helicopter"}
        )
        self.assertTrue(any("Airbus H135" in q for q in heli_queries))

    def test_filter_and_rank_prefers_landscape_photo_and_rejects_svg_or_diagrams(self):
        mock_pages = {
            "1": {
                "title": "File:Airbus A320 3-view line drawing.svg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/a320_drawing.svg",
                        "thumburl": "https://upload.wikimedia.org/800px-a320_drawing.svg.png",
                        "mime": "image/svg+xml",
                        "width": 1600,
                        "height": 1000,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:A320.svg",
                        "extmetadata": {"LicenseShortName": {"value": "CC BY-SA 4.0"}},
                    }
                ],
            },
            "2": {
                "title": "File:Airbus A320 schematic diagram.jpg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/a320_diagram.jpg",
                        "mime": "image/jpeg",
                        "width": 1200,
                        "height": 800,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:A320_diagram.jpg",
                        "extmetadata": {"LicenseShortName": {"value": "CC0"}},
                    }
                ],
            },
            "3": {
                "title": "File:Airbus A320 portrait.jpg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/a320_portrait.jpg",
                        "mime": "image/jpeg",
                        "width": 600,
                        "height": 900,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:A320_portrait.jpg",
                        "extmetadata": {"LicenseShortName": {"value": "CC BY 2.0"}},
                    }
                ],
            },
            "4": {
                "title": "File:Airbus A320 tiny.jpg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/a320_tiny.jpg",
                        "mime": "image/jpeg",
                        "width": 200,
                        "height": 150,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:A320_tiny.jpg",
                        "extmetadata": {"LicenseShortName": {"value": "CC BY 2.0"}},
                    }
                ],
            },
            "5": {
                "title": "File:Lufthansa Airbus A320-214 D-AIZR.jpg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/full/a320_photo.jpg",
                        "thumburl": "https://upload.wikimedia.org/thumb/800px-a320_photo.jpg",
                        "thumbwidth": 800,
                        "thumbheight": 533,
                        "mime": "image/jpeg",
                        "width": 2400,
                        "height": 1600,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:Lufthansa_A320.jpg",
                        "extmetadata": {
                            "LicenseShortName": {"value": "CC BY-SA 4.0"},
                            "Artist": {"value": "Photographer"},
                        },
                    }
                ],
            },
        }

        ranked = fetch_photos.filter_and_rank_candidates(mock_pages, target_width=800)

        self.assertEqual(len(ranked), 1)
        best = ranked[0]
        self.assertEqual(best["title"], "File:Lufthansa Airbus A320-214 D-AIZR.jpg")
        self.assertEqual(best["download_url"], "https://upload.wikimedia.org/thumb/800px-a320_photo.jpg")
        self.assertEqual(best["source_url"], "https://commons.wikimedia.org/wiki/File:Lufthansa_A320.jpg")
        self.assertEqual(best["license"], "CC BY-SA 4.0")

    def test_does_not_reject_real_photo_with_benign_description_words(self):
        mock_pages = {
            "1": {
                "title": "File:Airbus A321-200 D-AIRK.jpg",
                "imageinfo": [
                    {
                        "url": "https://upload.wikimedia.org/full/a321.jpg",
                        "thumburl": "https://upload.wikimedia.org/thumb/800px-a321.jpg",
                        "mime": "image/jpeg",
                        "width": 1600,
                        "height": 1067,
                        "descriptionurl": "https://commons.wikimedia.org/wiki/File:A321.jpg",
                        "extmetadata": {
                            "LicenseShortName": {"value": "CC BY-SA 4.0"},
                            "ImageDescription": {
                                "value": "Side profile of the German flag carrier Airbus A321 with cabin windows visible"
                            },
                        },
                    }
                ],
            }
        }
        ranked = fetch_photos.filter_and_rank_candidates(mock_pages, target_width=800)
        self.assertEqual(len(ranked), 1)

    def test_fetch_wikimedia_candidates_raises_on_mediawiki_json_error(self):
        def fake_http_get(_url):
            return json.dumps(
                {"error": {"code": "ratelimited", "info": "Too many requests"}}
            ).encode("utf-8")

        with self.assertRaises(RuntimeError) as ctx:
            fetch_photos.fetch_wikimedia_candidates("Airbus A321", http_get=fake_http_get)
        self.assertIn("ratelimited", str(ctx.exception))

    def test_find_best_candidate_falls_back_to_wikipedia_pageimages(self):
        calls = []

        def fake_http_get(url):
            calls.append(url)
            if "commons.wikimedia.org" in url:
                return json.dumps({"query": {"pages": {}}}).encode("utf-8")
            if "en.wikipedia.org" in url:
                return json.dumps(
                    {
                        "query": {
                            "pages": {
                                "123": {
                                    "title": "Boeing 737 Next Generation",
                                    "pageimage": "B737-800.jpg",
                                    "thumbnail": {
                                        "source": "https://upload.wikimedia.org/wikipedia/commons/thumb/800px-B737-800.jpg",
                                        "width": 800,
                                        "height": 533,
                                    },
                                }
                            }
                        }
                    }
                ).encode("utf-8")
            return b"{}"

        best = fetch_photos.find_best_candidate(
            "B738", {"name": "Boeing 737-800", "shape": "narrowbody"}, http_get=fake_http_get
        )
        self.assertIsNotNone(best)
        self.assertIn("B737-800.jpg", best["download_url"])
        self.assertTrue(any("en.wikipedia.org" in u for u in calls))


class TestDownloadAndSkipExisting(unittest.TestCase):
    def test_does_not_overwrite_existing_file_without_force(self):
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            existing = out_dir / "A320.jpg"
            existing.write_bytes(b"EXISTING_IMAGE_DATA")

            called = []

            def fake_fetcher(icao, info, target_width=800):
                called.append(icao)
                return {
                    "download_url": "https://example.com/a320.jpg",
                    "source_url": "https://commons.wikimedia.org/wiki/File:A320.jpg",
                    "license": "CC BY 4.0",
                    "title": "File:A320.jpg",
                }

            def fake_downloader(url, dest_path):
                Path(dest_path).write_bytes(MINIMAL_JPEG)

            types = {"A320": {"name": "Airbus A320", "shape": "narrowbody"}}
            attr = fetch_photos.sync_library(
                types,
                out_dir,
                force=False,
                delay=0.0,
                candidate_finder=fake_fetcher,
                downloader=fake_downloader,
            )

            self.assertEqual(existing.read_bytes(), b"EXISTING_IMAGE_DATA")
            self.assertEqual(called, [])
            self.assertEqual(attr["A320"]["status"], "skipped_existing")

            attr_forced = fetch_photos.sync_library(
                types,
                out_dir,
                force=True,
                delay=0.0,
                candidate_finder=fake_fetcher,
                downloader=fake_downloader,
            )

            self.assertEqual(existing.read_bytes(), MINIMAL_JPEG)
            self.assertEqual(called, ["A320"])
            self.assertEqual(attr_forced["A320"]["status"], "downloaded")


class TestArtifactsAndValidation(unittest.TestCase):
    def test_generate_preview_html_and_attribution_and_validate_library(self):
        types = {
            "A320": {"name": "Airbus A320", "shape": "narrowbody"},
            "EC35": {"name": "Airbus H135", "shape": "helicopter"},
        }
        attribution = {
            "A320": {
                "file": "A320.jpg",
                "status": "downloaded",
                "source_url": "https://commons.wikimedia.org/wiki/File:A320.jpg",
                "license": "CC BY-SA 4.0",
            },
            "EC35": {
                "file": "EC35.jpg",
                "status": "missing",
                "source_url": "",
                "license": "",
            },
        }
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp)
            (out_dir / "A320.jpg").write_bytes(MINIMAL_JPEG)

            fetch_photos.generate_attribution(out_dir / "attribution.json", attribution)
            fetch_photos.generate_preview_html(types, out_dir, attribution)

            # attribution.json valid
            loaded_attr = json.loads((out_dir / "attribution.json").read_text(encoding="utf-8"))
            self.assertEqual(loaded_attr["A320"]["license"], "CC BY-SA 4.0")

            # preview.html contains both cards
            preview = (out_dir / "preview.html").read_text(encoding="utf-8")
            self.assertIn("A320", preview)
            self.assertIn("Airbus A320", preview)
            self.assertIn("EC35", preview)
            self.assertIn("Airbus H135", preview)
            self.assertIn('src="A320.jpg"', preview)

            # Validation catches missing EC35
            errors = fetch_photos.validate_library(out_dir, list(types.keys()))
            self.assertTrue(any("EC35" in err for err in errors))

            # Adding an invalid/corrupt EC35.jpg is still caught
            (out_dir / "EC35.jpg").write_bytes(b"NOT AN IMAGE")
            errors = fetch_photos.validate_library(out_dir, list(types.keys()))
            self.assertTrue(any("EC35" in err for err in errors))

            # Replacing with valid JPEG passes
            (out_dir / "EC35.jpg").write_bytes(MINIMAL_JPEG)
            errors = fetch_photos.validate_library(out_dir, list(types.keys()))
            self.assertEqual(errors, [])


if __name__ == "__main__":
    unittest.main()
