#!/usr/bin/env python3
"""Build the grazing animals from assets/creatures into the files the game loads.

    python tools/assets/build_creatures.py

The source is the CC0 doe and stag converted by convert_creatures.py. For each this writes
assets/models/animal_<name>.emodel, with one variant per pose in the order game/creature_view.cpp expects
(stand, 6 walking, 6 running, 4 eating, 2 looking), and its materials and textures.
"""
import sys
from pathlib import Path

import numpy as np

import build_textures as bt
import emodel
import ktx2
import mesh

SOURCE = bt.ASSETS / "creatures"
NAMES = ("doe", "stag")
WALK_SHARE = 0.35  # the source has no walk: a step is this much of the way from standing to running
EYE = (0.015, 0.01, 0.008)


def poses(data):
    """(name, position, normal) in the order of the model's variants."""
    stand = data["position_stand"], data["normal_stand"].astype(np.float32)
    yield ("stand", *stand)
    for i in range(6):
        position, normal = data[f"position_run{i}"], data[f"normal_run{i}"].astype(np.float32)
        yield (f"walk{i}", stand[0] + WALK_SHARE * (position - stand[0]),
               mesh.normalized(stand[1] + WALK_SHARE * (normal - stand[1])))
    for name in [f"run{i}" for i in range(6)] + [f"eat{i}" for i in range(4)] + [f"look{i}" for i in range(2)]:
        yield name, data[f"position_{name}"], data[f"normal_{name}"].astype(np.float32)


def part(positions, normals, uvs):
    count = len(positions) * 3
    vertices = np.zeros(count, emodel.VERTEX)
    positions, uvs = positions.reshape(-1, 3), uvs.reshape(-1, 2)
    normals = mesh.normalized(normals.reshape(-1, 3))
    # Blender's images have v upwards, the game's downwards.
    uvs = np.stack([uvs[:, 0], 1 - uvs[:, 1]], axis=1).astype(np.float32)
    indices = np.arange(count, dtype=np.uint32)
    vertices["position"], vertices["uv"], vertices["color"] = positions, uvs, 0xFFFFFFFF
    vertices["normal"] = mesh.pack_octahedral(normals)
    vertices["tangent"] = mesh.tangents(positions.astype(np.float32), normals, uvs, indices)
    return mesh.weld(vertices, indices)


def write_material(name, material, assets_dir):
    full = f"model_animal_{name}_{material}"
    text = "# Written by tools/assets/build_creatures.py. Source and license: ASSET_LICENSES.md\n[material]\n"
    textures = {}
    color = SOURCE / f"{name}_{material}_color.png"
    normal = SOURCE / f"{name}_{material}_normal.png"
    text += "roughness = 0.9\n" if color.is_file() else f"base_color = {EYE[0]} {EYE[1]} {EYE[2]}\nroughness = 0.25\n"
    if color.is_file():
        textures["base_color"] = ("albedo", "bc7_srgb", bt.encode_bc7, bt.albedo_chain(bt.read(color)[..., :3], None))
    if normal.is_file():
        textures["normal"] = ("normal", "bc5", bt.encode_bc5, bt.normal_chain(bt.read(normal)[..., :3]))
    if textures:
        text += "[textures]\n"
        folder = assets_dir / "textures" / "models" / full
        folder.mkdir(parents=True, exist_ok=True)
        for key, (file, format, encoder, chain) in textures.items():
            rows, columns = chain[0].shape[:2]
            (folder / f"{file}.ktx2").write_bytes(
                ktx2.encode(format, columns, rows, [encoder(level) for level in chain], "EXODUS build_creatures.py"))
            text += f"{key} = textures/models/{full}/{file}.ktx2\n"
    path = assets_dir / "materials" / f"{full}.material"
    path.write_text(text, encoding="utf-8", newline="\n")
    return full


def build(name, assets_dir):
    data = np.load(SOURCE / f"{name}.npz")
    materials = [str(m).lower() for m in data["materials"]]
    names = [write_material(name, m, assets_dir) for m in materials]
    variants = []
    for pose, positions, normals in poses(data):
        offsets, every, submeshes = 0, [], []
        for slot in range(len(materials)):
            chosen = data["material"] == slot
            if chosen.any():
                vertices, indices = part(positions[chosen], normals[chosen], data["uv"][chosen])
                every.append(vertices)
                submeshes.append((slot, indices + np.uint32(offsets)))
                offsets += len(vertices)
        packed, indices, ranges = mesh.compact(np.concatenate(every), submeshes)
        points = packed["position"]
        variants.append({"name": pose, "bounds": (points.min(axis=0), points.max(axis=0)),
                         "lods": [{"error": 0.0, "vertices": packed, "indices": indices, "submeshes": ranges}]})
    target = assets_dir / "models" / f"animal_{name}.emodel"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(emodel.encode(names, variants))
    print(f"animal_{name}: built", flush=True)


def main(argv=None, assets_dir=bt.ASSETS):
    for name in NAMES:
        build(name, assets_dir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
