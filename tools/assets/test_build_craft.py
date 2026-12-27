import tempfile
import re
import unittest
from pathlib import Path

import numpy as np

import build_craft as bc
import emodel
import shapes as sh


def built():
    with tempfile.TemporaryDirectory() as temporary:
        bc.build(Path(temporary))
        files = {p.stem: emodel.decode(p.read_bytes()) for p in (Path(temporary) / "models").glob("*.emodel")}
        anchors = (Path(temporary) / "models_anchors.ini").read_text(encoding="utf-8")
        boxes = {p.stem: read_boxes(p) for p in (Path(temporary) / "collision").glob("*.ini")}
        return files, anchors, boxes


def read_boxes(path):
    rows = [line.split("=")[1].split() for line in path.read_text(encoding="utf-8").splitlines()
            if line.startswith("box")]
    return np.array(rows, float)


def inside(box, points):
    centre, half, (x, y, z, w) = box[:3], box[3:6], box[6:]
    axes = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    return (np.abs((points - centre) @ axes) <= half - 1e-3).all(1)


class ShapeTest(unittest.TestCase):
    def test_solids_face_outwards_and_are_closed(self):
        for part in (sh.box("m", (3, 4, 5), (1, 2, 3), 0.1), sh.cylinder("m", (0, 0, 0), (1, 2, 3), 0.5),
                     sh.revolve("m", [(0, 1), (0, 2), (1, 2), (1, 1)], (0, 0, 0), (0, 1, 0))):
            self.assertGreater(sh.signed_volume(part.faces - part.faces.reshape(-1, 3).mean(0)), 0)
            edges = {}
            for face in np.round(part.faces, 5):
                for a, b in zip(face, np.roll(face, -1, 0)):
                    edges[(tuple(a), tuple(b))] = edges.get((tuple(a), tuple(b)), 0) + 1
            for (a, b), count in edges.items():
                self.assertEqual(edges.get((b, a)), count)


class CraftTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files, cls.anchors, cls.boxes = built()

    def test_every_material_exists_and_has_levels(self):
        materials = Path(__file__).resolve().parents[2] / "assets" / "materials"
        for name, (used, variants) in self.files.items():
            for material in used:
                self.assertTrue((materials / f"{material}.material").is_file(), material)
            for variant in variants:
                self.assertGreater(len(variant["lods"]), 1, name)

    def test_ship_fits_the_flight_model(self):
        _, variants = self.files["ship"]
        parts = {v["name"]: v for v in variants}
        self.assertEqual(set(parts), {"hull", "gear"})
        self.assertAlmostEqual(float(parts["gear"]["bounds"][0][1]), -2.2, places=2)  # Ship::kGearHeight
        low, high = parts["hull"]["bounds"]
        np.testing.assert_allclose([low[0], high[0]], [-5.55, 5.55], atol=0.1)
        np.testing.assert_allclose([low[2], high[2]], [-7.0, 6.5], atol=0.2)
        self.assertGreater(float(low[1]), -1.4)  # nothing of the hull reaches below the belly contact points

    def test_the_way_into_each_wreck_is_clear(self):
        """Nothing stands in a 2.4 m wide, 2 m high walk from the entrance to the thing to use."""
        for name, console_z in (("wreck_bow", -13.0), ("wreck_habitat", -11.0), ("wreck_core", -9.2)):
            _, variants = self.files[name]
            lod = variants[0]["lods"][0]
            corners = lod["vertices"]["position"][lod["indices"]].reshape(-1, 3, 3)
            # Sample points over every triangle, close enough that nothing thin slips between them.
            steps = np.linspace(0, 1, 40)
            weights = np.array([(a, b, 1 - a - b) for a in steps for b in steps if a + b <= 1.0001])
            low = np.array((-1.2, bc.FLOOR + 0.3, console_z + 1.0))
            high = np.array((1.2, bc.FLOOR + 2.3, 20.0))
            near = corners[((corners.max(1) >= low) & (corners.min(1) <= high)).all(1)]
            points = np.einsum("sk,tkx->tsx", weights, near).reshape(-1, 3)
            inside = ((points > low) & (points < high)).all(1)
            self.assertFalse(inside.any(), f"{name}: {points[inside][:3]}")

    def test_collision_boxes_cover_the_walls_but_not_the_way_in(self):
        for name, console_z in (("wreck_bow", -13.0), ("wreck_habitat", -11.0), ("wreck_core", -9.2)):
            z = np.arange(console_z + 1.0, 17.0, 0.25)
            x, y = np.meshgrid(np.linspace(-1.2, 1.2, 9), np.linspace(bc.FLOOR + 0.3, bc.FLOOR + 2.0, 8))
            walk = np.array([(a, b, c) for c in z for a, b in zip(x.ravel(), y.ravel())])
            floor = np.array([(0.0, bc.FLOOR - 0.1, c + 0.01) for c in z if c < 13.0])
            hit = np.zeros(len(walk), bool)
            under = np.zeros(len(floor), bool)
            for box in self.boxes[name]:
                hit |= inside(box, walk)
                under |= inside(box, floor)
            self.assertFalse(hit.any(), f"{name}: {walk[hit][:3]}")
            self.assertTrue(under.all(), f"{name}: no floor at {floor[~under][:3]}")

    def test_a_ship_fits_in_the_berth(self):
        """Nothing of the station is inside the box a berthed ship takes up."""
        _, variants = self.files["station"]
        lod = variants[0]["lods"][0]
        corners = lod["vertices"]["position"][lod["indices"]].reshape(-1, 3, 3)
        steps = np.linspace(0, 1, 40)
        weights = np.array([(a, b, 1 - a - b) for a in steps for b in steps if a + b <= 1.0001])
        low = np.add(bc.BERTH, (-5.6, -2.2, -7.0))
        high = np.add(bc.BERTH, (5.6, 2.8, 6.5))
        near = corners[((corners.max(1) >= low) & (corners.min(1) <= high)).all(1)]
        points = np.einsum("sk,tkx->tsx", weights, near).reshape(-1, 3)
        self.assertFalse(((points > low) & (points < high)).all(1).any())
        # From any side at the berth's height the way in is open: all of the station is above the ship.
        self.assertGreater(float(lod["vertices"]["position"][:, 1].min()), bc.BERTH[1] + 3.0)

    def test_the_station_is_solid_but_its_ring_is_open(self):
        def hit(point):
            return any(inside(box, np.array([point], float))[0] for box in self.boxes["station"])
        self.assertTrue(hit((0, 0, 0)))  # the hub
        self.assertTrue(hit((54, 0, 0)))  # the ring
        self.assertFalse(hit((30, 0, 0)))  # between hub and ring, off the spokes
        self.assertFalse(hit(bc.BERTH))

    def test_anchors_name_the_things_to_use(self):
        for name in ("bow_manifest", "habitat_recorder", "core_engine"):
            self.assertIn(f"{name} = 0 ", self.anchors)

    def test_the_committed_anchors_are_current(self):
        committed = Path(__file__).resolve().parents[2] / "assets" / "models_anchors.ini"
        self.assertEqual(committed.read_text(encoding="utf-8"), self.anchors)


class Props(unittest.TestCase):
    def test_every_mineral_has_a_deposit_shape(self):
        text = (bc.bt.ASSETS.parent / "game" / "data" / "discoveries.ini").read_text(encoding="utf-8")
        minerals = {name for name, body in re.findall(r"^\[scannable\.(\w+)\]([^\[]*)", text, re.M)
                    if re.search(r"^kind = mineral", body, re.M)}
        self.assertEqual(set(bc.deposits()), minerals)


if __name__ == "__main__":
    unittest.main()
