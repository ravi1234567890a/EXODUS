"""Offline tests for check_textures.py. The arrays are test inputs, not game assets."""
import unittest

try:
    import numpy as np
    import check_textures as ct
except ImportError as error:
    raise unittest.SkipTest(f"needs numpy and Pillow: {error}")

ASSET = {"id": "bumps", "resolution": "1k", "biome": "desert"}


def bumps():
    """A tileable height field with its matching OpenGL normal map and ARM map."""
    t = np.arange(1024) * 2 * np.pi / 1024
    x, y = np.meshgrid(t, t)
    height = np.sin(3 * x) * np.sin(2 * y)
    slope_x, slope_down = 3 * np.cos(3 * x) * np.sin(2 * y), 2 * np.sin(3 * x) * np.cos(2 * y)
    normal = np.stack([-slope_x, slope_down, np.full_like(height, 4)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    arm = np.zeros((1024, 1024, 3), np.uint8)
    arm[..., :2] = 200
    return {"normal": np.round(normal * 127.5 + 127.5).astype(np.uint8),
            "displacement": np.round((height + 1) * 30000).astype(np.uint16), "arm": arm}


class CheckTest(unittest.TestCase):
    def errors(self, maps):
        return " ".join(ct.check(ASSET, maps)[0])

    def test_good_set_passes(self):
        self.assertEqual(ct.check(ASSET, bumps()), ([], []))

    def test_directx_normals_are_rejected(self):
        maps = bumps()
        maps["normal"][..., 1] = 255 - maps["normal"][..., 1]
        self.assertIn("OpenGL", self.errors(maps))

    def test_swapped_arm_channels_are_rejected(self):
        maps = bumps()
        maps["arm"] = maps["arm"][..., ::-1]
        self.assertIn("metallic", self.errors(maps))

    def test_wrong_size_is_rejected(self):
        maps = {name: image[:512, :512] for name, image in bumps().items()}
        self.assertIn("512x512", self.errors(maps))

    def test_visible_seam_is_rejected(self):
        maps = bumps()
        maps["displacement"] = np.tile(np.arange(1024, dtype=np.uint16) * 60, (1024, 1))
        self.assertIn("does not tile", self.errors(maps))

    def test_8_bit_height_is_noted(self):
        maps = bumps()
        maps["displacement"] = (maps["displacement"] // 256).astype(np.uint8)
        self.assertEqual(ct.check(ASSET, maps), ([], ["8-bit height"]))


if __name__ == "__main__":
    unittest.main()
