#!/usr/bin/env python3
"""Download and verify the external PBR textures listed in assets/external/textures.json.

Needs Python 3.9 or newer and nothing else. The image files are not committed;
they land in assets/external/source/<id>/. Their SHA-256 hashes are recorded in
assets/external/textures.lock.json, which is committed, so that every machine
ends up with the same bytes.

    python tools/assets/fetch_textures.py --dry-run   # sizes only
    python tools/assets/fetch_textures.py             # download what is missing
    python tools/assets/fetch_textures.py --verify    # offline check of local files
    python tools/assets/fetch_textures.py --licenses  # refresh ASSET_LICENSES.md
"""
import argparse
import hashlib
import json
import sys
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXTERNAL = ROOT / "assets" / "external"
LICENSES = ROOT / "ASSET_LICENSES.md"

# Poly Haven's API terms ask for a User-Agent that is unique to the tool.
USER_AGENT = "pbr-texture-fetcher/1.0"
POLYHAVEN_FILES = "https://api.polyhaven.com/files/{id}"
AMBIENTCG_ASSETS = "https://ambientcg.com/api/v3/assets?id={id}&include=downloads"

# Our map name -> (Poly Haven map key, file format). PNG for normals and
# displacement: JPEG artifacts show up in lighting. Most height maps are 16-bit,
# but some older sets only exist in 8 bits (check_textures.py lists them).
# "arm" packs ambient occlusion, roughness and metallic into R, G and B.
POLYHAVEN_MAPS = {
    "color": ("Diffuse", "jpg"),
    "normal": ("nor_gl", "png"),
    "arm": ("arm", "jpg"),
    "displacement": ("Displacement", "png"),
}
# Our map name -> suffix of the file inside an ambientCG zip.
AMBIENTCG_MAPS = {
    "color": "Color",
    "normal": "NormalGL",
    "roughness": "Roughness",
    "displacement": "Displacement",
    "ao": "AmbientOcclusion",
    "metalness": "Metalness",
    "opacity": "Opacity",
    "scattering": "Scattering",
}

TABLE_BEGIN = "<!-- BEGIN GENERATED TABLE: tools/assets/fetch_textures.py --licenses -->"
TABLE_END = "<!-- END GENERATED TABLE -->"


class FetchError(Exception):
    pass


def open_url(url, attempts=4):
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    for attempt in range(attempts):
        try:
            return urllib.request.urlopen(request, timeout=60)
        except urllib.error.HTTPError as error:
            if error.code != 429 and error.code < 500:
                raise FetchError(f"{url}: HTTP {error.code}") from error
            failure = error
            # A server that says how long to wait is taken at its word.
            later = error.headers.get("Retry-After", "") if error.headers else ""
            if attempt + 1 < attempts and later.isdigit():
                time.sleep(min(int(later), 900))
                continue
        except OSError as error:
            failure = error
        if attempt + 1 < attempts:
            time.sleep(2 ** (attempt + 1))
    raise FetchError(f"{url}: {failure}")


def get_json(url):
    with open_url(url) as response:
        return json.load(response)


def hash_file(path, algorithm="sha256"):
    digest = hashlib.new(algorithm)
    with open(path, "rb") as file:
        while chunk := file.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def download(url, target, size, md5=None):
    """Write url to target, only if its size and (when published) MD5 match."""
    target.parent.mkdir(parents=True, exist_ok=True)
    part = target.with_name(target.name + ".part")
    try:
        with open_url(url) as response, open(part, "wb") as file:
            while chunk := response.read(1 << 20):
                file.write(chunk)
        if part.stat().st_size != size:
            raise FetchError(f"{url}: got {part.stat().st_size} bytes, expected {size}")
        if md5 and hash_file(part, "md5") != md5:
            raise FetchError(f"{url}: MD5 does not match the one the source publishes")
        part.replace(target)
    except OSError as error:
        raise FetchError(f"{url}: {error}") from error
    finally:
        part.unlink(missing_ok=True)


def output_names(asset):
    """Our map name -> file name, the same on every machine."""
    if asset["source"] == "polyhaven":
        return {m: f"{asset['id']}_{m}.{POLYHAVEN_MAPS[m][1]}" for m in asset["maps"]}
    return {m: f"{asset['id']}_{m}.png" for m in asset["maps"]}


def plan_polyhaven(asset):
    files = get_json(POLYHAVEN_FILES.format(id=asset["id"]))
    names = output_names(asset)
    plan = []
    for name in asset["maps"]:
        key, extension = POLYHAVEN_MAPS[name]
        try:
            entry = files[key][asset["resolution"]][extension]
        except KeyError:
            raise FetchError(f"{asset['id']}: no {key} map at {asset['resolution']} as {extension}")
        plan.append((names[name], entry))
    return plan


def plan_ambientcg(asset):
    attributes = f"{asset['resolution'].upper()}-PNG"
    reply = get_json(AMBIENTCG_ASSETS.format(id=asset["id"]))
    for found in reply["assets"]:
        if found["id"] == asset["id"]:
            for entry in found["downloads"]:
                if entry["attributes"] == attributes and entry["extension"] == "zip":
                    return entry
    raise FetchError(f"{asset['id']}: no {attributes} zip")


