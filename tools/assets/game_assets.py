"""Downloads and builds the textures and models that the game loads, and no others.

    python tools/assets/game_assets.py                    # fetch and build into assets/
    python tools/assets/game_assets.py --copy-to FOLDER   # copy what was built beside the program
"""
import argparse
import json
import re
import shutil
import sys
from pathlib import Path

import fetch_textures as ft

ASSETS = ft.EXTERNAL.parent


def texture_ids(assets_dir=ASSETS):
    """The texture sets named by the materials of every terrain/*.biomes file and of the ship, wrecks and bike."""
    materials = {path.stem for path in (assets_dir / "materials").glob("craft_*.material")}
    for path in sorted((assets_dir / "terrain").glob("*.biomes")):
        materials.update(re.findall(r"^\s*(?:flat|steep)\s*=\s*(\S+)", path.read_text(encoding="utf-8"), re.M))
    ids = set()
    for name in materials:
        text = (assets_dir / "materials" / f"{name}.material").read_text(encoding="utf-8")
        ids.update(re.findall(r"=\s*textures/([^/\s]+)/\w+\.ktx2", text))
    return sorted(ids)


def model_ids(assets_dir=ASSETS):
    """The models that scatter/*.models draws the planet's objects with."""
    ids = set()
    for path in sorted((assets_dir / "scatter").glob("*.models")):
        for line in re.findall(r"^\s*models\s*=(.*)$", path.read_text(encoding="utf-8"), re.M):
            ids.update(name.strip() for name in line.split("#")[0].split(",") if name.strip())
    places = assets_dir / "places" / "places.ini"
    if places.is_file():  # props by name, of those that are downloaded rather than built by build_craft
        sourced = {a["id"] for a in json.loads((assets_dir / "external" / "models.json").read_text("utf-8"))["assets"]}
        for name in re.findall(r"^\s*prop\w*\s*=\s*(\S+)", places.read_text(encoding="utf-8"), re.M):
            if name in sourced:
                ids.add(name)
    return sorted(ids)


def build():
    # Imported here, because these need numpy and more, which --copy-to does not.
    import build_craft
    import build_creatures
    import build_models
    import build_textures
    import fetch_models
    import sounds

    for step, args in ((ft, texture_ids()), (build_textures, texture_ids()), (fetch_models, model_ids()),
                       (build_models, model_ids()), (build_craft, []), (build_creatures, []), (sounds, [])):
        status = step.main(args)
        if status:
            return status
    return 0


def copy_to(folder, assets_dir=ASSETS):
    for name in texture_ids(assets_dir):
        shutil.copytree(assets_dir / "textures" / name, folder / "textures" / name, dirs_exist_ok=True)
    shutil.copytree(assets_dir / "textures" / "models", folder / "textures" / "models", dirs_exist_ok=True)
    for name in ("models", "collision", "sounds", "voice", "places"):
        if (assets_dir / name).is_dir():
            shutil.copytree(assets_dir / name, folder / name, dirs_exist_ok=True)
    (folder / "materials").mkdir(parents=True, exist_ok=True)
    for path in (assets_dir / "materials").glob("*.material"):
        shutil.copy(path, folder / "materials")
    shutil.copy(assets_dir / "models_anchors.ini", folder)
    shutil.copy(assets_dir.parent / "ASSET_LICENSES.md", folder)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Fetch and build what the game loads.")
    parser.add_argument("--copy-to", type=Path, help="copy the built assets into this folder")
    args = parser.parse_args(argv)
    if args.copy_to:
        copy_to(args.copy_to)
        return 0
    if not texture_ids() or not model_ids():
        print("no biome names a texture, or no kind names a model", file=sys.stderr)
        return 1
    return build()


if __name__ == "__main__":
    sys.exit(main())
