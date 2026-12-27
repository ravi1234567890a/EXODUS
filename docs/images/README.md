# Where the README pictures came from

All were rendered by the game's own code on 2026-12-26 from `main` at `e3792e0`
(`desert-planet.jpg` at `f9b262b`, `station.jpg` and `docked.jpg` at `cb3621d`), on Mesa's software Vulkan driver with
no GPU, at 1920x1080, then scaled to 1280x720 and saved as JPEG. Textures and models were the ones the Windows build of
that commit carries. None is generated or mocked up, and none says anything about frame rate.

## Staged shots

`exodus_shoot` (`tests/integration/shoot.cpp`, shots in `shots.inc`) loads the game's planet, sky, ship and play code
and puts the player or a camera where each shot asks. It does not play through the game, so some states are set
directly: `hover-bike.jpg` gives the player the bike, and `station.jpg` and `docked.jpg` set the flag that opens the
relay, 30 ferrite in the cargo hold and the debt, and put the ship beside the station.

```
cmake --preset linux-release
cmake --build --preset linux-release --target exodus_shoot
xvfb-run -a -s "-screen 0 1920x1080x24" build/linux-release/bin/exodus_shoot OUTDIR NAMES
```

`NAMES` is a comma-separated list from this table. Each picture takes a few minutes without a GPU.

| Picture | Name | Picture | Name |
|---|---|---|---|
| `landed.jpg` | `01-landed-hud` | `herd.jpg` | `08-herd` |
| `on-foot.jpg` | `22-walking-by-ship` | `planet.jpg` | `13-planet-from-space` |
| `scanning.jpg` | `04-scanning-mineral` | `mountains.jpg` | `15-mountains` |
| `hover-bike.jpg` | `26-hover-bike` | `desert.jpg` | `18-desert` |
| `flying.jpg` | `09-flying-low` | `snow.jpg` | `19-snow` |
| `cockpit.jpg` | `10-cockpit` | `sunset.jpg` | `20-sunset` |
| `wreck.jpg` | `05-wreck-bow` | `station.jpg` | `27-station` |
| `docked.jpg` | `31-docked` | `night.jpg` | `28-night` |

## The moon and the desert planet

`moon.jpg` and `desert-planet.jpg` are the game itself, started on that world. Put these two lines in `~/.local/share/Exodus/settings.ini`:

```
[debug]
start_on_moon = true
```

(`start_on_desert = true` for the desert planet.)

then run:

```
cmake --build --preset linux-release --target exodus
xvfb-run -a -s "-screen 0 1920x1080x24" build/linux-release/bin/Exodus --size 1920x1080 --frames 120 \
    --fixed-delta 0.05 --screenshot moon.png
```

`desert-planet.jpg`, `moon.jpg` and `station.jpg` were rendered again on 2026-12-26, with the outposts, traffic and
station lamps of `assets/places/places.ini`: the first two at 1280x720 by the game itself as above, the station by
`exodus_shoot` as `27-station`.

## The ice moon

`ice-moon.jpg` is the game itself at 960x540 with `debug.start_on_ice = 1` and `graphics.terrain_pixel_error = 4`,
rendered headless on the same software driver on 2026-12-27 (`--frames 620 --fixed-delta 0.01 --screenshot`), arriving
beside its outpost. The gas giant is in the sky there, above and outside this view.
