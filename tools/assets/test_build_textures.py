"""Offline tests for build_textures.py and ktx2.py. The arrays are test inputs, not game assets."""
import struct
import unittest

try:
    import numpy as np
    import build_textures as bt
    import ktx2
except ImportError as error:
    raise unittest.SkipTest(f"needs tools/assets/requirements.txt: {error}")


def decode_bc4(data, size):
    """Straight from the format definition, independent of the encoder."""
    out = np.zeros((size, size))
    for block in range(len(data) // 8):
        a, b = data[block * 8], data[block * 8 + 1]
        bits = int.from_bytes(data[block * 8 + 2:block * 8 + 8], "little")
        if a > b:
            palette = [a, b] + [((7 - i) * a + i * b) / 7 for i in range(1, 7)]
        else:
            palette = [a, b] + [((5 - i) * a + i * b) / 5 for i in range(1, 5)] + [0, 255]
        for pixel in range(16):
            y, x = block // (size // 4) * 4 + pixel // 4, block % (size // 4) * 4 + pixel % 4
            out[y, x] = palette[bits >> (3 * pixel) & 7]
    return out / 255


class EncoderTest(unittest.TestCase):
    def test_bc4_is_close_on_smooth_and_flat_input(self):
        y, x = np.mgrid[0:64, 0:64] / 63
        smooth = (0.5 + 0.4 * np.sin(5 * x) * np.cos(4 * y)).astype(np.float32)
        error = np.abs(decode_bc4(bt.encode_bc4(smooth[..., None]), 64) - smooth)
        self.assertLess(error.max(), 0.02)
        for value in (0.0, 0.5, 1.0):
            flat = np.full((8, 8, 1), value, np.float32)
            self.assertLess(np.abs(decode_bc4(bt.encode_bc4(flat), 8) - value).max(), 0.003)

    def test_bc4_on_noise(self):
        noise = np.random.default_rng(1).random((64, 64)).astype(np.float32)
        error = np.abs(decode_bc4(bt.encode_bc4(noise[..., None]), 64) - noise)
        self.assertLess(error.max(), 0.5 / 7 + 0.01)

    def test_ktx2_layout(self):
        levels = [bytes([i]) * size for i, size in ((1, 64), (2, 16), (3, 16), (4, 16))]
        data = ktx2.encode("bc5", 8, 8, levels)
        self.assertEqual(struct.unpack_from("<9I", data, 12), (141, 1, 8, 8, 0, 0, 1, 4, 0))
        offsets = []
        for i, level in enumerate(levels):
            offset, size, raw = struct.unpack_from("<3Q", data, 80 + 24 * i)
            self.assertEqual((data[offset:offset + size], raw, offset % 16), (level, size, 0))
            offsets.append(offset)
        self.assertEqual(offsets, sorted(offsets, reverse=True))
        with self.assertRaises(ValueError):
            ktx2.encode("bc5", 8, 8, [b"short"])


class MipTest(unittest.TestCase):
    def test_colour_is_averaged_in_linear_light(self):
        checker = np.indices((4, 4)).sum(axis=0) % 2
        color = np.repeat(checker[..., None], 3, 2).astype(np.float32)
        self.assertAlmostEqual(float(bt.albedo_chain(color)[-1][0, 0, 0]), 0.735, places=2)

    def test_hidden_background_does_not_reach_the_leaf(self):
        color = np.ones((16, 16, 3), np.float32)  # white background
        opacity = np.zeros((16, 16, 1), np.float32)
        color[4:12, 5:11] = (0.0, 0.5, 0.0)
        opacity[4:12, 5:11] = 1
        for level in bt.albedo_chain(color, opacity):
            self.assertLess(float(level[..., 0].max()), 0.02)
            self.assertAlmostEqual(float(level[..., 1].max()), 0.5, places=2)

    def test_thin_blades_survive_in_small_mips(self):
        opacity = np.zeros((64, 64, 1), np.float32)
        opacity[:, ::8] = 1  # covers one eighth
        levels = bt.albedo_chain(np.ones((64, 64, 3), np.float32), opacity)
        self.assertGreater(float((levels[2][..., 3] >= bt.ALPHA_TEST).mean()), 0.1)

    def test_normals_stay_unit_length(self):
        rng = np.random.default_rng(2)
        normal = np.dstack([rng.random((16, 16, 2)) * 0.6 + 0.2, np.full((16, 16), 0.8)]).astype(np.float32)
        xy = bt.normal_chain(normal)[2] * 2 - 1
        self.assertLessEqual(float((xy ** 2).sum(axis=2).max()), 1.0)

    def test_height_range_is_recovered_from_normals(self):
        t = np.arange(256) * 2 * np.pi / 256
        x, y = np.meshgrid(t, t)
        tile, metres = 2.0, 0.1
        height = (np.sin(2 * x) * np.cos(y) + 1) / 2
        scale = metres * 2 * np.pi / tile / 2
        right, down = scale * 2 * np.cos(2 * x) * np.cos(y), -scale * np.sin(2 * x) * np.sin(y)
        normal = np.dstack([-right, down, np.ones_like(right)])
        normal /= np.linalg.norm(normal, axis=2, keepdims=True)
        found = bt.height_metres(height[..., None].astype(np.float32), (normal * 0.5 + 0.5).astype(np.float32), tile)
        self.assertAlmostEqual(found, metres, delta=0.003)


if __name__ == "__main__":
    unittest.main()
