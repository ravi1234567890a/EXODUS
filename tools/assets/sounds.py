#!/usr/bin/env python3
"""Downloads the recordings in assets/external/sounds.json and writes the engine's assets/sounds/<id>.wav.

    python tools/assets/sounds.py               # download, check against sounds.lock.json and convert
    python tools/assets/sounds.py --licenses    # refresh the ASSET_LICENSES.md table

Every recording is CC0. The music is from opengameart.org; the rest was made or uploaded on freesound.org, and is either the site's public
high-quality previews (compressed Ogg, since the original files need an account) or the clips of the FSD50K dataset
(WAV, from a copy on Hugging Face, whose metadata names each clip's licence and uploader). They are only cut, mixed to
mono, resampled and levelled.
"""
import argparse
import json
import sys
from pathlib import Path
from urllib.parse import urlsplit

import fetch_textures as ft

RATE = 48000
CROSSFADE = 0.5  # seconds; how the end of a loop is blended into its start
TABLE_BEGIN = "<!-- BEGIN GENERATED SOUND TABLE -->"
TABLE_END = "<!-- END GENERATED SOUND TABLE -->"


def manifest(external=ft.EXTERNAL):
    return json.loads((external / "sounds.json").read_text(encoding="utf-8"))["assets"]


def license_table(assets):
    rows = ["| Sound | Recording | Author | License | Use | Checked |", "|---|---|---|---|---|---|"]
    for a in assets:
        rows.append(f"| {a['id']} | [{a['title']}]({a['page']}) | {a['author']} | {a['license']} | {a['use']} "
                    f"| {a['checked']} |")
    return "\n".join(rows)


def with_license_table(text, assets):
    start, begin, rest = text.partition(TABLE_BEGIN)
    _, end, tail = rest.partition(TABLE_END)
    if not begin or not end:
        raise ft.FetchError("ASSET_LICENSES.md has lost the markers around its sound table")
    return f"{start}{begin}\n{license_table(assets)}\n{end}{tail}"


def process(data, rate, asset):
    """Mono float32 at RATE from the recording's (frames, channels) samples, cut and levelled."""
    import numpy as np

    mono = np.asarray(data, np.float32).reshape(len(data), -1).mean(axis=1)
    first = int(asset["start"] * rate)
    # A loop needs some more than its length, to blend the end into the start.
    wanted = asset["duration"] + (CROSSFADE if asset["loop"] else 0)
    mono = mono[first:first + int(wanted * rate)] if asset["duration"] else mono[first:]
    if rate > RATE:  # a box filter against the worst of the aliasing
        width = int(round(rate / RATE))
        mono = np.convolve(mono, np.ones(width, np.float32) / width, mode="same")
    at = np.arange(int(len(mono) * RATE / rate)) * (rate / RATE)
    mono = np.interp(at, np.arange(len(mono)), mono).astype(np.float32)
    mono -= mono.mean()
    if asset["loop"]:
        fade = int(CROSSFADE * RATE)
        if len(mono) <= 2 * fade:
            raise ft.FetchError(f"{asset['id']}: too short to loop")
        ramp = np.linspace(0, 1, fade, dtype=np.float32)
        head = mono[:fade] * np.sqrt(ramp) + mono[-fade:] * np.sqrt(1 - ramp)
        mono = np.concatenate([head, mono[fade:-fade]])
        now, limit = np.sqrt(np.mean(mono ** 2)), asset["level"]  # loudness of a steady sound
    else:
        edge = min(int(asset.get("fade", 0.005) * RATE), len(mono) // 2)  # music is faded in and out slowly
        mono[:edge] *= np.linspace(0, 1, edge, dtype=np.float32)
        mono[-edge:] *= np.linspace(1, 0, edge, dtype=np.float32)
        now, limit = np.abs(mono).max(), asset["level"]  # peak of a short one
    if now <= 0:
        raise ft.FetchError(f"{asset['id']}: the recording is silent")
    return np.clip(mono * (limit / now), -1, 1)


def build(asset, external, lock, out):
    import soundfile

    suffix = Path(urlsplit(asset["url"]).path).suffix
    source = external / "source" / "sounds" / f"{asset['id']}{suffix}"
    locked = lock.get(asset["id"])
    if not source.is_file() or (locked and ft.hash_file(source) != locked):
        with ft.open_url(asset["url"]) as response:
            source.parent.mkdir(parents=True, exist_ok=True)
            source.write_bytes(response.read())
    found = ft.hash_file(source)
    if locked and found != locked:
        raise ft.FetchError(f"{asset['id']}: the download differs from sounds.lock.json")
    lock[asset["id"]] = found
    data, rate = soundfile.read(source, always_2d=True, dtype="float32")
    out.mkdir(parents=True, exist_ok=True)
    soundfile.write(out / f"{asset['id']}.wav", process(data, rate, asset), RATE, subtype="PCM_16")


def main(argv=None, external=ft.EXTERNAL):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--licenses", action="store_true", help="refresh the ASSET_LICENSES.md table")
    args = parser.parse_args(argv)
    assets = manifest(external)
    if args.licenses:
        text = with_license_table(ft.LICENSES.read_text(encoding="utf-8"), assets)
        ft.LICENSES.write_text(text, encoding="utf-8", newline="\n")
        return 0
    lock_path = external / "sounds.lock.json"
    lock = json.loads(lock_path.read_text(encoding="utf-8")) if lock_path.exists() else {}
    failures = 0
    for asset in assets:
        try:
            build(asset, external, lock, external.parent / "sounds")
            status = "built"
        except ft.FetchError as error:
            failures, status = failures + 1, f"FAILED: {error}"
        print(f"{asset['id']}: {status}", flush=True)
    ft.write_json(lock_path, lock)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
