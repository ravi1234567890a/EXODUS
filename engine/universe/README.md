# Universe: the star, the planets and their orbits

`generateSystem(seed, home)` builds a star system around the home planet the game already has. The home planet is kept
exactly as given; everything else follows from the seed.

| Body | What it gets |
|---|---|
| Star | Orange to yellow-white (4,600 to 7,000 K), with a name, size, light colour and mass |
| Inner planets | 1 or 2, scorched |
| Home | One moon, tidally locked |
| Next out | A barren planet with thin air and at most 6 m/s^2 of gravity: the desert world the game lands on |
| Next planet out | Always solid and landable, so there is somewhere near to fly on to |
| Further out | A gas giant (not landable), then up to two more planets, each ice or gas, with moons |
| Ice moon | The first gas giant's innermost moon has thin air: the frozen world the game lands on |

`StarSystem` answers where a body is (`state`), how its frame moves for `FrameTree` (`frameMotion`), where the sun is in
a surface's sky (`sunDirection`) and how bright it is (`sunlight`).

## The travel drive

`TravelDrive` (`travel.h`) carries a ship from above one body to 30 km above another. Its speed is half the distance to
the nearer end each second (at least 2 km/s), so the moon is under half a minute away and a planet under a minute. It goes
around the body it is leaving. Nothing in the game uses it yet.

## Choices

- **Orbits are computed, not simulated.** Any time gives an answer directly, so a save stores only the time.
- **No gravity between bodies.** Flight feels the pull of the body it is near.
- **Distances are about a tenth of real ones.** Home is 1.5e10 m from a Sun-like star,
  so a drive at 100,000 km/s reaches it in minutes. The star's size is scaled with it, so the Sun looks
  its real size.
- **A year is three weeks to three months** of real time, and a day on home is 24 hours, as the planet already says.
  The game will want a faster clock for day and night; that is a gameplay choice, made where the time is chosen.
- `orbit.cpp` has its own sine and cosine so that every compiler places bodies identically (`core/random.h`).

## In the game

`game/sky_view.*` runs the clock: a day takes 40 minutes of play (`game.day_minutes`) and the dead of night passes 8
times faster (`game.night_speed`). The game starts in mid-morning. The sun moves and takes a little of the star's colour,
the moon is drawn at its true place and size with craters and phases, and the other planets are points of light.

## Not done

The clock is not saved. Nights are nearly black until the renderer has night light, and there are no stars. Still needed:
a travel drive, and terrain for bodies that are not Earth-like.
