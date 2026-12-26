import json
import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

import build_models as bm
import emodel
import fetch_models as fm
import fetch_textures as ft
import mesh
import trees


def grid(cells):
    """A flat square in the XZ plane, facing +Y, with u along +X and v along +Z."""
    steps = np.linspace(0, 1, cells + 1, dtype=np.float32)
    u, v = (a.reshape(-1) for a in np.meshgrid(steps, steps))
    positions = np.stack([u, np.zeros_like(u), v], axis=1)
    corner = np.arange((cells + 1) * cells).reshape(cells, cells + 1)[:, :cells].reshape(-1)
    below = corner + cells + 1
    faces = np.stack([corner, below, corner + 1, corner + 1, below, below + 1], axis=1)
    normals = np.tile(np.array([0, 1, 0], np.float32), (len(u), 1))
    return positions, normals, np.stack([u, v], axis=1), faces.reshape(-1).astype(np.uint32)


def unpack(packed):
    e = np.stack([packed & 0xFFFF, packed >> 16], axis=1).astype(np.uint16).view(np.int16) / 32767
    z = 1 - np.abs(e).sum(1)
    fold = np.maximum(-z, 0)[:, None]
    return mesh.normalized(np.c_[e - np.where(e >= 0, fold, -fold), z])


def write_model(folder, offset):
    """A glTF with one textured grid, and its images."""
    positions, normals, uvs, indices = grid(16)
    blobs = [positions.tobytes(), normals.tobytes(), uvs.tobytes(), indices.tobytes()]
    views, at = [], 0
    for blob in blobs:
        views.append({"buffer": 0, "byteOffset": at, "byteLength": len(blob)})
        at += len(blob)
    accessors = [{"bufferView": i, "componentType": kind, "count": count, "type": shape}
                 for i, (kind, count, shape) in enumerate([
                     (5126, len(positions), "VEC3"), (5126, len(normals), "VEC3"),
                     (5126, len(uvs), "VEC2"), (5125, len(indices), "SCALAR")])]
    (folder / "textures").mkdir(parents=True)
    for name, colour in (("diff", (90, 120, 60)), ("nor", (128, 128, 255)), ("thing_arm", (200, 150, 0))):
        Image.new("RGB", (8, 8), colour).save(folder / "textures" / f"{name}.png")
    (folder / "thing.bin").write_bytes(b"".join(blobs))
    gltf = {
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "thing", "mesh": 0, "translation": offset}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                    "indices": 3, "material": 0}]}],
        "materials": [{"doubleSided": True, "alphaMode": "MASK", "normalTexture": {"index": 1},
                       "pbrMetallicRoughness": {"baseColorTexture": {"index": 0},
                                                "metallicRoughnessTexture": {"index": 2}}}],
        "textures": [{"source": 0}, {"source": 1}, {"source": 2}],
        "images": [{"uri": "textures/diff.png"}, {"uri": "textures/nor.png"}, {"uri": "textures/thing_arm.png"}],
        "buffers": [{"uri": "thing.bin", "byteLength": at}],
        "accessors": accessors,
        "bufferViews": views,
    }
    (folder / "thing.gltf").write_text(json.dumps(gltf), encoding="utf-8")


