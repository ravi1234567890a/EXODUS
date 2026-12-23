# Universe: the star, the planets and their orbits

`generateSystem(seed, home)` builds a star system around the home planet the game already has. The home planet is kept
exactly as given; everything else follows from the seed.

| Body | What it gets |
|---|---|
| Star | Orange to yellow-white (4,600 to 7,000 K), with a name, size, light colour and mass |
| Inner planets | 1 or 2, scorched |
| Home | One moon, tidally locked |
| Next planet out | Always solid and landable, so there is somewhere near to fly on to |
| Further out | A gas giant (not landable), then up to two more planets, each ice or gas, with moons |

`StarSystem` answers where a body is (`state`), how its frame moves for `FrameTree` (`frameMotion`), where the sun is in
a surface's sky (`sunDirection`) and how bright it is (`sunlight`).

## Choices

- **Orbits are computed, not simulated.** Any time gives an answer directly, so a save stores only the time.
- **No gravity between bodies.** Flight feels the pull of the body it is near.
- **Distances are about a tenth of real ones.** Home is 1.5e10 m from a Sun-like star,
  so a drive at 100,000 km/s reaches it in minutes. The star's size is scaled with it, so the Sun looks
  its real size.
- **A year is three weeks to three months** of real time, and a day on home is 24 hours, as the planet already says.
  The game will want a faster clock for day and night; that is a gameplay choice, made where the time is chosen.
- `orbit.cpp` has its own sine and cosine so that every compiler places bodies identically (`core/random.h`).

## Not done

Nothing in the game uses this yet. Still needed: a moving sun and sky in the game, the other bodies drawn in the sky, a
travel drive, and terrain for bodies that are not Earth-like.
