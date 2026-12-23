"""Downloads and builds the texture sets that the planet's biomes use, and no others.

    python tools/assets/biome_textures.py          # fetch and build
    python tools/assets/biome_textures.py --list   # only print their ids
"""
import argparse
import re
import sys

import fetch_textures as ft

ASSETS = ft.EXTERNAL.parent


def texture_ids(assets_dir=ASSETS):
    """The texture sets named by the materials of every terrain/*.biomes file."""
    materials = set()
    for path in sorted((assets_dir / "terrain").glob("*.biomes")):
        materials.update(re.findall(r"^\s*(?:flat|steep)\s*=\s*(\S+)", path.read_text(encoding="utf-8"), re.M))
    # The wrecks are made of the craft materials (tools/assets/build_craft.py).
    materials.update(path.stem for path in (assets_dir / "materials").glob("craft_*.material"))
    ids = set()
    for name in materials:
        text = (assets_dir / "materials" / f"{name}.material").read_text(encoding="utf-8")
        ids.update(re.findall(r"=\s*textures/([^/\s]+)/\w+\.ktx2", text))
    return sorted(ids)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Fetch and build the planet's textures.")
    parser.add_argument("--list", action="store_true", help="only print the set ids")
    args = parser.parse_args(argv)
    ids = texture_ids()
    if args.list:
        print("\n".join(ids))
        return 0
    if not ids:
        print("no biome names a texture", file=sys.stderr)
        return 1
    import build_textures  # needs numpy and etcpak; --list does not

    return ft.main(ids) or build_textures.main(ids)


if __name__ == "__main__":
    sys.exit(main())
