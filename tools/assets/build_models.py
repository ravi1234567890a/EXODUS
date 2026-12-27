#!/usr/bin/env python3
"""Turn the downloaded glTF models into the engine's files.

    pip install -r tools/assets/requirements.txt
    python tools/assets/fetch_models.py
    python tools/assets/build_models.py

For every model in assets/external/models.json this writes
    assets/models/<id>.emodel               meshes with levels of detail, see emodel.py
    assets/textures/models/<material>/      albedo.ktx2, normal.ktx2, orm.ktx2
    assets/materials/<material>.material    see engine/assets/material_def.h
Each top-level node of a glTF file is a separate variant (one fern of four, one rock of six), stored with its
origin at the middle of its footprint and at the source's ground height.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import build_textures as bt
import collision
import emodel
import fetch_models as fm
import fetch_textures as ft
import ktx2
import mesh
import trees

LOD_SHARES = (1 / 4, 1 / 16, 1 / 64)  # triangles of each further level, relative to the source
MIN_TRIANGLES = 64
COMPONENTS = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


class Gltf:
    def __init__(self, path):
        self.folder = path.parent
        self.data = json.loads(path.read_text(encoding="utf-8"))
        self.buffers = [(self.folder / fm.safe_path(b["uri"])).read_bytes() for b in self.data["buffers"]]

    def accessor(self, index):
        a = self.data["accessors"][index]
        view = self.data["bufferViews"][a["bufferView"]]
        kind, width = np.dtype(COMPONENTS[a["componentType"]]), WIDTHS[a["type"]]
        stride = view.get("byteStride", kind.itemsize * width)
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        data = self.buffers[view["buffer"]]
        rows = [np.frombuffer(data, kind, width, start + i * stride) for i in range(a["count"])] \
            if stride != kind.itemsize * width else None
        if rows is None:
            return np.frombuffer(data, kind, a["count"] * width, start).reshape(a["count"], width)
        return np.stack(rows)

    def image(self, texture):
        source = self.data["textures"][texture["index"]]["source"]
        return self.folder / fm.safe_path(self.data["images"][source]["uri"])


def rotation_matrix(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def primitive(gltf, node, part):
    """(vertices, indices) with the node's rotation and scale applied, but not its place in the display layout."""
    if part.get("mode", 4) != 4:
        raise ft.FetchError("only triangle lists are supported")
    attributes = part["attributes"]
    turn = rotation_matrix(node.get("rotation", (0, 0, 0, 1)))
    scale = np.array(node.get("scale", (1, 1, 1)), np.float64)
    if np.prod(scale) <= 0:
        raise ft.FetchError("mirrored nodes are not supported")
    positions = (gltf.accessor(attributes["POSITION"]) * scale) @ turn.T
    normals = mesh.normalized((gltf.accessor(attributes["NORMAL"]) / scale) @ turn.T)
    uvs = gltf.accessor(attributes["TEXCOORD_0"])
    indices = gltf.accessor(part["indices"]).reshape(-1).astype(np.uint32)
    vertices = np.zeros(len(positions), emodel.VERTEX)
    vertices["position"], vertices["uv"], vertices["color"] = positions, uvs, 0xFFFFFFFF
    vertices["normal"] = mesh.pack_octahedral(normals)
    vertices["tangent"] = mesh.tangents(positions.astype(np.float32), normals, uvs, indices)
    return mesh.weld(vertices, indices)


def split_variant(submeshes, count):
    """Separate plants that share one mesh, at the widest gaps along x."""
    pieces = []
    for material, vertices, indices in submeshes:
        part = mesh.components(vertices["position"], indices)
        faces = indices.reshape(-1, 3)
        centres = np.array([vertices["position"][faces[part == i], 0].mean() for i in range(part.max() + 1)])
        pieces.append((material, vertices, faces, part, centres))
    every = np.sort(np.concatenate([p[4] for p in pieces]))
    gaps = np.sort(np.argsort(np.diff(every))[-(count - 1):])
    borders = (every[gaps] + every[gaps + 1]) / 2
    result = []
    for number in range(count):
        chosen = []
        for material, vertices, faces, part, centres in pieces:
            inside = (np.searchsorted(borders, centres) == number)[part]
            if inside.any():
                chosen.append((material, vertices, faces[inside].reshape(-1)))
        result.append(chosen)
    return result