def extract_ambientcg(asset, archive, folder):
    """Extract only the maps we want, under names we choose."""
    prefix = f"{asset['id']}_{asset['resolution'].upper()}-PNG_"
    names = output_names(asset)
    try:
        with zipfile.ZipFile(archive) as bundle:
            members = set(bundle.namelist())
            for name in asset["maps"]:
                member = f"{prefix}{AMBIENTCG_MAPS[name]}.png"
                if member not in members:
                    raise FetchError(f"{asset['id']}: {member} is not in the zip")
                with bundle.open(member) as source, open(folder / names[name], "wb") as file:
                    while chunk := source.read(1 << 20):
                        file.write(chunk)
    except zipfile.BadZipFile as error:
        raise FetchError(f"{asset['id']}: {error}") from error


def planned_bytes(asset):
    if asset["source"] == "polyhaven":
        return sum(entry["size"] for _, entry in plan_polyhaven(asset))
    return plan_ambientcg(asset)["size"]


def local_hashes(asset, folder):
    """Hashes of the asset's files, or None if any of them is missing."""
    paths = [folder / name for name in output_names(asset).values()]
    if not all(path.is_file() for path in paths):
        return None
    return {path.name: hash_file(path) for path in sorted(paths)}


def fetch(asset, folder):
    folder.mkdir(parents=True, exist_ok=True)
    if asset["source"] == "polyhaven":
        for name, entry in plan_polyhaven(asset):
            download(entry["url"], folder / name, entry["size"], entry["md5"])
    else:
        entry = plan_ambientcg(asset)
        archive = folder / "download.zip"
        try:
            download(entry["url"], archive, entry["size"])
            extract_ambientcg(asset, archive, folder)
        finally:
            archive.unlink(missing_ok=True)


def lock_entry(asset, hashes):
    return {"resolution": asset["resolution"], "sha256": hashes}


def sync(asset, external, lock):
    """Bring one asset up to date. Returns "ok" or "downloaded"."""
    folder = external / "source" / asset["id"]
    locked = lock.get(asset["id"])
    # A deliberate manifest change (resolution or maps) invalidates the old lock.
    if locked and (locked["resolution"] != asset["resolution"]
                   or set(locked["sha256"]) != set(output_names(asset).values())):
        locked = None
    if locked and local_hashes(asset, folder) == locked["sha256"]:
        return "ok"
    # Files without a lock entry are of unknown origin, so they are fetched again.
    fetch(asset, folder)
    entry = lock_entry(asset, local_hashes(asset, folder))
    if locked and entry != locked:
        raise FetchError(f"{asset['id']}: the source now serves different files than "
                         "textures.lock.json records. Review them, then delete its lock entry.")
    lock[asset["id"]] = entry
    return "downloaded"


def verify(asset, external, lock):
    hashes = local_hashes(asset, external / "source" / asset["id"])
    if hashes is None:
        return "missing"
    return "ok" if lock.get(asset["id"]) == lock_entry(asset, hashes) else "MISMATCH"


def write_json(path, data):
    text = json.dumps(data, indent=2, sort_keys=True) + "\n"
    path.write_text(text, encoding="utf-8", newline="\n")


def license_table(assets):
    rows = ["| Asset | Source | Author | License | Biome or area | Intended use | Resolution | Looked at |",
            "|---|---|---|---|---|---|---|---|"]
    sources = {"polyhaven": "Poly Haven", "ambientcg": "ambientCG"}
    for a in assets:
        rows.append(f"| [{a['id']}]({a['page']}) | {sources[a['source']]} | {', '.join(a['authors'])} "
                    f"| {a['license']} | {a['biome']} | {a['use']} | {a['resolution'].upper()} "
                    f"| {a['inspected'] or 'Not yet'} |")
    return "\n".join(rows)


def with_license_table(text, assets):
    before, rest = text.split(TABLE_BEGIN)
    _, _, after = rest.partition(TABLE_END)  # later tables have their own markers
    return f"{before}{TABLE_BEGIN}\n{license_table(assets)}\n{TABLE_END}{after}"


def main(argv=None, external=EXTERNAL):
    parser = argparse.ArgumentParser(description="Download and verify external PBR textures.")
    parser.add_argument("ids", nargs="*", help="asset ids (default: all)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="look up download sizes only")
    mode.add_argument("--verify", action="store_true", help="check local files, no network")
    mode.add_argument("--licenses", action="store_true", help="refresh the ASSET_LICENSES.md table")
    args = parser.parse_args(argv)

    assets = json.loads((external / "textures.json").read_text(encoding="utf-8"))["assets"]
    if args.licenses:
        text = with_license_table(LICENSES.read_text(encoding="utf-8"), assets)
        LICENSES.write_text(text, encoding="utf-8", newline="\n")
        return 0

    unknown = set(args.ids) - {a["id"] for a in assets}
    if unknown:
        parser.error(f"not in the manifest: {', '.join(sorted(unknown))}")
    selected = [a for a in assets if not args.ids or a["id"] in args.ids]
    lock_path = external / "textures.lock.json"
    lock = json.loads(lock_path.read_text(encoding="utf-8")) if lock_path.exists() else {}
    # Sets that were taken out of the manifest must not linger in the lock file.
    lock = {id: entry for id, entry in lock.items() if id in {a["id"] for a in assets}}

    failures = total = 0
    for asset in selected:
        try:
            if args.dry_run:
                size = planned_bytes(asset)
                total += size
                status = f"{size / 1e6:.1f} MB"
            elif args.verify:
                status = verify(asset, external, lock)
                failures += status != "ok"
            else:
                status = sync(asset, external, lock)
                write_json(lock_path, lock)
        except FetchError as error:
            failures += 1
            status = f"FAILED: {error}"
        print(f"{asset['id']}: {status}", flush=True)
    if args.dry_run:
        print(f"Total download: {total / 1e9:.2f} GB")
    if failures:
        print(f"{failures} of {len(selected)} assets failed", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
