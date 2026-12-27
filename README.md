# EXODUS

A space exploration game for Windows on its own C++ engine, with no Unity, Unreal or Godot. You start parked on a
generated planet, fly, walk, scan and collect, pick your way through a wrecked freighter, deal with three factions,
climb to orbit and go on to the moon, a desert planet and an ice moon.

Code written by Claude. Directed and published by Ravi.

**Status: early, playable build.** It has never run on a real graphics card, so **no frame rate has been measured**.
Every picture on this page was rendered by the game on a software driver with no GPU
([how each one was made](docs/images/README.md)).

![The player's ship parked on the planet, with the game's on-screen display](docs/images/landed.jpg)

## Latest updates (2026-12-27)

- Music: three recordings for space, the ground and being chased, with long quiet between them and their own volume.
- The view dips on landing, shakes on a hard knock, widens on boost, and moves you in and out of the ship and onto the bike.
- On foot you hold a scanner, which rises and lights up while you scan.
- Menu clicks, grazing herds calling and a night hunter's growl.
- New display: compass, speed and height scales, and a pause menu on **Esc**.
- New sounds for landing gear, touchdown, crashes, the hover bike, birds, crickets and desert wind.
- The ship has new scanned textures: riveted blue plating, grey repair panels and chipped yellow trim.
- The station is solid.
- Minerals to collect on the moon and the desert planet, with station contracts for them.
- Less processor time spent each frame on plants, rocks and footprints (not yet measured on a gaming laptop).
- A station in orbit to fly to and dock at.
- A second world to land on: the desert planet.
- A third world to land on: the ice moon, with a gas giant in its sky.

## Pictures

| | |
|---|---|
| ![Out of the ship, on foot](docs/images/on-foot.jpg)<br>Out of the ship, on foot | ![Scanning a mineral](docs/images/scanning.jpg)<br>Scanning a mineral |
| ![Flying low](docs/images/flying.jpg)<br>Flying low | ![From the cockpit view](docs/images/cockpit.jpg)<br>From the cockpit view |
| ![The hover bike beside the ship](docs/images/hover-bike.jpg)<br>The hover bike beside the ship | ![A piece of the wrecked freighter](docs/images/wreck.jpg)<br>A piece of the wrecked freighter |
| ![Wildlife](docs/images/herd.jpg)<br>Wildlife | ![Night](docs/images/night.jpg)<br>Night |
| ![Flying up to the station](docs/images/station.jpg)<br>Flying up to Kestrel Relay | ![Docked at the station with its market open](docs/images/docked.jpg)<br>Docked, with the market open |
| ![Above the clouds with a low sun](docs/images/sunset.jpg)<br>Low sun above the clouds | ![Landed on the moon](docs/images/moon.jpg)<br>Landed on the moon |
| ![Landed on the desert planet](docs/images/desert-planet.jpg)<br>Landed on the desert planet | ![The planet from space](docs/images/planet.jpg)<br>The planet from space |
| ![Mountains](docs/images/mountains.jpg)<br>Mountains | ![Desert](docs/images/desert.jpg)<br>Desert |
| ![Snow](docs/images/snow.jpg)<br>Snow | ![Landed on the ice moon](docs/images/ice-moon.jpg)<br>Landed on the ice moon |
| ![The title screen](docs/images/title.jpg)<br>The title screen | ![A Warden, a patrol drone, beside a wreck](docs/images/warden.jpg)<br>A Warden beside a wreck |
| ![Scanning with the hand scanner](docs/images/scanner.jpg)<br>The hand scanner | |
| ![The ship with its new textures](docs/images/ship.jpg)<br>The ship's new textures | ![The pause menu](docs/images/menu.jpg)<br>The pause menu |

## Get and run it on Windows

You need a 64-bit Windows PC, a processor with AVX2 (2013 or later) and a graphics driver with Vulkan 1.3.

