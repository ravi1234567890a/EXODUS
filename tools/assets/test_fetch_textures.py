"""Offline tests: python -m unittest discover -s tools/assets

The payloads are short byte strings standing in for files, not images.
"""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

import fetch_textures as ft

ROCK = {"id": "rock", "source": "polyhaven", "resolution": "2k", "maps": ["color", "normal"]}
LEAF = {"id": "Leaf1", "source": "ambientcg", "resolution": "2k", "maps": ["color", "opacity"]}


def leaf_zip(members):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as bundle:
        for name, data in members.items():
            bundle.writestr(name, data)
    return buffer.getvalue()


class FetchTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.external = Path(temporary.name)
        self.web = {}
        self.requests = []
        patch = mock.patch.object(ft, "open_url", self.fake_open)
        patch.start()
        self.addCleanup(patch.stop)
        self.serve_rock(b"color", b"normal")
        self.serve_leaf(leaf_zip({"Leaf1_2K-PNG_Color.png": b"c", "Leaf1_2K-PNG_Opacity.png": b"o",
                                  "../evil.png": b"x", "Leaf1.usdc": b"u"}))
        (self.external / "textures.json").write_text(json.dumps({"assets": [ROCK, LEAF]}))

    def fake_open(self, url):
        self.requests.append(url)
        return io.BytesIO(self.web[url])

    def serve_rock(self, color, normal):
        def entry(url, data):
            self.web[url] = data
            return {"url": url, "size": len(data), "md5": hashlib.md5(data).hexdigest()}
        self.web[ft.POLYHAVEN_FILES.format(id="rock")] = json.dumps({
            "Diffuse": {"2k": {"jpg": entry("d", color)}},
            "nor_gl": {"2k": {"png": entry("n", normal)}}}).encode()

    def serve_leaf(self, data):
        self.web["z"] = data
        self.web[ft.AMBIENTCG_ASSETS.format(id="Leaf1")] = json.dumps({"assets": [{
            "id": "Leaf1", "downloads": [
                {"attributes": "2K-PNG", "extension": "zip", "url": "z", "size": len(data)}]}]}).encode()

    def run_main(self, *args):
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(out):
            code = ft.main(list(args), self.external)
        return code, out.getvalue()

    def test_download_then_verify_and_rerun_offline(self):
        self.assertEqual(self.run_main()[0], 0)
        files = sorted(p.relative_to(self.external).as_posix()
                       for p in self.external.rglob("*") if p.is_file())
        self.assertEqual(files, ["source/Leaf1/Leaf1_color.png", "source/Leaf1/Leaf1_opacity.png",
                                 "source/rock/rock_color.jpg", "source/rock/rock_normal.png",
                                 "textures.json", "textures.lock.json"])
        self.requests.clear()
        self.assertEqual(self.run_main("--verify")[0], 0)
        self.assertEqual(self.run_main()[0], 0)
        self.assertEqual(self.requests, [])

    def test_damaged_file_is_detected_and_repaired(self):
        self.run_main()
        path = self.external / "source/rock/rock_color.jpg"
        path.write_bytes(b"broken")
        self.assertEqual(self.run_main("--verify")[0], 1)
        self.assertEqual(self.run_main()[0], 0)
        self.assertEqual(path.read_bytes(), b"color")

    def test_wrong_md5_is_rejected(self):
        self.web["d"] = b"c0lor"
        code, output = self.run_main("rock")
        self.assertEqual(code, 1)
        self.assertIn("MD5", output)
        self.assertFalse((self.external / "source/rock/rock_color.jpg").exists())

    def test_changed_upstream_file_fails_against_lock(self):
        self.run_main()
        lock = (self.external / "textures.lock.json").read_text()
        (self.external / "source/rock/rock_color.jpg").unlink()
        self.serve_rock(b"new color", b"normal")
        code, output = self.run_main("rock")
        self.assertEqual(code, 1)
        self.assertIn("different files", output)
        self.assertEqual((self.external / "textures.lock.json").read_text(), lock)

    def test_missing_map_in_zip_fails(self):
        self.serve_leaf(leaf_zip({"Leaf1_2K-PNG_Color.png": b"c"}))
        code, output = self.run_main("Leaf1")
        self.assertEqual(code, 1)
        self.assertIn("Opacity", output)

    def test_removed_asset_leaves_the_lock(self):
        self.run_main()
        (self.external / "textures.json").write_text(json.dumps({"assets": [LEAF]}))
        self.run_main()
        lock = json.loads((self.external / "textures.lock.json").read_text())
        self.assertEqual(list(lock), ["Leaf1"])

    def test_dry_run_writes_nothing(self):
        self.assertEqual(self.run_main("--dry-run")[0], 0)
        self.assertEqual([p.name for p in self.external.iterdir()], ["textures.json"])


class ManifestTest(unittest.TestCase):
    def setUp(self):
        self.assets = json.loads((ft.EXTERNAL / "textures.json").read_text(encoding="utf-8"))["assets"]

    def test_entries_are_complete(self):
        ids = [a["id"] for a in self.assets]
        self.assertEqual(len(ids), len(set(ids)))
        for asset in self.assets:
            with self.subTest(asset["id"]):
                self.assertEqual(asset["license"], "CC0-1.0")
                self.assertTrue(asset["authors"] and asset["use"] and asset["page"])
                known = ft.POLYHAVEN_MAPS if asset["source"] == "polyhaven" else ft.AMBIENTCG_MAPS
                self.assertLessEqual(set(asset["maps"]), set(known))
                self.assertNotIn("procedural", asset.get("technique", ""))

    def test_inspected_sets_are_locked(self):
        lock = json.loads((ft.EXTERNAL / "textures.lock.json").read_text(encoding="utf-8"))
        self.assertLessEqual({a["id"] for a in self.assets if a["inspected"]}, set(lock))

    def test_license_table_is_current(self):
        text = ft.LICENSES.read_text(encoding="utf-8")
        self.assertEqual(text, ft.with_license_table(text, self.assets))


if __name__ == "__main__":
    unittest.main()