def levels(submeshes, cutout):
    """Levels of detail of one variant. submeshes: [(material, vertices, indices)]."""
    offsets = np.cumsum([0] + [len(v) for _, v, _ in submeshes])
    vertices = np.concatenate([v for _, v, _ in submeshes])
    full = [(material, indices + np.uint32(offset)) for (material, _, indices), offset in zip(submeshes, offsets)]
    total = sum(len(i) for _, i in full) // 3
    result = [(0.0, vertices, full)]
    for share in LOD_SHARES:
        source_error, source_vertices, source = result[-1]
        before = sum(len(i) for _, i in source) // 3
        if before <= MIN_TRIANGLES:
            break
        target = max(int(total * share), MIN_TRIANGLES)
        error, moved, reduced = 0.0, vertices.copy(), []
        for material, indices in full:
            goal = max(len(indices) // 3 * target // total, 1)
            fewer, deviation = mesh.simplify(vertices, indices, goal)
            if cutout[material] and len(fewer) // 3 > goal * 3 // 2:
                changed, fewer, deviation = mesh.thin(vertices, indices, max(len(indices) // 3 // goal, 2))
                if len(fewer) // 3 > goal * 3 // 2:  # the stems, which thinning keeps, can still be collapsed
                    tighter, more = mesh.simplify(changed, fewer, goal)
                    fewer, deviation = tighter, deviation + more
                used = np.unique(fewer)
                moved[used] = changed[used]
            elif not cutout[material] and len(fewer) // 3 > goal * 3 // 2:
                fewer, deviation = mesh.simplify_loosely(vertices, indices, goal)
            error = max(error, deviation)
            if len(fewer):
                reduced.append((material, fewer))
        after = sum(len(i) for _, i in reduced) // 3
        if after < MIN_TRIANGLES or after > before * 0.7:
            break
        # A coarser level must never claim to be as good as a finer one, or it would be chosen at once.
        result.append((max(error, source_error * 1.5), moved, reduced))
    return result


def origin(submeshes, cutout, base):
    """The middle of the footprint, or with base "trunk" the middle of the wood where it meets the ground."""
    if base == "trunk":
        wood = np.concatenate([v["position"][i] for m, v, i in submeshes if not cutout[m]])
        foot = wood[wood[:, 1] < wood[:, 1].min() + 0.15]
        return np.array([foot[:, 0].mean(), 0, foot[:, 2].mean()], np.float32)
    every = np.concatenate([v["position"][i] for _, v, i in submeshes])
    low, high = every.min(axis=0), every.max(axis=0)
    return np.array([(low[0] + high[0]) / 2, 0, (low[2] + high[2]) / 2], np.float32)


def variant(name, submeshes, cutout, base=None, budgets=None, masks=None):
    offset = origin(submeshes, cutout, base)
    moved = []
    for material, vertices, indices in submeshes:
        vertices = vertices.copy()
        vertices["position"] -= offset
        moved.append((material, vertices, indices))
    lods = []
    chain = trees.levels(moved, cutout, budgets, masks) if budgets else levels(moved, cutout)
    for error, vertices, parts in chain:
        packed, indices, ranges = mesh.compact(vertices, parts)
        lods.append({"error": error, "vertices": packed, "indices": indices, "submeshes": ranges})
    # Thinned foliage grows a little, so the bounds cover every level.
    points = np.concatenate([lod["vertices"]["position"] for lod in lods])
    return {"name": name, "bounds": (points.min(axis=0), points.max(axis=0)), "lods": lods}


def colliders(asset, variants):
    """Rocks and wood are solid all over, trees at the trunk only, and other plants not at all."""
    result = {}
    for v in variants:
        lod = v["lods"][-1]
        triangles = lod["vertices"]["position"][lod["indices"]].reshape(-1, 3, 3).astype(np.float64)
        if asset.get("category") in ("rock", "wood", "prop"):
            result[v["name"]] = collision.around_surface(triangles, limit=16 if np.ptp(triangles) > 6 else 8)
        elif "trunk_radius" in asset:
            height = v["bounds"][1][1]
            near = np.linalg.norm(triangles[..., [0, 2]], axis=2).max(1) < asset["trunk_radius"]
            low = triangles[..., 1].max(1) < height * 0.6
            result[v["name"]] = collision.around_surface(triangles[near & low], limit=2)
    return result


def used_materials(asset, gltf):
    """Indices of the glTF materials that are built. "drop" leaves parts out, "merge" draws them with another one."""
    gone = set(asset.get("drop", [])) | set(asset.get("merge", {}))
    return [i for i, m in enumerate(gltf.data["materials"]) if m.get("name") not in gone]


def material_names(asset, gltf):
    count = len(used_materials(asset, gltf))
    # The prefix marks them as build output, which .gitignore leaves out.
    return [f"model_{asset['id']}" if count == 1 else f"model_{asset['id']}_{i}" for i in range(count)]


def build_meshes(asset, gltf, cutout, masks=None):
    materials = gltf.data["materials"]
    used = used_materials(asset, gltf)
    by_name = {materials[i].get("name"): n for n, i in enumerate(used)}
    slot = {i: n for n, i in enumerate(used)}
    for i, material in enumerate(materials):
        into = asset.get("merge", {}).get(material.get("name"))
        if into:
            slot[i] = by_name[into]
    flags = [cutout[i] for i in used]
    own = [masks[i] if masks and cutout[i] else None for i in used]
    variants = []
    for number in gltf.data["scenes"][gltf.data.get("scene", 0)]["nodes"]:
        node = gltf.data["nodes"][number]
        if "children" in node:
            raise ft.FetchError(f"{asset['id']}: nested nodes are not supported")
        parts = [(slot[p["material"]], *primitive(gltf, node, p))
                 for p in gltf.data["meshes"][node["mesh"]]["primitives"] if p["material"] in slot]
        if "split" in asset:
            for i, chosen in enumerate(split_variant(parts, asset["split"])):
                variants.append(variant(f"{node['name']}_{i}", chosen, flags))
        else:
            variants.append(variant(node["name"], parts, flags, asset.get("base"), asset.get("triangles"), own))
    return variants


def mask_of(folder, material=""):
    """The material's separate alpha map as float32 in 0..1, or None."""
    path = folder / "textures" / "alpha.png"
    if not path.is_file():
        own = [p for p in sorted((folder / "textures").glob("*_alpha.png")) if material.endswith("_" + p.stem[:-6])]
        path = own[0] if own else path
    if not path.is_file():
        return None
    image = np.asarray(Image.open(path))
    image = image.astype(np.float32) / np.iinfo(image.dtype).max
    return image.reshape(*image.shape[:2], -1)[..., :1]


def is_cutout(material, mask):
    """Some cut-out plants are marked opaque in the glTF although they come with an alpha map."""
    return material.get("alphaMode") in ("MASK", "BLEND") or (mask is not None and material.get("doubleSided", False))


def write_material(asset, gltf, material, name, mask, assets_dir):
    pbr = material["pbrMetallicRoughness"]
    color = bt.read(gltf.image(pbr["baseColorTexture"]))[..., :3]
    normal = bt.read(gltf.image(material["normalTexture"]))[..., :3]
    packed_at = gltf.image(pbr["metallicRoughnessTexture"])
    rough = bt.read(packed_at)
    # Poly Haven's "arm" files hold occlusion in red even where the glTF does not say so. A plain roughness
    # map has one channel and no occlusion.
    occlusion = rough[..., 0] if "_arm_" in packed_at.name else np.ones_like(rough[..., 0])
    packed = np.dstack([occlusion, rough[..., 1 if rough.shape[2] > 1 else 0], np.zeros_like(occlusion)])
    cutout = is_cutout(material, mask)
    outputs = {
        "albedo": ("bc7_srgb", bt.encode_bc7, bt.albedo_chain(color, mask if cutout else None)),
        "normal": ("bc5", bt.encode_bc5, bt.normal_chain(normal)),
        "orm": ("bc7", bt.encode_bc7, bt.chain(packed)),
    }
    folder = assets_dir / "textures" / "models" / name
    folder.mkdir(parents=True, exist_ok=True)
    for file, (format, encoder, chain) in outputs.items():
        rows, columns = chain[0].shape[:2]
        data = ktx2.encode(format, columns, rows, [encoder(level) for level in chain], "EXODUS build_models.py")
        (folder / f"{file}.ktx2").write_bytes(data)
    text = (f"# Written by tools/assets/build_models.py. Source and license: ASSET_LICENSES.md\n"
            f"# {asset['intended_use']}\n"
            f"[material]\n"
            + ("alpha_cutoff = 0.5\n" if cutout else "")
            + ("two_sided = true\n" if material.get("doubleSided") else "")
            + f"[textures]\n"
            + "".join(f"{key} = textures/models/{name}/{file}.ktx2\n"
                      for key, file in (("base_color", "albedo"), ("normal", "normal"), ("orm", "orm"))))
    path = assets_dir / "materials" / f"{name}.material"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")


def build(asset, source, assets_dir, meshes_only=False):
    files = sorted(source.glob("*.gltf"))
    if len(files) != 1:
        raise ft.FetchError(f"{asset['id']}: expected one glTF file in {source}")
    gltf = Gltf(files[0])
    materials = gltf.data["materials"]
    masks = [mask_of(source, m.get("name", "")) for m in materials]
    names = material_names(asset, gltf)
    cutout = [is_cutout(m, mask) for m, mask in zip(materials, masks)]
    variants = build_meshes(asset, gltf, cutout, masks)
    data = emodel.encode(names, variants)
    boxes = colliders(asset, variants)
    if boxes:
        collision.write(assets_dir, asset["id"], boxes)
    target = assets_dir / "models" / f"{asset['id']}.emodel"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    if not meshes_only:
        for i, name in zip(used_materials(asset, gltf), names):
            write_material(asset, gltf, materials[i], name, masks[i], assets_dir)


def main(argv=None, external=ft.EXTERNAL, assets_dir=bt.ASSETS):
    parser = argparse.ArgumentParser(description="Build the engine's model files.")
    parser.add_argument("ids", nargs="*", help="model ids (default: all)")
    parser.add_argument("--meshes-only", action="store_true", help="skip textures and materials")
    args = parser.parse_args(argv)
    assets = json.loads((external / "models.json").read_text(encoding="utf-8"))["assets"]
    lock = json.loads((external / "models.lock.json").read_text(encoding="utf-8"))
    unknown = set(args.ids) - {a["id"] for a in assets}
    if unknown:
        parser.error(f"not in the manifest: {', '.join(sorted(unknown))}")
    failures = 0
    for asset in assets:
        if args.ids and asset["id"] not in args.ids:
            continue
        try:
            if fm.verify(asset, external, lock) != "ok":
                raise ft.FetchError("source files are missing or differ from models.lock.json")
            build(asset, fm.source_folder(external, asset), assets_dir, args.meshes_only)
            status = "built"
        except Exception as error:  # one bad model must not hide the state of the others
            failures += 1
            status = f"FAILED: {error!r}"
        print(f"{asset['id']}: {status}", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
