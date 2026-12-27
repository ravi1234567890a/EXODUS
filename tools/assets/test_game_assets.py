import json
import unittest

import fetch_textures as ft
import game_assets


def manifest_and_lock(name):
    manifest = json.loads((ft.EXTERNAL / f"{name}.json").read_text(encoding="utf-8"))["assets"]
    lock = json.loads((ft.EXTERNAL / f"{name}.lock.json").read_text(encoding="utf-8"))
    return {a["id"] for a in manifest}, set(lock)


class GameAssetsTest(unittest.TestCase):
    def test_every_texture_and_model_the_game_loads_is_in_its_manifest_and_locked(self):
        for name, ids in (("textures", game_assets.texture_ids()), ("models", game_assets.model_ids())):
            manifest, lock = manifest_and_lock(name)
            self.assertTrue(ids)
            self.assertLessEqual(set(ids), manifest)
            self.assertLessEqual(set(ids), lock)


if __name__ == "__main__":
    unittest.main()
