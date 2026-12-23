import json
import unittest

import biome_textures
import fetch_textures as ft


class BiomeTexturesTest(unittest.TestCase):
    def test_every_biome_texture_is_in_the_manifest_and_locked(self):
        ids = biome_textures.texture_ids()
        manifest = json.loads((ft.EXTERNAL / "textures.json").read_text(encoding="utf-8"))["assets"]
        lock = json.loads((ft.EXTERNAL / "textures.lock.json").read_text(encoding="utf-8"))
        self.assertTrue(ids)
        self.assertLessEqual(set(ids), {a["id"] for a in manifest})
        self.assertLessEqual(set(ids), set(lock))


if __name__ == "__main__":
    unittest.main()
