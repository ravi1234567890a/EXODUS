import json
import unittest

import numpy as np

import fetch_textures as ft
import sounds


class SoundsTest(unittest.TestCase):
    def test_every_sound_is_cc0_locked_and_in_the_license_table(self):
        assets = sounds.manifest()
        lock = json.loads((ft.EXTERNAL / "sounds.lock.json").read_text(encoding="utf-8"))
        self.assertEqual({a["id"] for a in assets}, set(lock))
        self.assertEqual({a["license"] for a in assets}, {"CC0-1.0"})
        text = ft.LICENSES.read_text(encoding="utf-8")
        self.assertEqual(sounds.with_license_table(text, assets), text)

    def test_a_loop_joins_up_and_has_the_asked_loudness(self):
        data = np.random.default_rng(0).normal(0, 0.05, (96000 * 4, 2))
        out = sounds.process(data, 96000, {"id": "x", "start": 1, "duration": 2, "loop": True, "level": 0.1})
        self.assertEqual(len(out), 48000 * 2)
        self.assertAlmostEqual(float(np.sqrt(np.mean(out ** 2))), 0.1, places=3)

    def test_a_short_sound_fades_in_and_out_and_has_the_asked_peak(self):
        out = sounds.process(np.ones((4410, 1)) * np.sin(np.arange(4410))[:, None], 44100,
                             {"id": "x", "start": 0, "duration": 0, "loop": False, "level": 0.5})
        self.assertEqual((float(out[0]), float(out[-1])), (0.0, 0.0))
        self.assertAlmostEqual(float(np.abs(out).max()), 0.5, places=3)


if __name__ == "__main__":
    unittest.main()
