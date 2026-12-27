# Spaceflight

`engine/physics` is one rigid body, a planet's gravity and air, and contact with its terrain. `game/flight` is the ship:
how it flies, lands, takes off and breaks, its camera and its controls. Neither touches a window or a GPU.

In the game the ship starts parked on the planet (`game/ship_mode.cpp`). F2 (gamepad Back) switches to the free camera,
which freezes the ship. Click to steer with the mouse, Esc frees the pointer. The ship starts damaged, without its
engine core, until the missions fit it; set `game.engine_core = 1` in `settings.ini` to have it from the start.

## How it flies

- Assisted (the default): the throttle sets a share of a speed limit that rises with height, 150 m/s at the ground to
  4500 m/s high up. With no input the ship holds still. It never sinks faster than the ground below allows.
- Assist off (Z): the controls are the engines. Gravity and air do the rest.
- Assisted flight does not fly into hills: opening the throttle lifts off first, and at speed the ship climbs for
  the ground ahead. It also watches about 2 km ahead and eases off the speed where the ground rises faster than it
  can climb, boost or not. Holding down at speed skims lower; slow down to land.
- Without the engine core the drive cannot lift the ship past 2 km of ground clearance or 250 m/s level speed.
- "Orbit" means above the atmosphere, not a real orbit: arcade-style, as in No Man's Sky.
- The simulation runs in the planet's inertial frame high up and in its rotating surface frame near the ground.
- A landed ship sleeps, so it cannot creep while the player is away.

## Between bodies

J (gamepad D-pad up) engages the travel drive. It is set for the moon from home, and for home from anywhere else; N
(D-pad down) chooses another world. It needs the engine core and open space above the air (above the mountains where
there is none). The flight takes under a minute, and lets go 10 km over the other body with the ship level and at rest.
A save says which body it was made on.

There are three worlds to go to. The moon is airless and cratered. The next planet out is a rust-red desert with thin
air (engine/planet/desert_surface.h): dunes, mesas, canyons, salt flats and loose rock. The innermost moon of the gas giant further out is a frozen world with thin air
(engine/planet/ice_surface.h): snowfields, frozen seas broken by cracks, and bare mountain ranges, with the giant in
its sky. All three have minerals to collect. None has open water, plants, animals or any of the story yet.

## The station

Kestrel Relay hangs 80 km above the landing area, still over the ground. Its market, job board and debt payments are
only open in its berth, under the docking arm, and only once the story planet is done; a wanted ship is turned away.
Within 150 m of the berth and below 40 m/s, `V` (gamepad left stick click) docks; `V` again casts off. Assisted flight
slows down on the way in when heading for the berth (`station.h`). `tests/integration/station_visit.cpp` docks, sells,
takes a contract and leaves.

Choices: it does not orbit, so that finding it is easy; docking is a key press and not a manoeuvre; the radio no longer
reaches the market from orbit, so that the flight there matters.

The structure is solid to the ship (`assets/collision/station.ini`): hitting it faster than 10 m/s damages the hull.
All of it is above the berth, so the way in from the sides and below is open.

## Ships

The station's shipyard sells two more ships (`game/data/ships.ini`): the Mule (twice the hold, slower, tougher) from the
Haulers, and the Dart (faster, weaker, small hold) from the Cutters once they stop distrusting the player. Owned ships
can be changed there for free. A newly bought one is whole; changing back and forth keeps the damage.

Choices: the three share one frame, so contact points, the walker's collision boxes and the hatch are the same.

## Controls

| | Keyboard and mouse | Gamepad |
|---|---|---|
| Throttle / stop | W, S / X | left stick / B |
| Strafe | A, D | left stick |
| Up, down | Space, Left Ctrl | triggers |
| Pitch, yaw | mouse, arrows | right stick |
| Roll | Q, E | shoulders |
| Boost / gear / assist / view | Shift / G / Z / C | |
| Look around | hold right mouse button | |

Rebind any `ship.*` action under `[bindings]` in `settings.ini`.

## Decisions

- **No physics library.** The ship is one body against a height function. Jolt has no height-function shape, so it
  would need a collision mesh streamed under the ship. Revisit when hulls must hit wrecks, bases or other ships. The
  state is a plain `KinematicState`, so a swap stays local.
- **Simulation is not bit-exact across machines**, unlike generation: it uses `std::sin` and `exp`. Saves store the
  ship's state, not inputs.

## Not done

- Lakes and rivers: contact uses the sea level until `SurfaceSample::waterElevation` lands.
- Water is a solid surface you cannot step out onto.
- The hull is a stand-in shape until `ship.emodel` is on main. Tuning numbers have not been play-tested.
- Terrain avoidance looks along the current velocity, so a cliff face met at full speed can still be hit.
- Rocks and plants have no collision.

## On foot

`walker.h` is the player outside the ship: walking, running, jumping and wading on the terrain in the surface frame,
stopped by upright cylinders (scatter kinds marked `solid` in `assets/scatter/earthlike.models`). The ship is solid
through its boxes in `assets/collision/ship.ini`, the gear's only while it is down; without the built model it is a row
of cylinders, which the bike always uses.
B (gamepad Start) gets out of a landed ship and back in beside the hatch. The `foot.*` actions of gameplay work
whenever the player is not at the ship's controls, and saves record whether the player was on foot.
A wrecked ship is replaced, parked near the wreck, after a few seconds.
The wrecks are solid to the walker (`Hull`, from the boxes in `assets/collision`): walls stop them, decks carry them.
The ship does not collide with wrecks yet.

## The hover bike

`bike.h` is the bike repaired from the Bow (recipe "Repair the hover bike"). It appears to the left of the ship once
owned and is saved where it is left. `B` gets on within 3 m and off below 8 m/s. `W`/`S` go and brake or reverse,
`A`/`D` steer, `Space` hops. The camera follows behind.

Choices, for the reasons given:

- Handling is the old `simple-drive-` speeder with the faults named in its audit fixed, as the design asks.
- Top speed is 45 m/s, below the old 65, because this ground has rocks and no road.
- No boost and no skimming over deep water: the design lists both as later upgrades. It crosses 1.2 m of water.
- While riding, scan, collect, use and repair are off; get off first.
- A bike left far behind stays there and has a marker on the display. Carrying it in the ship is not in the design.