class MeshTest(unittest.TestCase):
    def test_octahedral_packing_matches_the_engine(self):
        directions = mesh.normalized(np.random.default_rng(3).normal(size=(500, 3)))
        self.assertGreater((unpack(mesh.pack_octahedral(directions)) * directions).sum(1).min(), 0.99999)
        # exo::render::packOctahedral(+X) is x = 32767, y = 0.
        self.assertEqual(int(mesh.pack_octahedral(np.array([[1.0, 0, 0]]))[0]), 32767)

    def test_bitangent_points_towards_falling_v(self):
        positions, normals, uvs, indices = grid(1)
        packed = mesh.tangents(positions, normals, uvs, indices)
        tangent = unpack(packed)
        sign = np.where(packed & 1, -1.0, 1.0)[:, None]
        bitangent = np.cross(normals, tangent) * sign  # as shaders/mesh.frag builds it
        np.testing.assert_allclose(tangent, np.tile([1, 0, 0], (4, 1)), atol=1e-4)
        np.testing.assert_allclose(bitangent, np.tile([0, 0, -1], (4, 1)), atol=1e-4)

    def test_foliage_is_thinned_by_whole_leaves(self):
        leaves = 40
        vertices = np.zeros(leaves * 3, emodel.VERTEX)
        for i in range(leaves):
            vertices["position"][i * 3:i * 3 + 3] = [(i, 0, 0), (i + 0.5, 0, 0), (i, 0.5, 0)]
        indices = np.arange(leaves * 3, dtype=np.uint32)
        moved, fewer, error = mesh.thin(vertices, indices, 4)
        self.assertEqual(len(fewer), 10 * 3)
        side = np.linalg.norm(moved["position"][fewer[1]] - moved["position"][fewer[0]])
        self.assertAlmostEqual(float(side), 1.0, places=5)  # twice the size, a quarter of the leaves
        self.assertGreater(error, 0)

    def test_thinning_keeps_stems_and_bounds_and_the_error_grows(self):
        leaves = 64
        vertices = np.zeros(leaves * 3 + 3, emodel.VERTEX)
        for i in range(leaves):
            y = i / leaves
            vertices["position"][i * 3:i * 3 + 3] = [(0, y, 0), (0.05, y, 0), (0, y + 0.01, 0.05)]
        vertices["position"][-3:] = [(0, 0, 0), (0.01, 0, 0), (0, 1.0, 0)]  # a stem as tall as the plant
        indices = np.arange(len(vertices), dtype=np.uint32)
        low, high = vertices["position"].min(0), vertices["position"].max(0)
        errors = []
        for keep_every in (4, 16, 64):
            moved, fewer, error = mesh.thin(vertices, indices, keep_every)
            errors.append(error)
            points = moved["position"][fewer]
            self.assertTrue((points >= low).all() and (points <= high).all())
            self.assertIn(len(vertices) - 1, fewer)  # the stem's tip
        self.assertEqual(errors, sorted(set(errors)))

    def test_budgeted_levels_replace_foliage_with_cards_inside_the_crown(self):
        random = np.random.default_rng(0)
        positions, normals, uvs, faces = grid(1)
        parts, leaves = [], np.zeros(2000 * 4, emodel.VERTEX)
        for i in range(2000):
            leaves["position"][i * 4:i * 4 + 4] = positions * 0.05 + random.uniform(-1, 1, 3) + (0, 2, 0)
            leaves["uv"][i * 4:i * 4 + 4] = uvs * 0.25
        indices = (np.arange(2000)[:, None] * 4 + faces[None, :]).reshape(-1).astype(np.uint32)
        low, high = leaves["position"].min(0), leaves["position"].max(0)
        chain = trees.levels([(0, leaves, indices)], [True], [1000, 200], [None])
        self.assertEqual(len(chain), 2)
        for (error, vertices, parts), budget in zip(chain, (1000, 200)):
            self.assertLessEqual(len(parts[0][1]) // 3, budget)
            self.assertGreater(len(parts[0][1]) // 3, budget // 2)
            points = vertices["position"][parts[0][1]]
            self.assertTrue((points >= low - 1e-6).all() and (points <= high + 1e-6).all())
        self.assertEqual(chain[0][0], 0)
        self.assertGreater(chain[1][0], 0)


class BuildTest(unittest.TestCase):
    def test_model_is_recentred_and_gets_levels_and_materials(self):
        with tempfile.TemporaryDirectory() as temporary:
            source, out = Path(temporary) / "source", Path(temporary) / "out"
            write_model(source, offset=[7, 0, 3])
            bm.build({"id": "thing", "intended_use": "test"}, source, out)
            materials, variants = emodel.decode((out / "models" / "thing.emodel").read_bytes())
            self.assertEqual(materials, ["model_thing"])
            low, high = variants[0]["bounds"]
            np.testing.assert_allclose(low, [-0.5, 0, -0.5])
            np.testing.assert_allclose(high, [0.5, 0, 0.5])
            counts = [len(lod["indices"]) // 3 for lod in variants[0]["lods"]]
            self.assertEqual(counts[0], 512)
            self.assertGreater(len(counts), 1)
            self.assertEqual(counts, sorted(counts, reverse=True))
            text = (out / "materials" / "model_thing.material").read_text(encoding="utf-8")
            self.assertIn("alpha_cutoff = 0.5", text)
            self.assertIn("orm = textures/models/model_thing/orm.ktx2", text)
            self.assertTrue((out / "textures" / "models" / "model_thing" / "albedo.ktx2").is_file())


class FetchTest(unittest.TestCase):
    def test_names_from_the_source_cannot_leave_the_folder(self):
        for name in ("../x", "/etc/passwd", "a/../../x", "c:\\x", "a\\..\\x"):
            with self.assertRaises(ft.FetchError):
                fm.safe_path(name)
        self.assertEqual(fm.safe_path("textures/a_2k.jpg"), "textures/a_2k.jpg")

    def test_license_table_is_up_to_date(self):
        assets = json.loads((ft.EXTERNAL / "models.json").read_text(encoding="utf-8"))["assets"]
        text = ft.LICENSES.read_text(encoding="utf-8")
        self.assertEqual(fm.with_license_table(text, assets), text)

    def test_every_model_is_locked(self):
        assets = json.loads((ft.EXTERNAL / "models.json").read_text(encoding="utf-8"))["assets"]
        lock = json.loads((ft.EXTERNAL / "models.lock.json").read_text(encoding="utf-8"))
        self.assertEqual({a["id"] for a in assets}, set(lock))


if __name__ == "__main__":
    unittest.main()
