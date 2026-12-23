# Ecosystem

The animals of a planet. No GPU code: the output is a list of animals with positions and states, meshes made in code,
and footprints. `game/creature_view` draws them.

## Use

    auto bestiary = ecosystem::Bestiary::load("assets/ecosystem/earthlike.creatures");
    ecosystem::Ecosystem animals(surface, *bestiary);
    each frame: animals.update(seconds, {playerPosition, loudness, onFoot}, {sunDirection, storm});
    scanning:   ecosystem::Sighting s; if (animals.spot(eye, forward, range, cone, s)) ...
    story:      animals.addTrail("grazer", herdDirection, wreckDirection);
    events:     for (auto e : animals.takeEvents()) ...   // Alarm, Attack

A species' name is its scannable id in `game/data/discoveries.ini`. To scan: `animals.bestiary().species[s.species].name`
and `s.instance` go into `gameplay::ScanTarget`.

## Rules

- Where groups live, their size and their ids depend only on the planet seed, the data file and the cell.
- What animals are doing is not saved. A group that comes back to life starts again at its home.
- Behaviour advances in fixed steps of 1/30 s, so it does not depend on the frame rate.
- Grazers graze in herds by day and sleep at night. Burrowers dig in when approached. The night stalker comes out after
  dark or in storms, stalks a person on foot, rushes them and backs off; it flees from a ship.

## Not done

- No sound, no damage from an attack, no weather to set `storm`.
- Surfaces are plain colours: there is no sourced hide texture yet.
- No collision between animals and the player, rocks or trees.
- Animals do not swim or fly.
