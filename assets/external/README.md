# External textures

`textures.json` lists every texture set. The images themselves are not committed.

    python tools/assets/fetch_textures.py --dry-run
    python tools/assets/fetch_textures.py

Files land in `source/<id>/<id>_<map>.<ext>`. Commit `textures.lock.json` after a download: it holds
the SHA-256 of every file, and later downloads must match it. Poly Haven files are also checked
against the MD5 that Poly Haven publishes. ambientCG publishes no checksum, so its first download is
checked by size only.

## Why the images are not in Git

One copy of all the sets is over 1.5 GB. GitHub's free Git LFS allowance is 10 GiB of storage and
10 GiB of downloads a month for the whole account, so a handful of clones would use it up.

## Notes for the engine's importer

- Normal maps use the OpenGL convention (+Y up). Flip green if the renderer expects DirectX.
- `arm` is packed: R is ambient occlusion, G roughness, B metallic. Poly Haven sets use it, and
  ambientCG sets have separate files.
- `color` is sRGB. Every other map is linear.
- `tile_m` is the real-world width of one repeat in meters, or null where the source gives none.
  ambientCG does not state a unit; its values are read as centimeters.
- Sets with a `tile_m` of 15 or more are aerial captures for distant layers, not near ground.
- 2K over a 2 m repeat is about 1 mm per texel. At 2560x1600 with a 60 degree horizontal view, one
  pixel covers about 0.8 mm at 1.7 m, so 2K is close to one texel per pixel at eye height. The
  painted hull is 4K because the player sees it from closer.
- Estimated VRAM for one 2K set with mipmaps is 20 MB (BC7 color, BC5 normal, BC7 arm, BC4 height)
  and 78 MB at 4K.
