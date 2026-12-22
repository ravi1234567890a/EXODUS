#!/usr/bin/env python3
"""Check that downloaded textures are what the importer expects.

fetch_textures.py proves the bytes are the ones the source serves. This looks
inside the images: size, bit depth, normal-map convention, packed ARM channels
and tiling. It cannot judge how a texture looks, so a person or agent still has
to view each set before "inspected" is filled in in textures.json.

Needs numpy and Pillow:  python tools/assets/check_textures.py [ids...]
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import fetch_textures as ft

# Correlation between a normal map and the slope of its own height map. A map
# in the DirectX convention gives a clearly negative value for Y.
MIN_NORMAL_CORRELATION = 0.2
# Mean difference across the wrap edge, relative to the 99th percentile
# difference between neighbouring rows or columns inside the image.
MAX_SEAM = 2.0
METAL_BIOMES = {"spacecraft"}


def read(path):
    return np.asarray(Image.open(path))


def gray(image):
    return image[..., :3].mean(axis=2) if image.ndim == 3 else image.astype(np.float32)


def shrink(image, factor=4):
    """Average blocks of pixels, so that noise does not hide the slope."""
    rows, columns = (n // factor for n in image.shape)
    image = image[:rows * factor, :columns * factor].astype(np.float32)
    return image.reshape(rows, factor, columns, factor).mean(axis=(1, 3))


def seam(image):
    worst = 0.0
    for lines in (gray(image).astype(np.float32), gray(image).astype(np.float32).T):
        inside = np.abs(np.diff(lines, axis=0)).mean(axis=1)
        edge = np.abs(lines[0] - lines[-1]).mean()
        worst = max(worst, edge / (np.percentile(inside, 99) + 1e-6))
    return worst


def normal_correlation(normal, height):
    """(x, y) agreement with the height map; both positive means OpenGL, +Y up."""
    height = shrink(gray(height))
    across = np.roll(height, -1, 1) - np.roll(height, 1, 1)
    down = np.roll(height, -1, 0) - np.roll(height, 1, 0)
    x, y = (shrink(normal[..., i]) for i in (0, 1))
    return np.corrcoef(x.ravel(), -across.ravel())[0, 1], np.corrcoef(y.ravel(), down.ravel())[0, 1]


def check(asset, maps):
    """Return (errors, notes) for one asset. maps is map name -> image array."""
    errors, notes = [], []
    expected = int(asset["resolution"].rstrip("k")) * 1024
    shapes = {image.shape[:2] for image in maps.values()}
    if len(shapes) != 1:
        errors.append(f"maps differ in size: {sorted(shapes)}")
    for height, width in shapes:
        if min(height, width) != expected or max(height, width) % expected:
            errors.append(f"{width}x{height} is not {asset['resolution']}")

    if "displacement" in maps and maps["displacement"].dtype == np.uint8:
        notes.append("8-bit height")
    if "normal" in maps and "displacement" in maps and len(shapes) == 1:
        x, y = normal_correlation(maps["normal"], maps["displacement"])
        if min(x, y) < MIN_NORMAL_CORRELATION:
            errors.append(f"normal map does not match OpenGL convention (x {x:.2f}, y {y:.2f})")
    if "arm" in maps:
        occlusion, _, metallic = (maps["arm"][..., i].mean() for i in range(3))
        if metallic > 10 and asset["biome"] not in METAL_BIOMES:
            errors.append(f"metallic channel averages {metallic:.0f} on a natural material")
        if occlusion < 30:
            errors.append(f"occlusion channel averages {occlusion:.0f}, almost black")
    # Leaf and grass atlases are cut out, not tiled.
    if "opacity" not in maps:
        for name, image in maps.items():
            value = seam(image)
            if value > MAX_SEAM:
                errors.append(f"{name} does not tile (seam {value:.1f})")
    return errors, notes


def main(argv=None, external=ft.EXTERNAL):
    parser = argparse.ArgumentParser(description="Check the contents of downloaded textures.")
    parser.add_argument("ids", nargs="*", help="asset ids (default: all)")
    args = parser.parse_args(argv)
    assets = json.loads((external / "textures.json").read_text(encoding="utf-8"))["assets"]
    unknown = set(args.ids) - {a["id"] for a in assets}
    if unknown:
        parser.error(f"not in the manifest: {', '.join(sorted(unknown))}")
    failures = 0
    for asset in assets:
        if args.ids and asset["id"] not in args.ids:
            continue
        folder = external / "source" / asset["id"]
        paths = {m: folder / name for m, name in ft.output_names(asset).items()}
        missing = [m for m, path in paths.items() if not path.is_file()]
        if missing:
            errors, notes = [f"not downloaded: {', '.join(missing)}"], []
        else:
            errors, notes = check(asset, {m: read(path) for m, path in paths.items()})
        failures += bool(errors)
        print(f"{asset['id']}: {'FAILED: ' + '; '.join(errors) if errors else 'ok'}"
              f"{' (' + ', '.join(notes) + ')' if notes else ''}", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