1. Sign in to GitHub and open [the builds of `main`](https://github.com/ravi1234567890a/EXODUS/actions/workflows/build.yml?query=branch%3Amain).
2. Open the newest run that passed and download the `exodus-windows` file at the bottom of the page (about 500 MB).
3. Extract the whole zip. Do not run the game from inside it.
4. Open `bin\Release` and double-click `Exodus.exe`. The program is not signed, so if Windows says it protected your
   PC, choose **More info**, then **Run anyway**.

If it closes at once, update the graphics driver. The log is at `%LOCALAPPDATA%\Exodus\logs\EXODUS.log`.

The game opens on a title screen. It saves by itself every few minutes, when an objective is done and when you quit;
**F6** saves and **F9** loads at any time.

## What to do

The display says what comes next and marks where to go. Take off and land, get out, scan and collect minerals, repair
your scanner, follow the herd to the first wreck, visit all three, fit the engine core and fly to orbit. Once the story on the
first planet is done you can dock at Kestrel Relay, a station in orbit above the landing area, to sell what you dug up,
take contracts, buy a different ship and pay off your debt. With the debt paid, people at the station will join your crew. From above the air press **J** to travel to
the moon, or **N** first to choose the desert planet or the ice moon.

## Controls and the display

The in-game display has a compass strip with a tick for each marked place, speed and height scales either side of the ship, your objective, money and cargo, and the radio offers on the right. The main controls show in the bottom right corner for a while (H shows them all), and Esc opens a pause menu with the radio log, the full list, settings, save, load and quit. Money, factions and wreck markers appear once the story has brought them up.

| Flying | |
|---|---|
| Space / Left Ctrl | Up / down |
| W / S, X | More / less throttle, stop |
| A / D, Q / E | Slide left and right, roll |
| Arrow keys, or left click then mouse | Pitch and turn |
| Esc | Pause menu (also frees the mouse) |
| Right mouse (hold) | Look around |
| Left Shift, G, Z, C | Boost, landing gear, flight assist, view |
| B | Get out, when landed |
| V | Dock at the station, or cast off |
| J, N | Travel to another world from above the air, choose which one |

| On foot | |
|---|---|
| W A S D, Left Shift, Space | Walk, run, jump |
| F (hold) | Scan |
| R | Collect |
| V | Use something in a wreck |
| T | Repair or fit, next to the ship |
| B | Board the ship, or ride the hover bike |

On the hover bike, **W / S** go and brake, **A / D** steer, **Space** hops and **B** gets off when slow. Number keys
answer offers and use the radio. **F2** is a free camera for debugging and **F1** shows developer panels.

## What works today

- A generated planet drawn from orbit down to the ground, with biomes, oceans, rocks, plants and animals. Clouds shade
  the ground, grass and leaves move in the wind, and the grazing herds are textured, animated deer.
- Flying, landing, walking and a hover bike that you repair yourself. With the engine core fitted, holding Space takes
  you from the ground to open space in a little over two minutes.
- Day and night, with a lit night and stars, also on the way between worlds. A suit lamp comes on by itself at night
  and inside the wrecks.
- Scanning and collecting, a short story across three wrecks, three factions with standing, jobs and Wardens who hunt
  you.
- Each mineral has its own shape and colour (rust heaps, crystal clusters, metal plates, salt blocks), built from
  scanned real surfaces. The one you aim at lights up.
- A solid station in orbit that you fly to and dock at from below, with a market, a contract board and your debt. Hitting
  it faster than 10 m/s damages the ship.
- A shipyard at the station that sells two more ships: the Mule with a big hold, and the faster Dart.
- Four people who can join your crew once the debt is paid, each with their own price and a perk: longer scans, a faster ship, losing the Wardens sooner, or more room in the hold.
- Trips with the travel drive to the moon, to a desert planet with thin air, dunes and canyons, and to an ice moon with
  snowfields, cracked frozen seas, bare mountains and a gas giant in its sky, and home again.
- A title screen, settings (volume, music, mouse speed, field of view, camera motion, inverted look), saving by itself, and a log of every
  radio call.
- Wardens are patrol drones that sound an alert, salvage crates are real crates, and each wreck has a flashing distress
  mast until you have searched it.
- A ship, wrecks, hover bike and station surfaced with scanned CC0 textures; none is generated.
- Sound (see below).
- Each place is its own: freighters and small craft cross the sky, seeds drift over the home planet by day with
  fireflies after dark, sand blows across the desert, the moon is silent except for your breathing, and the station has
  lamps and craft circling it. The moon and the desert planet each have outposts to walk round: a survey camp nobody
  came back to, and a water station with a mast, lamps and stores. The travel drive sets you down beside one.
  All of it is set in [assets/places/places.ini](assets/places/places.ini).

## What does not work yet, or has not been checked

- **Performance on a graphics card is unknown.** The goal is 60 frames a second at 2560x1600 on an RTX 5060 laptop.
  [PERFORMANCE.md](PERFORMANCE.md) explains how to measure it.
- Nobody has played it on a graphics card. It was played with keyboard and mouse input on a software renderer: the
  home planet story to orbit, and trips to the moon and the desert planet (not yet the ice moon or the shipyard). Automated scripts also play the story, partly
  moving between places with a debug camera.
- The sound has not been listened to and gamepads have not been tested.
- The outposts have nobody in them and nothing to do yet. The craft in the sky cannot be flown to or hit, and the ship
  passes through outpost buildings (a walker does not).
- The moon, the desert planet and the ice moon have minerals to collect, but no story, plants or wildlife. Nobody has collected
  there in the running game yet.
- The ship does not collide with wrecks.
- The deer have no true walking animation yet (a step is a toned-down run), and the smaller animals are still simple
  shapes.
- Nobody speaks yet. The radio lines play recordings when there are some ([docs/NARRATION.md](docs/NARRATION.md)).
- Terrain takes some seconds to sharpen, especially after moving fast.
- Saves from older builds may not load correctly.

Planned: living cities, starting with a desert port town where every resident has a name, routine and story. None of
it is built yet.

More is listed in [KNOWN_ISSUES.md](KNOWN_ISSUES.md), and [ROADMAP.md](ROADMAP.md) says what comes next.

## Settings

Create `%LOCALAPPDATA%\Exodus\settings.ini` with any of these:

```
[window]
fullscreen = true
[audio]
volume = 0.8
[input]
mouse_speed = 1.0
invert_look = false
[graphics]
clouds = true
ambient_occlusion = true
anti_aliasing = true
```

## Build from source

On Windows you need Visual Studio 2022 (C++ workload), CMake 3.25 or newer, the [Vulkan SDK](https://vulkan.lunarg.com)
and Python 3.

```
pip install -r tools/assets/requirements.txt
python tools/assets/game_assets.py
cmake --preset windows
cmake --build --preset windows-release
build\windows\bin\Release\Exodus.exe
```

The second line downloads about 1.5 GB of textures and models, which are not stored in Git, and builds them. Without
them the planet is drawn in plain colours. Linux builds are used for development and tests; see
[CONTRIBUTING.md](CONTRIBUTING.md).

To measure frame times, run `Exodus.exe --size 2560x1600 --frames 2000 --no-vsync --benchmark result.csv`. The file lists the average time of each graphics pass and of the main thread's main steps ([PERFORMANCE.md](PERFORMANCE.md)).

## Run the tests

On Linux, with the packages listed in [CONTRIBUTING.md](CONTRIBUTING.md):

```
cmake --preset linux-release
cmake --build --preset linux-release -j8
ctest --test-dir build/linux-release --parallel 4 --timeout 200 --output-on-failure
```

The full run has 51 tests and took about 20 minutes on a 4-core machine. [TESTING.md](TESTING.md) says what each test covers, what it needs (several need a
Vulkan 1.3 driver, which can be Mesa's CPU driver), how to run them on Windows, and what the tests cannot show.

## Missions and jobs

- **Story:** the first planet's three wrecks can be visited in any order, then you fly to orbit and answer an offer. The scanner is repaired and the engine core and hover bike fitted on the way.
- **Scanning and collecting:** hold F to scan, R to collect. Repairs need what you collect.
- **Factions and wanted level:** Haulers, Cutters and Firstborn treat you by your standing with them. Wardens chase harder as your wanted level rises. After a guard catches you, you have 15 seconds to get clear before anything looks again.
- **Repeatable jobs:** taken at your ship, paid when you come back to it, part of the pay going to your debt.
- **Other worlds:** the moon has ilmenite and impact glass, the desert planet red rock salt and sunstone, the ice moon methane clathrate and cryolite. The station buys all six, and always lists one contract for one of them.
- **Crew:** once you owe nothing, ask Nim, Oza, Vey or Brann at the station's shipyard. Each wants something first, and they stay with you after that.

Missions, items and prices are plain text in `game/data/*.ini`.

## Sound

The ship, hover bike, footsteps, scanner and wind are heard, as are the landing gear, touchdown and hard impacts. The menu clicks, grazing herds call and a night hunter growls when it closes in. Music plays on the title screen, in space, now and then on a world, and while the Wardens are after you. The home planet has birds by day and crickets by night, the desert planet its own wind, and space is silent. All are real recordings, credited in [ASSET_LICENSES.md](ASSET_LICENSES.md); `python tools/assets/game_assets.py` fetches them. Volume and music have their own settings in the pause menu. Set Camera motion to 0 there to keep the view still.

Each place adds its own: breathing in the suit where there is no air, machinery at an outpost, a hum and signal chirps
near the station, and the roar of a craft going over where there is air to carry it.

## Documents

| | |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | How the engine is put together, and why |
| [docs/TRACKER.md](docs/TRACKER.md) | Who owns what, dependencies and status |
| [ROADMAP.md](ROADMAP.md) | Phases and their exit conditions |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Building, conventions, keeping this page current |
| [TESTING.md](TESTING.md) | What is tested, and what the tests cannot show |
| [PERFORMANCE.md](PERFORMANCE.md) | Targets and how to measure |
| [KNOWN_ISSUES.md](KNOWN_ISSUES.md) | Current limitations |
| [ASSET_LICENSES.md](ASSET_LICENSES.md) | External textures, models and sounds, and their licences |
| [third_party/README.md](third_party/README.md) | Libraries and their licences |

## License

The EXODUS source code is released under the [MIT License](LICENSE). Textures, models, sounds and libraries from
elsewhere keep their own licences, listed in [ASSET_LICENSES.md](ASSET_LICENSES.md) and
[third_party/README.md](third_party/README.md).
