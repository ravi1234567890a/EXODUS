#!/usr/bin/env python3
"""Turn the rigged CC0 deer (.blend files from OpenGameArt) into the posed meshes kept in assets/creatures.

Run by hand, once, when a source changes; it needs Blender as a Python module, which the build does not:

    pip install bpy==4.2.0 numpy            # Python 3.11
    python tools/assets/convert_creatures.py stag=deer1.blend doe=doe.blend

For each animal it writes assets/creatures/<name>.npz (every pose as triangles) and the source's own textures as PNG.
build_creatures.py turns those into what the game loads. Sources and licences: ASSET_LICENSES.md.
"""
import sys
from pathlib import Path

import bpy
import numpy as np

OUT = Path(__file__).resolve().parents[2] / "assets" / "creatures"
MESHES = ("Body", "Head", "Eyes", "Horns")
# Source material to (colour image, normal image); None where the source has none.
TEXTURES = {
    "stag": {"Body": ("body", "deer-body-normal.png"), "Head": ("head", "deer-head-normal.png"),
             "Antlers": ("deer-antlers.png", "deer-antlers-normal.png"), "Eye": (None, None)},
    "doe": {"body": ("doe-body", None), "head": ("doe-head", None), "Eye": (None, None)},
}
# Poses: name to (action, frame).
POSES = [("stand", "Stand", 0)] + [(f"run{i}", "Run", i * 13 / 6) for i in range(6)] \
    + [(f"eat{i}", "Eat.001", frame) for i, frame in enumerate((20, 45, 70, 95))] \
    + [(f"look{i}", "LookAround.000", frame) for i, frame in enumerate((40, 100))]


def triangles(materials, meshes=MESHES):
    """Every visible mesh as it stands now: positions, normals, uvs per corner and a material per triangle."""
    graph = bpy.context.evaluated_depsgraph_get()
    positions, normals, uvs, material = [], [], [], []
    for name in meshes:
        if name not in bpy.data.objects:
            continue
        object_ = bpy.data.objects[name].evaluated_get(graph)
        mesh = object_.to_mesh()
        mesh.calc_loop_triangles()
        world = np.array(object_.matrix_world)
        points = np.array([v.co for v in mesh.vertices]) @ world[:3, :3].T + world[:3, 3]
        turn = np.linalg.inv(world[:3, :3]).T
        corner = np.array([n.vector for n in mesh.corner_normals]) @ turn.T
        layer = mesh.uv_layers.active.data
        for t in mesh.loop_triangles:
            positions.append(points[list(t.vertices)])
            normals.append(corner[list(t.loops)])
            uvs.append([tuple(layer[i].uv) for i in t.loops])  # copies: the mesh is freed below
            material.append(materials.index(mesh.materials[t.material_index].name))
        object_.to_mesh_clear()
    return np.array(positions), np.array(normals), np.array(uvs), np.array(material)


def convert(name, source):
    bpy.ops.wm.open_mainfile(filepath=str(source))
    materials = list(TEXTURES[name])
    armature = bpy.data.objects["Armature"]
    armature.animation_data_create()
    poses = {}
    for pose, action, frame in POSES:
        armature.animation_data.action = bpy.data.actions[action]
        bpy.context.scene.frame_set(int(frame), subframe=float(frame) % 1.0)
        poses[pose] = triangles(materials)

    positions, _, uvs, material = poses["stand"]
    # Which way it faces: the head's material lies ahead of the middle. Blender has Z up.
    head = positions[material == materials.index("head" if name == "doe" else "Head")].mean(axis=(0, 1))
    ahead = 1.0 if head[1] > positions[..., 1].mean() else -1.0
    ground = positions[..., 2].min()
    middle = (positions[..., 1].min() + positions[..., 1].max()) / 2
    # Shoulder height: the top of the back, over the middle of the body.
    length = np.ptp(positions[..., 1])
    armature.animation_data.action = bpy.data.actions["Stand"]
    bpy.context.scene.frame_set(0)
    body = triangles(materials, ("Body",))[0]  # without the antlers, which reach back over it
    back = body[..., 2][np.abs(body[..., 1] - middle) < 0.08 * length].max() - ground

    out = {"materials": np.array(materials), "uv": uvs.astype(np.float32), "material": material.astype(np.uint8)}
    for pose, (p, n, _, _) in poses.items():
        # To the game's model space: +Y up, facing -Z, shoulders 1 m high.
        turned = np.stack([ahead * p[..., 0], p[..., 2] - ground, -ahead * (p[..., 1] - middle)], axis=-1) / back
        normal = np.stack([ahead * n[..., 0], n[..., 2], -ahead * n[..., 1]], axis=-1)
        normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-9)
        out[f"position_{pose}"] = turned.astype(np.float32)
        out[f"normal_{pose}"] = normal.astype(np.float16)
    np.savez_compressed(OUT / f"{name}.npz", **out)
    for material_name, images in TEXTURES[name].items():
        for kind, image in zip(("color", "normal"), images):
            if image:
                picture = bpy.data.images[image]
                picture.filepath_raw = str(OUT / f"{name}_{material_name.lower()}_{kind}.png")
                picture.file_format = "PNG"
                picture.save()
    print(name, "back height", round(float(back), 2), "faces", "+y" if ahead > 0 else "-y", len(material), "triangles")


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for argument in sys.argv[1:]:
        converted, path = argument.split("=", 1)
        convert(converted, Path(path).resolve())
