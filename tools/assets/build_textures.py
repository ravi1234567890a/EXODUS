#!/usr/bin/env python3
"""Turn the downloaded source images into GPU-ready textures and material files.

    pip install -r tools/assets/requirements.txt
    python tools/assets/fetch_textures.py
    python tools/assets/build_textures.py            # only what changed
    python tools/assets/build_textures.py --materials-only

For every set in assets/external/textures.json this writes
    assets/textures/<id>/albedo.ktx2   BC7 sRGB; alpha is the cut-out mask of leaf and grass sets
    assets/textures/<id>/normal.ktx2   BC5, tangent space X and Y, +Y up; the shader rebuilds Z
    assets/textures/<id>/orm.ktx2      BC7, R occlusion, G roughness, B metallic
    assets/textures/<id>/height.ktx2   BC4, stretched to fill 0..1
    assets/materials/<id>.material     see engine/assets/material_def.h
The textures are not committed, because of their size. The material files are.
"""
import argparse
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import etcpak
import numpy as np
from PIL import Image

import fetch_textures as ft
import ktx2

VERSION = 1  # raise this when the output changes, so that existing textures are rebuilt
ASSETS = ft.ROOT / "assets"
METAL_BIOMES = {"spacecraft"}
# Width of one repeat in metres where the source states none. Judged by eye from the size of
# leaves, treads and threads.
ASSUMED_TILE_M = {"LeafSet023": 0.4, "Foliage007": 0.3, "DiamondPlate009": 1.0, "Metal063": 1.0, "Fabric030": 0.2}
ALPHA_TEST = 0.5  # the cut-off that mask mipmaps are balanced for


def read(path):
    """Image as float32 in 0..1, always with a channel axis."""
    image = np.asarray(Image.open(path))
    top = {np.dtype(np.uint8): 255, np.dtype(np.uint16): 65535}[image.dtype]
    image = image.astype(np.float32) / top
    return image if image.ndim == 3 else image[..., None]


def srgb_to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4).astype(np.float32)


def linear_to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055).astype(np.float32)


def half(image):
    """Average 2x2 pixels. Sides are powers of two; a side of 1 stays 1."""
    for axis in (0, 1):
        if image.shape[axis] > 1:
            first, second = (np.take(image, range(i, image.shape[axis], 2), axis) for i in (0, 1))
            image = (first + second) / 2
    return image


