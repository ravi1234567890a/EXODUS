#!/usr/bin/env python3
"""Download and verify the external 3D models listed in assets/external/models.json.

Like fetch_textures.py, it needs only Python. Files land in assets/external/source/models/<id>/ and are not
committed. assets/external/models.lock.json records their SHA-256 hashes and is committed.

    python tools/assets/fetch_models.py             # download what is missing
    python tools/assets/fetch_models.py --verify    # offline check of local files
    python tools/assets/fetch_models.py --licenses  # refresh the model table in ASSET_LICENSES.md
"""
import argparse
import json
import sys
from pathlib import Path, PurePosixPath

import fetch_textures as ft

TABLE_BEGIN = "<!-- BEGIN GENERATED TABLE: tools/assets/fetch_models.py --licenses -->"
TABLE_END = "<!-- END GENERATED MODEL TABLE -->"


def safe_path(name):
    """The download list comes from the source's API, so it must not point outside the model's folder."""
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts or "\\" in name or ":" in name:
        raise ft.FetchError(f"unsafe file name from the source: {name!r}")
    return path.as_posix()


def plan(asset):
    """Relative file name -> entry with url, size and md5. Includes the separate alpha map of cut-out plants."""
    files = ft.get_json(ft.POLYHAVEN_FILES.format(id=asset["id"]))
    try:
        gltf = files["gltf"][asset["resolution"]]["gltf"]
    except KeyError:
        raise ft.FetchError(f"{asset['id']}: no glTF at {asset['resolution']}")
    entries = {safe_path(gltf["url"].rsplit("/", 1)[1]): gltf}
    entries.update({safe_path(name): entry for name, entry in gltf["include"].items()})
    # The glTF only refers to JPEG colour maps, which cannot hold a cut-out mask.
    if "Alpha" in files:
        entries["textures/alpha.png"] = files["Alpha"][asset["resolution"]]["png"]
    # Trees have a mask per material instead, listed as "leaves_alpha" or "twigs_alpha".
    for key, maps in files.items():
        if key.endswith("_alpha"):
            entries[safe_path(f"textures/{key}.png")] = maps[asset["resolution"]]["png"]
    return entries


def local_hashes(folder, names):
    if not all((folder / name).is_file() for name in names):
        return None
    return {name: ft.hash_file(folder / name) for name in sorted(names)}


def source_folder(external, asset):
    return external / "source" / "models" / asset["id"]


def sync(asset, external, lock):
    folder = source_folder(external, asset)
    locked = lock.get(asset["id"])
    if locked and locked["resolution"] != asset["resolution"]:
        locked = None
    if locked and local_hashes(folder, locked["sha256"]) == locked["sha256"]:
        return "ok"
    entries = plan(asset)
    for name, entry in entries.items():
        ft.download(entry["url"], folder / name, entry["size"], entry["md5"])
    fresh = {"resolution": asset["resolution"], "sha256": local_hashes(folder, entries)}
    if locked and fresh != locked:
        raise ft.FetchError(f"{asset['id']}: the source now serves different files than "
                            "models.lock.json records. Review them, then delete its lock entry.")
    lock[asset["id"]] = fresh
    return "downloaded"


def verify(asset, external, lock):
    locked = lock.get(asset["id"])
    if not locked or locked["resolution"] != asset["resolution"]:
        return "not locked"
    hashes = local_hashes(source_folder(external, asset), locked["sha256"])
    if hashes is None:
        return "missing"
    return "ok" if hashes == locked["sha256"] else "MISMATCH"


def license_table(assets):
    rows = ["| Asset | Source | Author | License | Biome | Intended use | Textures | Looked at |",
            "|---|---|---|---|---|---|---|---|"]
    for a in assets:
        rows.append(f"| [{a['id']}]({a['url']}) | Poly Haven | {a['author']} | {a['license']} | {a['biome']} "
                    f"| {a['intended_use']} | {a['resolution'].upper()} | {a['inspected'] or 'Not yet'} |")
    return "\n".join(rows)


def with_license_table(text, assets):
    start, begin, rest = text.partition(TABLE_BEGIN)
    _, end, tail = rest.partition(TABLE_END)
    if not begin or not end:
        raise ft.FetchError("ASSET_LICENSES.md has lost the markers around its model table")
    return f"{start}{begin}\n{license_table(assets)}\n{end}{tail}"


def main(argv=None, external=ft.EXTERNAL):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("ids", nargs="*", help="only these models")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify", action="store_true", help="check local files, no network")
    mode.add_argument("--licenses", action="store_true", help="refresh the ASSET_LICENSES.md table")
    args = parser.parse_args(argv)

    assets = json.loads((external / "models.json").read_text(encoding="utf-8"))["assets"]
    if args.licenses:
        text = with_license_table(ft.LICENSES.read_text(encoding="utf-8"), assets)
        ft.LICENSES.write_text(text, encoding="utf-8", newline="\n")
        return 0
    unknown = set(args.ids) - {a["id"] for a in assets}
    if unknown:
        parser.error(f"not in the manifest: {', '.join(sorted(unknown))}")
    selected = [a for a in assets if not args.ids or a["id"] in args.ids]
    lock_path = external / "models.lock.json"
    lock = json.loads(lock_path.read_text(encoding="utf-8")) if lock_path.exists() else {}
    lock = {id: entry for id, entry in lock.items() if id in {a["id"] for a in assets}}

    failures = 0
    for asset in selected:
        try:
            if args.verify:
                status = verify(asset, external, lock)
                failures += status != "ok"
            else:
                status = sync(asset, external, lock)
                ft.write_json(lock_path, lock)
        except ft.FetchError as error:
            failures += 1
            status = f"FAILED: {error}"
        print(f"{asset['id']}: {status}", flush=True)
    if failures:
        print(f"{failures} of {len(selected)} models failed", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