def double(image, shape):
    return image.repeat(shape[0] // image.shape[0], 0).repeat(shape[1] // image.shape[1], 1)


def chain(image):
    levels = [image]
    while max(levels[-1].shape[:2]) > 1:
        levels.append(half(levels[-1]))
    return levels


def normal_chain(normal):
    """Average directions, then restore unit length. Some sources are not unit length to begin with."""
    normal = normal[..., :3] * 2 - 1
    unit = lambda n: n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
    return [unit(level)[..., :2] * 0.5 + 0.5 for level in chain(unit(normal))]


def coverage_scale(alpha, target):
    """Factor for alpha that keeps the visible share of a cut-out equal to target."""
    if target <= 0 or target >= 1:
        return 1.0
    edge = np.quantile(alpha, 1 - target)
    return float(np.clip(ALPHA_TEST / max(edge, 1e-3), 1.0, 8.0))


def albedo_chain(color, opacity=None):
    """Filter in linear light. Transparent pixels never bleed into the visible ones."""
    linear = srgb_to_linear(color[..., :3])
    if opacity is None:
        return [np.dstack([linear_to_srgb(level), np.ones(level.shape[:2], np.float32)]) for level in chain(linear)]
    alpha = opacity[..., :1]
    levels = chain(np.dstack([linear * alpha, alpha]))
    target = float((alpha >= ALPHA_TEST).mean())
    # From the smallest level up, give transparent pixels the colour of the nearest visible area.
    fill, result = None, []
    for level in reversed(levels):
        a = level[..., 3:]
        around = np.zeros_like(level[..., :3]) if fill is None else double(fill, level.shape)
        fill = level[..., :3] + around * (1 - a)
        # Colour of what is visible, or of the surroundings where nothing is.
        solid = np.where(a > 1 / 255, level[..., :3] / np.maximum(a, 1 / 255), around)
        fill = np.where(a > 1 / 255, solid, fill)
        result.append(np.dstack([linear_to_srgb(solid), np.clip(a * coverage_scale(a, target), 0, 1)]))
    return result[::-1]


def orm(maps, metal):
    if "arm" in maps:
        packed = maps["arm"][..., :3].copy()
    else:
        ones = np.ones_like(maps["roughness"][..., :1])
        packed = np.dstack([maps.get("ao", ones)[..., :1], maps["roughness"][..., :1],
                            maps.get("metalness", ones * 0)[..., :1]])
    if not metal:
        packed[..., 2] = 0  # JPEG noise of 1 or 2 levels in natural materials
    return packed


def stretch(height):
    low, high = float(height.min()), float(height.max())
    return (height - low) / (high - low) if high > low else np.zeros_like(height)


def height_metres(height, normal, tile_m):
    """Displacement range at which the height map's slopes best match the normal map.

    No source states this range, so it is an estimate. height is stretched to 0..1.
    """
    small_height, small_normal = half(half(height))[..., 0], half(half(normal[..., :3] * 2 - 1))
    z = np.maximum(small_normal[..., 2], 0.1)
    slopes = np.stack([-small_normal[..., 0] / z, small_normal[..., 1] / z])  # right, down
    step = 2 * tile_m / small_height.shape[1]
    grades = np.stack([np.roll(small_height, -1, axis) - np.roll(small_height, 1, axis) for axis in (1, 0)]) / step
    slopes -= slopes.mean(axis=(1, 2), keepdims=True)  # a scan that was not quite level
    energy = float((grades ** 2).sum())
    return max(0.0, float((slopes * grades).sum()) / energy) if energy > 0 else 0.0


def pad_to_blocks(image):
    rows, columns = image.shape[:2]
    return np.pad(image, ((0, -rows % 4), (0, -columns % 4), (0, 0)), mode="edge")


def to_bytes(image):
    return np.rint(np.clip(image, 0, 1) * 255).astype(np.uint8)


def encode_bc7(image):
    settings = etcpak.BC7CompressBlockParams()
    settings.m_uber_level = 1
    settings.m_perceptual = False
    settings.m_weights = [1, 1, 1, 1]
    if image.shape[2] == 3:
        image = np.dstack([image, np.ones(image.shape[:2], np.float32)])
    pixels = to_bytes(pad_to_blocks(image))
    return etcpak.compress_bc7(pixels.tobytes(), pixels.shape[1], pixels.shape[0], settings)


# Position of palette entry i between endpoint 0 and endpoint 1 when endpoint 0 is the larger.
BC4_STEPS = np.array([0, 7, 1, 2, 3, 4, 5, 6], np.float32) / 7


def encode_bc4(channel):
    """BC4 with eight-value palettes and fitted endpoints, from float input.

    etcpak also has a BC4 encoder, but it loses about 10 dB on our normal maps.
    """
    channel = pad_to_blocks(channel.reshape(*channel.shape[:2], 1))[..., 0]
    rows, columns = channel.shape
    blocks = channel.reshape(rows // 4, 4, columns // 4, 4).swapaxes(1, 2).reshape(-1, 16) * 255
    out = np.empty((len(blocks), 8), np.uint8)
    for start in range(0, len(blocks), 1 << 15):
        out[start:start + (1 << 15)] = encode_bc4_blocks(blocks[start:start + (1 << 15)])
    return out.tobytes()


def bc4_indices(blocks, high, low):
    """Nearest palette entry for each pixel, and the squared error of each block."""
    palette = high[:, None] + (low - high)[:, None] * BC4_STEPS
    distance = np.abs(blocks[:, :, None] - palette[:, None, :])
    index = distance.argmin(axis=2)
    return index, (np.take_along_axis(distance, index[..., None], 2)[..., 0] ** 2).sum(axis=1)


def encode_bc4_blocks(blocks):
    blocks = np.clip(blocks, 0, 255)
    high, low = np.ceil(blocks.max(axis=1)), np.floor(blocks.min(axis=1))
    index, error = bc4_indices(blocks, high, low)
    for _ in range(3):  # least-squares endpoints for the current choice of palette entries
        t = BC4_STEPS[index]
        aa, ab, bb = ((1 - t) ** 2).sum(1), ((1 - t) * t).sum(1), (t ** 2).sum(1)
        ax, bx = ((1 - t) * blocks).sum(1), (t * blocks).sum(1)
        determinant = aa * bb - ab * ab
        safe = np.where(determinant > 1e-4, determinant, 1)
        new_high = np.clip(np.rint((ax * bb - bx * ab) / safe), 0, 255)
        new_low = np.clip(np.rint((bx * aa - ax * ab) / safe), 0, 255)
        new_index, new_error = bc4_indices(blocks, new_high, new_low)
        better = (determinant > 1e-4) & (new_high > new_low) & (new_error < error)
        high, low = np.where(better, new_high, high), np.where(better, new_low, low)
        index, error = np.where(better[:, None], new_index, index), np.where(better, new_error, error)
    # Equal endpoints select the six-value palette, where entry 0 is still endpoint 0.
    index = np.where((high > low)[:, None], index, 0).astype(np.uint64)
    bits = (index << (3 * np.arange(16, dtype=np.uint64))).sum(axis=1, dtype=np.uint64)
    out = np.empty((len(blocks), 8), np.uint8)
    out[:, 0], out[:, 1] = high, low
    out[:, 2:] = bits.astype("<u8")[:, None].view(np.uint8)[:, :6]
    return out


def encode_bc5(image):
    x, y = (np.frombuffer(encode_bc4(image[..., i]), np.uint8).reshape(-1, 8) for i in (0, 1))
    return np.hstack([x, y]).tobytes()


def material_text(asset, tile_m, height_m):
    folder = f"textures/{asset['id']}"
    tile_note = "" if asset["tile_m"] else "   # assumed; the source states no size"
    return (f"# Written by tools/assets/build_textures.py. Source and license: ASSET_LICENSES.md\n"
            f"# {asset['use']}\n"
            f"[material]\n"
            f"metallic = {int(asset['biome'] in METAL_BIOMES)}\n"
            f"tile_metres = {tile_m:g}{tile_note}\n"
            f"height_metres = {height_m:.4g}   # estimated from the normal map\n"
            f"[textures]\n"
            f"base_color = {folder}/albedo.ktx2\n"
            f"normal = {folder}/normal.ktx2\n"
            f"orm = {folder}/orm.ktx2\n"
            f"height = {folder}/height.ktx2\n")


def build(asset, source, assets_dir, materials_only=False):
    names = ft.output_names(asset)
    wanted = ["normal", "displacement"] if materials_only else [m for m in names if m != "scattering"]
    maps = {m: read(source / names[m]) for m in wanted}
    height = stretch(maps["displacement"][..., :1])
    tile_m = asset["tile_m"] or ASSUMED_TILE_M[asset["id"]]
    material = assets_dir / "materials" / f"{asset['id']}.material"
    material.parent.mkdir(parents=True, exist_ok=True)
    text = material_text(asset, tile_m, height_metres(height, maps["normal"], tile_m))
    material.write_text(text, encoding="utf-8", newline="\n")
    if materials_only:
        return
    folder = assets_dir / "textures" / asset["id"]
    folder.mkdir(parents=True, exist_ok=True)
    outputs = {
        "albedo": ("bc7_srgb", encode_bc7, albedo_chain(maps["color"], maps.get("opacity"))),
        "normal": ("bc5", encode_bc5, normal_chain(maps["normal"])),
        "orm": ("bc7", encode_bc7, chain(orm(maps, asset["biome"] in METAL_BIOMES))),
        "height": ("bc4", encode_bc4, chain(height)),
    }
    for name, (format, encoder, levels) in outputs.items():
        rows, columns = levels[0].shape[:2]
        data = ktx2.encode(format, columns, rows, [encoder(level) for level in levels])
        part = folder / f"{name}.part"
        part.write_bytes(data)
        part.replace(folder / f"{name}.ktx2")


def recipe(asset, locked):
    """Everything the output depends on. Equal recipes give equal textures."""
    return {"version": VERSION, "sources": locked["sha256"], "biome": asset["biome"]}


def build_if_needed(job):
    asset, locked, source, assets_dir, materials_only = job
    try:
        if ft.local_hashes(asset, source) != locked["sha256"]:
            return asset["id"], "FAILED: source files are missing or differ from textures.lock.json"
        stamp = assets_dir / "textures" / asset["id"] / "recipe.json"
        current = json.dumps(recipe(asset, locked), sort_keys=True)
        if not materials_only and stamp.exists() and stamp.read_text(encoding="utf-8") == current:
            build(asset, source, assets_dir, materials_only=True)
            return asset["id"], "up to date"
        build(asset, source, assets_dir, materials_only)
        if not materials_only:
            stamp.write_text(current, encoding="utf-8")
        return asset["id"], "built"
    except Exception as error:  # one bad set must not hide the state of the others
        return asset["id"], f"FAILED: {error!r}"


def main(argv=None, external=ft.EXTERNAL, assets_dir=ASSETS):
    parser = argparse.ArgumentParser(description="Build GPU-ready textures and material files.")
    parser.add_argument("ids", nargs="*", help="asset ids (default: all)")
    parser.add_argument("--materials-only", action="store_true", help="write only the material files")
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1), help="each needs about 1.5 GB")
    args = parser.parse_args(argv)
    assets = json.loads((external / "textures.json").read_text(encoding="utf-8"))["assets"]
    lock = json.loads((external / "textures.lock.json").read_text(encoding="utf-8"))
    unknown = set(args.ids) - {a["id"] for a in assets}
    if unknown:
        parser.error(f"not in the manifest: {', '.join(sorted(unknown))}")
    jobs = [(a, lock[a["id"]], external / "source" / a["id"], assets_dir, args.materials_only)
            for a in assets if not args.ids or a["id"] in args.ids]
    failures = 0
    with ProcessPoolExecutor(args.jobs) as pool:
        for name, status in pool.map(build_if_needed, jobs):
            failures += status.startswith("FAILED")
            print(f"{name}: {status}", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
