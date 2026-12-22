# Audit of `simple-drive-` for reusable systems

- **Audited:** `ravi1234567890a/simple-drive-`, `main` at `3f108a5` and the unmerged branch `claude/project-thread-2tgc44` at `ecb9732` (pull request 1, career and saves). There are no other branches with their own work.
- **Status:** every decision here is a **recommendation**. Nothing has been ported yet. `simple-drive-` was not changed.
- **References:** `src/…` paths are in `simple-drive-` at the commits above.

## 1. Summary

The project is **Speeder Roads**, a browser hover-speeder game written in JavaScript on Three.js 0.187 and WebGL: 4,156 lines in 21 source files, plus asset scripts. It is well-tuned and it runs, but it is a flat-world driving game tied to one renderer. It has **no spaceflight, spherical terrain, scanning, inventory or on-foot play**.

Its value to ASTRAEUS is in tuned numbers and a few algorithms. No engine code, coordinate system or renderer should come across.

| System | Decision | Main reason |
|---|---|---|
| Random numbers and hashing | **Rewrite** | 32-bit seeds, related seeds produce related worlds |
| 2D simplex noise | **Rewrite** as 3D | Repeats exactly every 209 units; 2D cannot cover a sphere |
| fBm and ridged fractals | **Port** | Correct, small, good crest rounding |
| Five biome height recipes | **Port the recipes**, on new noise | Tuned shapes; must be re-based on sphere direction |
| Terrain chunks and LOD | **Rewrite** | Flat fixed grid; four levels; not usable on a sphere |
| Time-budgeted job scheduling | **Rewrite**, keep the policy | Single-threaded generators; the priority order is good |
| Scenery placement | **Port the rules, rewrite the code** | Good filters; results depend on graphics quality |
| Coordinates and world representation | **Discard** | Planar, "up" is always +Y, 32-bit positions in shaders |
| Road spline and terrain flattening | **Port later**, if surface roads are wanted | Deterministic and robust, but not in the first milestone |
| Hover-vehicle handling | **Port**, with fixes | Good feel; two defects to fix |
| Autopilot, traffic, air lanes | **Discard** for now | Depend entirely on the road |
| Chase camera | **Port the ideas** | Framerate-independent smoothing; assumes +Y up |
| Terrain material blending | **Port the ideas** | Solid tiling and slope logic; albedo-only lighting |
| Aerial haze, sky, water, post | **Discard** | Tuned approximations; the directive requires real techniques |
| Grass on a scrolling height grid | **Port the technique** | Efficient; moves naturally to compute |
| Baked-pose animated crowds | **Port the technique** | Cheap crowds; adequate for distant creatures only |
| Herd behaviour | **Port the rules** | Simple and convincing |
| City generator | **Discard** for now | Outside the first milestone |
| Weather particles | **Port the technique** | Camera-wrapped volume is standard and correct |
| Audio layering | **Port the design** | Good ambience model; Web Audio code does not transfer |
| Asset loader | **Discard** | Browser-specific; its colour-matching idea is worth keeping |
| Asset files | **Do not reuse as they are** | 1K, 8-bit, albedo only; re-source at full quality |
| Save file format | **Port** | Checksum, backup, versioning; tested |
| Progression rules | **Port the structure later** | Clean and tested; content is about driving |
| Input | **Discard** | Browser events; the dead zones are noted below |

## 2. How this was checked

I read all the source, then ran it from a separate copy.

- **Terrain, road and vehicle code** ran unmodified in Node on the audit machine (4 CPU cores, Linux). Timings are for JavaScript there and only show relative cost. They say nothing about C++ or Ravi's laptop.
- **The full game** ran in headless Chromium with software rendering at 1280×800 on High, one seed, all five planets. All five loaded and rode without page errors from the game. **Frame rate was not measured**, because there is no GPU here.
- **The career branch's tests** were run: 16 of 16 pass. `main` has no tests.
- Points marked *(by reading)* come from the code and were not reproduced at run time.

Scene cost on High, one frame per planet, with every wanted chunk built:

| Planet | Draw calls | Triangles | Chunks |
|---|---|---|---|
| Tashari (desert) | 374 | 2.01 M | 212 |
| Verdaan (forest) | 508 | 1.95 M | 214 |
| Kryos (snow) | 365 | 1.29 M | 210 |
| Ashfall (volcanic) | 245 | 1.29 M | 210 |
| Coralline (salt flats) | 290 | 1.74 M | 214 |

Counts include the shadow and post passes.

## 3. Random numbers and noise

### 3.1 Seeds and hashing: rewrite

`src/noise.js:3-22` has `mulberry32` (sequential generator), `hashStr` (32-bit FNV-1a) and `hash2` (hash of two integers and a seed).

- They are correct and deterministic, and `hash2` had no collisions over a 400×400 grid.
- `hash2` combines its inputs linearly before mixing: `h = x·374761393 + z·668265263 + seed·982451653`. **Changing the seed therefore only shifts the pattern.** I confirmed `hash2(x, z, s+1) = hash2(x+1280544, z−2197, s)`.
- World seeds are reduced to one million values, plus 7 per planet index (`src/main.js`, `seedNum` and `buildWorld`). Fields use nearby seeds (`seed`, `seed+77`, `seed+1013`), so one world's mask field is another world's height field.

**Recommendation:** use a 64-bit universe seed. Derive each child seed by hashing the parent seed, a type tag and an index with a full-avalanche 64-bit mixer. Never add small offsets to a seed.

### 3.2 Simplex noise: rewrite in 3D

`src/noise.js:28-58` is standard 2D simplex noise: a seeded 256-entry permutation, 12 gradients, scale 70.

- Measured over 2 million samples: range −0.998 to 0.998, mean 0.00001, RMS 0.437.
- **It repeats exactly.** The lattice index is masked with `& 255`, giving a period vector of (201.90, −54.10), length 209.0 units. The finest terrain detail (frequency 0.11 per metre) therefore repeats every 1.9 km, and the 0.018 layer every 11.6 km.
- The four diagonal gradients use 0.7 rather than 1 and have a different length from the other diagonals, so there is a slight directional bias.

**Recommendation:** implement 3D gradient noise with a hashed lattice (no small permutation table) and analytic derivatives, in matching C++ and shader versions. Evaluate it on the unit direction multiplied by planet radius. That removes seams and pole distortion.

**Range caution:** thresholds in section 4 assume this noise's distribution. If the new noise has a different RMS, rescale it to about 0.44 or retune the `smoothstep` limits.

### 3.3 Fractals: port

`src/noise.js:59-73`, defaults lacunarity 2.0 and gain 0.5:

```
fbm(p, oct):
  sum a·noise(p·f); a *= gain; f *= lac; divide by the sum of a

ridged(p, oct):
  w = 1
  each octave:
    v = 1 − sqrt(noise² + 0.006)     // 0.006 rounds the crest
    v = v² · w
    w = min(1, 1.6·v)                // detail only on ridges
    sum += a·v; norm += a; a *= gain; f *= lac
  return sum / norm                  // about 0 to 1
```

The rounded crest avoids the knife-edge ridges of plain ridged noise and is worth keeping. When porting, add a per-octave rotation or offset, because every octave here is centred on the same origin.

`smoothstep(a, b, x)` is the usual cubic with clamping. **Some calls pass a > b** to get a falling ramp (`src/road.js:69`); the C++ version must allow that.

## 4. Terrain height recipes: port the shapes

`src/biomes.js:145-205`. `n` is noise with the world seed and `m` a second, independent field. Coordinates and results are in metres. `ss` is `smoothstep`.

Shared ground detail:

```
bumps(x, z, a) = a · (0.35 + 0.65·ss(−0.3, 0.5, m(0.004x + 9, 0.004z)))
               · ( n(0.018x + 31, 0.018z)
                 + 0.45·n(0.041x, 0.041z + 17)
                 + 0.16·n(0.11x, 0.11z) )
```

**Desert** (warped dunes, ragged mesas)

```
w  = 140·n.fbm(0.0009x, 0.0009z, 2)
h  = 14·(1 − |n(0.0032(x+w), 0.0015(z−w))|)^2.4
h += 28·n.fbm(0.0006x + 50, 0.0006z, 3) + 18
mm = m.fbm(0.0011x + 300, 0.0011z − 120, 4) + 0.022·m(0.013x, 0.013z) + 0.009·m(0.034x, 0.034z)
t  = ss(0.24, 0.33, mm)
h  = h·(1 − 0.5t) + t·(62 + 26·m(0.002x, 0.002z))      // only where t > 0
H  = h + bumps(1.5 + 3t)
mask = ss(0.12, 0.30, m.fbm(0.0011x + 300, 0.0011z − 120, 4))
```

**Forest** (water level 0)

```
H = 52·n.fbm(0.0011x, 0.0011z, 5) + 9 + 9·n.ridged(0.0035x, 0.0035z, 3) + bumps(1.9)
mask (tree cover) = ss(−0.3, 0.12, m.fbm(0.0021x + 77, 0.0021z, 3))
```

**Ice** (frozen-lake level 0)

```
k = ss(0.08, 0.45, m.fbm(0.00045x + 11, 0.00045z, 3))
H = 11·n.fbm(0.0014x, 0.0014z, 4) + 3 + 240·k·n.ridged(0.002x, 0.002z, 5) + bumps(1.1 + 5k)
mask = k
```

**Volcanic** (lava level −7)

```
k = ss(−0.25, 0.35, m.fbm(0.0006x, 0.0006z, 2))
H = 42·n.fbm(0.0012x, 0.0012z, 5) + 75·k·n.ridged(0.0028x + 40, 0.0028z, 5) − 3 + bumps(1.7 + 2.5k)
mask = k
```

**Salt flats** (isolated mountains on flats)

```
k = ss(0.32, 0.60, m.fbm(0.00038x, 0.00038z, 3))
H = 2.4·n.fbm(0.0018x, 0.0018z, 4) + bumps(0.55) + 230·k·n.ridged(0.0017x, 0.0017z, 5) + bumps(4k)
mask = k
```

Measured over 60,000 points and six seeds in a 40 km square:

| Recipe | Min | Median | 95% | Max | Median slope | 95% slope | Below liquid | Cost per sample |
|---|---|---|---|---|---|---|---|---|
| Desert | −4.7 m | 26.3 | 79.5 | 107.9 | 9.4° | 51.1° | none | 588 ns |
| Forest | −30.1 m | 12.1 | 34.3 | 54.3 | 11.8° | 23.9° | 20.9% | 443 ns |
| Ice | −6.2 m | 5.2 | 98.2 | 205.6 | 5.6° | 60.0° | 11.6% | 426 ns |
| Volcanic | −36.9 m | 5.6 | 40.1 | 82.3 | 15.1° | 48.0° | 20.3% | 547 ns |
| Salt flats | −2.3 m | 0.1 | 30.8 | 187.9 | 1.7° | 30.2° | none | 411 ns |

**What to keep:** domain warping for dunes, low-frequency masks that switch mountains on, ridged detail multiplied by the mask, patchy small bumps, and the ragged threshold for cliff lines.

**What is missing for a planet:**

- Relief is only about 100 to 240 m, which will look smooth from orbit. Add continental and mountain-range layers above these frequencies.
- Each world has a single recipe. Multiple biomes need a climate map (temperature, moisture, height) and blended recipes.
- There are no craters, erosion, rivers, overhangs or caves.
- Cliffs are steep height-field slopes, up to about 84°, so textures and triangles stretch there.

Reference values from the original for checking a port of the 2D version (seed 12345):

```
noise(0.1, 0.2) = −0.294667501013        noise(1.5, −2.25) = −0.052253718775
noise(−7.3, 4.4) = −0.102320109018       noise(123.456, −654.321) = −0.692666160773
fbm(1.5, −2.25, 5) = 0.047543040575      ridged(1.5, −2.25, 5) = 0.702525453089

H at          (0, 0)       (1000, −2000)   (−54321, 12345)
desert        29.974612    23.771351       29.450415
forest        19.156070    17.811108        5.694981
ice            4.445252     7.039226        0.390358
volcanic       7.983066    10.409854       45.331811
salt flats     0.722626    25.342740        0.295473
```

## 5. Chunks, LOD and streaming: rewrite

`src/world.js:82-250`.

- The world is a grid of 256 m chunks. The level comes from distance alone, with four fixed levels. On High: up to 300 m, 760 m, 1,400 m, then 1,900 m, with 128, 64, 32 and 16 segments per side, so 2 m vertex spacing at best.
- Cracks between levels are hidden with skirts `1.5 × spacing + 3 m` deep. There is no morphing, so level changes pop.
- Heights are sampled with a one-cell border so that normals match across chunks of the same level. Keep this.
- Work runs as generator functions inside a per-frame time budget of 4 to 7 ms on the main thread.

Build time for one chunk in the browser, from the run described in section 2:

| | 128 segments | 64 | 32 | 16 |
|---|---|---|---|---|
| Total | 19 to 25 ms | 5 to 6 ms | 2 to 3 ms | about 1 ms |
| Longest single step | 1.1 to 2.1 ms | up to 1.2 ms | up to 0.5 ms | up to 0.2 ms |

**Why rewrite:** a sphere needs a quadtree on each cube face, with levels from the whole planet down to sub-metre, chosen by screen-space error. Generation belongs on worker threads or in compute.

**Policies worth keeping:**

1. Priority is distance in metres, lowest first: −400 for a chunk with nothing to show, +60 for near scenery, +150 for far scenery.
2. The old mesh stays visible until its replacement is ready.
3. Scenery loads in separate layers. On High, near loads within 300 m and unloads beyond 380 m; mid loads within 820 m and unloads beyond 940 m; far covers 95% of the view distance. Chunks unload 200 m past the view distance. The gaps prevent repeated loading at a boundary.
4. Terrain edits mark a rectangle as out of date and rebuild only the chunks it touches.

**Defects not to copy:**

- **Texture seams every 4,096 m.** Texture coordinates wrap at 4,096 m (`src/world.js:14, 197`), but most tile sizes (9, 11, 34, 640 and 97 m among others) do not divide it. At the wrap line the 9 m texture jumps by 0.11 of a tile and the 34 m rock by 0.47. Pick wrap distances that are whole multiples of every tile size.
- **Possible stale chunk** *(by reading)*. If a chunk is marked out of date while it is being built, the finished build still marks it current, using old data. Version numbers on requests and results avoid this.
- Every frame scans all chunks for each job picked. Use a priority queue.

## 6. Scenery placement: port the rules

`src/world.js:252-330`, with per-planet tables in `src/biomes.js:14-133`.

Each chunk and scenery type gets its own seeded generator, so results do not depend on load order. For each candidate:

1. Draw a random position, or cluster members within ±30 m of the previous one.
2. Reject by an acceptance function of the biome mask and a patch noise, `0.5 + 0.7·noise(0.021x, 0.021z)`. This makes natural clumps rather than an even sprinkle.
3. Reject near the road and towns, and within 0.4 m of the liquid level.
4. Height: `min + (max − min)·r^1.5`, which favours small specimens.
5. Rocks over 0.8 m sample the ground at four points at 0.38 of their width, sit on the lowest, and are rejected if the ground varies by more than 60% of their height.
6. Sink the object by 1.5% to 20% of its height.
7. Use at most two mesh variants per chunk, to limit draw calls.

Densities worth using as starting points, per square kilometre: 3,000 tall firs (forest), 1,450 firs (snow), 150 desert trees, 60 to 150 boulders, 2 to 7 large cliffs. Near-camera ground cover runs from 600 to 5,000, plus extra beside the road.

**Fix when rewriting:** the count is multiplied by the graphics quality setting, and roadside items share the same random sequence *(by reading)*. The world therefore differs between quality levels. Anything that can be scanned, collected or collided with must come from a quality-independent list; only cosmetic ground cover should scale.

## 7. Coordinates and world representation: discard

- Metres, +X right, +Y up, −Z forward. Yaw is clockwise from −Z: `forward = (sin yaw, 0, −cos yaw)`, `right = (cos yaw, 0, sin yaw)`.
- "Up" is +Y in the physics, camera, terrain, shaders, placement and creatures.
- JavaScript keeps positions in 64-bit, and Three.js combines matrices before upload, so the ship itself stays steady. The shaders still rebuild 32-bit world positions for haze, mist, wind and grass. A 32-bit float resolves only 0.25 m at 2,400 km and 0.5 m at 6,400 km.
- The road is limited to 600,000 points, or 2,400 km.
- Collision objects are circles in the ground plane with no height (`src/world.js:483-513`), so flying over a rock still hits it.

**Recommendation:** nothing here should shape the new design. Use 64-bit positions relative to the current star system or planet, subtract the camera position on the CPU, and give shaders only camera-relative 32-bit values. Derive "up" from the planet's centre.

## 8. Road spline: port later if wanted

`src/road.js`. An endless path of points 4 m apart. This is the strongest self-contained algorithm in the project.

```
heading(s) = 1.1·tanh( h·(0.35 + 0.9c) ),  c = curviness: 0.25, 0.6 or 1.0
h = 0.95·n(s/1100, 0.5) + 0.5(0.4 + c)·n(s/330, 3.1) + 0.24c·n(s/105, 7.3)
    [ + 0.14·n(s/46, 9.9) when c > 0.9 ]
target height = 0.45·H(here) + 0.40·H(36 m ahead) + 0.075·H(12 m right) + 0.075·H(12 m left) + 0.4
height += clamp( 0.11·(target − height), ±0.11·4 m )     // 0.02 instead of 0.11 inside towns
```

- Heading is limited to ±63°, so the road always moves forward and can never cross itself.
- Terrain is flat within 11 m of the centre line (more in towns) and blends to natural ground over a further 40 m with `smoothstep`.
- Segments are stored in a 64 m hash grid for nearest-point queries.

Checked over 200 km at each curviness: point-for-point identical whether built in one call or many, and grade never above 11%. Minimum bend radius is 152 m (straight), 65 m (flowing) and 22 m (twisty). Cuttings and embankments reach about 27 m and 31 m.

A ground query near the road costs about 2 µs, against 0.4 to 0.6 µs for raw terrain. On a sphere, headings and offsets need a local tangent frame. The flattening formula is also useful for landing pads and building sites.

## 9. Hover-vehicle physics: port with fixes

`src/vehicle.js:153-235`. This is an arcade model with no mass, torque or rigid body. It suits a hover-bike or rover. **It is not a basis for spacecraft flight**, which has to be designed from scratch.

Per step, with forward speed `vF` and sideways speed `vR`:

```
top   = boosting ? boost : vmax
a     = throttle · (boosting ? 36 : accel) · max(0, 1 − max(0, vF)/top)
if throttle > 0 and vF > top:  a −= 0.8·(vF − top)
a    −= brake · (vF > 0.5 ? 36 : 8)
a    −= 0.9 + 0.00035·vF·|vF|              // rolling and air resistance
vF    = max(−12, vF + a·dt)
if no throttle or brake and |vF| < 0.6: vF *= 0.9 per step, before a is applied

steer smoothing:  s += (input − s)·min(1, 7dt)
q     = clamp(|vF| / vmax, 0, 1.6)
rate  = lerp(steerLo, steerHi, min(1, q)) · (q < 0.08 ? 0.5 + 6q : 1)
yaw  += s · rate · (vF < −0.5 ? −1 : 1) · dt
vR   *= exp(−grip·dt)                       // grip × 0.65 when boosting
velocity = newForward·vF + newRight·vR      // speed follows the nose

vertical: h = height above ground
  ay = −14
  if h < 3.2·hover:  ay += 14 + k·(hover − h) − c·vy
hop: vy = 7.5
floor: never lower than 0.35 m above ground
```

Shared constants: brake 36, boost acceleration 36, steerLo 1.6 rad/s, hover 1.25 m, k 40, c 7.5.

| Vehicle | vmax | boost | accel | steerHi | grip | bank | length |
|---|---|---|---|---|---|---|---|
| Kestrel | 74 | 118 | 21 | 0.78 | 4.6 | 0.85 | 6.4 m |
| Heron | 80 | 125 | 21 | 0.72 | 4.6 | 0.85 | 6.6 m |
| Swift | 78 | 118 | 21 | 0.78 | 5.2 | 0.85 | 7.0 m |
| Badger | 66 | 118 | 17 | 0.78 | 6.0 | 0.60 | 6.6 m |
| Manta | 86 | 135 | 25 | 0.68 | 4.6 | 0.85 | 7.0 m |

Collision: push out by the overlap, `v −= 1.5·vn·normal`, then multiply horizontal speed by 0.55. Slopes above 0.75 (measured 4 m ahead) bleed forward speed.

Visual tilt: pitch follows ground 4 m ahead and 3 m behind, smoothed at 6/s. Roll target is the side slope plus `clamp(−yawRate·vF·0.017·bank, ±0.5) − 0.06·s·bank`, smoothed at 5/s. The hull is reduced to its lowest points on a 7×5 grid, and the drawn ship is lifted, up to 3 m by anticipation, to keep 0.3 m of clearance. That clearance trick is worth porting.

Measured on flat ground:

| Vehicle | Real top speed | Real boost speed | 0 to 100 km/h | Braking from top speed |
|---|---|---|---|---|
| Kestrel | 65.5 m/s (236 km/h) | 102.9 m/s (370 km/h) | 1.76 s | 57 m |
| Heron | 70.0 | 107.8 | 1.72 s | 65 m |
| Swift | 68.5 | 102.9 | 1.73 s | 62 m |
| Badger | 57.9 | 102.9 | 2.30 s | 44 m |
| Manta | 76.0 | 114.4 (412 km/h) | 1.40 s | 76 m |

**Fix when porting:**

- **The hover spring pulls down as well as up.** Just inside its 4 m range it accelerates the vehicle downward at 110 m/s², about 11 g, and it switches on suddenly. A hop rises only 0.6 m. Clamp the spring to push only, and fade it in with height.
- **The time step varies.** Steps are `dt / ceil(dt·90)`, so results depend on frame rate. The effect is small: a six-second test turn ended about 0.4 m apart at 30 Hz and 240 Hz. Use a fixed step so that saves and tests are repeatable.
- Listed top speeds are never reached, because drag balances thrust at 85% to 89% of the figure. Store real targets instead.
- Slopes add no acceleration, and there is no mass, so vehicles cannot interact with other physics objects.

The autopilot (`src/vehicle.js:276-297`) aims at a point `14 + 0.75·speed` metres ahead. At full cruise it strayed up to 2.8 m from its lane centre on flowing roads and 5.0 m on twisty ones, enough to leave its lane. Do not reuse it for navigation.

## 10. Camera: port the ideas

`src/camera.js`. Useful values for the chase view:

- Distance `10.8 + 1.6·sf` m and height 3.5 m, where `sf` is speed over vmax. The low view uses 7.6 m and 1.7 m.
- Look 16 m ahead of the vehicle and 1.7 m above it.
- Position smoothing is `1 − exp(−9·dt)`, or 12 for the low view. Yaw follows at 4.5/s.
- Field of view is `54 + 9·sf`, plus 8 when boosting, eased at 3/s.
- The camera rolls with 18% of the ship's roll and stays 0.9 m above the ground.

Player camera orbit returns to centre after 2 seconds. The calm mode, which removes shake, zoom and roll, is a good accessibility option. Rewrite all of it with a local up vector.

## 11. Rendering experiments

The renderer is Three.js with patched built-in shaders. The code does not transfer, but some ideas do.

### Terrain material: port the ideas (`src/materials.js:16-110`)

- Hides tiling by blending the texture with a copy rotated about 37° at 3.3 times the scale, chosen by noise.
- Selects rock from `slope + 0.2·(noise − 0.5)`, where slope is `1 − normal.y`, typically between 0.24–0.42 (desert) and 0.40–0.58 (snow).
- Projects rock from three axes with weights of `|normal|⁴`, and skips those texture reads where there is no rock.
- Fades the texture toward its average colour between 120 m and 700 m, which reduces shimmer and visible repetition.
- Adds a finer layer of the same texture within 60 m.
- **Matches textures to art direction** by scaling each photo so its average equals a chosen target colour, while keeping 45% of its own colour variation. This is useful for making many planets from one library. It should be a material parameter here.

Limits: diffuse lighting only, no roughness, metallic or AO, and bumps guessed from image brightness. ASTRAEUS should use real normal, roughness, AO and height maps with height-based blending.

### Everything else: discard as final techniques

| Feature | What it really is | Use instead |
|---|---|---|
| Sky (`src/env.js`) | Cross-fade between tone-mapped 8-bit sky photos, half-panorama | Physical atmosphere with multiple scattering |
| Haze and mist (`src/look.js`) | Exponential fog tinted toward the sun, plus a height layer | Aerial perspective from the same atmosphere |
| Water, ice, lava (`src/materials.js:155-232`) | One flat quad with scrolling normals and a sky colour | Ocean on the sphere with real reflection and refraction |
| Sun shafts and glow (`src/post.js`) | Quarter-size screen-space blur of the finished 8-bit frame | HDR bloom and volumetric lighting |
| Shadows | One shadow map; on High, 3072 texels over 330 m | Cascaded or virtual shadow maps, then ray tracing |
| Cloud shadows | Scrolling noise that darkens sunlight | Shadows from the actual cloud layer |

There is no ambient occlusion, global illumination, reflection or temporal anti-aliasing, and no HDR frame buffer.

### Grass: port the technique (`src/grass.js`)

- Tufts have fixed random positions in a square that wraps around the camera, so no per-frame CPU placement is needed: `q = mod(tuft·B − camera, B) − R`.
- Ground height and density live in a small wrapping grid texture. Only newly exposed cells are refreshed, within a time budget.
- On High there are up to 38,000 tufts within 74 m; Ultra has 80,000 within 100 m.
- Wind is scrolling noise that bends tufts by the square of height, and it also brightens them slightly.

For ASTRAEUS, generate blades in compute with indirect drawing and the terrain's own height data. Tufts are placed with `Math.random`, so positions differ between runs; seed them instead.

### Weather particles: port the technique (`src/fx.js`)

Particles sit in a camera-centred box (70 to 90 m) that wraps, with drift added to the offset, so density stays constant at any speed. Rain slants with camera velocity.

## 12. Creatures and crowds

### Baked-pose instancing: port for distant creatures (`src/actors.js`)

Animations are sampled into a texture with one row per frame and one column per vertex. The vertex shader blends two neighbouring frames, so every copy of a species is one draw. The pack holds 26 actors in 5.2 MB, mostly 700 to 1,100 triangles, with 14 to 24 frames per clip.

It allows no blending between clips, no foot placement beyond tilting the body, and flat-shaded colour without textures. Use skeletal animation near the player and this method at a distance.

### Herd behaviour: port the rules (`src/life.js:71-105`)

- Members alternate walking (4 to 12 s) and grazing (4 to 14 s), and share a heading that drifts.
- Shy species bolt for 2.5 to 4.5 s when the player comes within `30 + 0.35·speed` metres.
- Look `3 + height` metres ahead, checked every fourth frame. Turn away from water, steep ground (over 1.7 m rise in 4 m) and the road.
- Animation speed is tied to ground speed divided by body height, which prevents foot sliding.
- A quarter of the later members are young, at 55% size. Members spawn apart from each other.
- Height and pitch come from the ground under the front and back feet.

Species are Earth animals and dinosaurs from stylised packs. They are not alien, and they do not match a realistic art direction.

### Cities (`src/city.js`): discard for now

A seeded generator of tiered towers, streets, signs and air traffic, clad in building photographs. It is competent but outside the first milestone. If settlements come later, its useful idea is rows of plots that grow taller toward the middle, with overlap checks and a random wake-up time for each building's lights.

## 13. Asset loading and asset files

### Loader: discard (`src/assets.js`, `tools/build.mjs`)

It is browser code: fetch, WebP and JPEG decoding, and a 26 MB script of embedded files for offline use. Textures are uploaded uncompressed. There is no streaming, block compression or memory budget; loaded assets are kept for the whole session.

Worth keeping as ideas: average colours precomputed into a manifest, and merging a model's parts by material at import time.

### Files: do not reuse as they are

`CREDITS.md` records sources well, and lists everything as CC0 except the three.js files. The files themselves were reduced for Chromebooks:

- Ground textures are 1024×1024 lossy WebP, **colour only**. Normal, roughness, AO and height maps were removed or never downloaded.
- Scanned rocks were cut to between 56 and 2,000 triangles with 512-pixel textures or smaller, and their other maps were stripped (`tools/asset-prep/rocks-and-ships.mjs`).
- Trees and plants are flat pictures on crossed cards.

**Recommendation:** use `CREDITS.md` as a shopping list and download the originals again at 2K to 8K with all maps. Good Poly Haven candidates already proven to look right together:

| Biome | Ground | Rock |
|---|---|---|
| Desert | `sand_01`, `rocks_ground_05` | `cliff_side` |
| Forest | `sparse_grass`, `leafy_grass` | `aerial_rocks_02` |
| Snow | `snow_01`, `snow_02` | `rock_boulder_dry` |
| Volcanic | `burned_ground_01`, `seaside_rock` | `dark_rock_02` |
| Salt flats | `mud_cracked_dry_03`, `dry_ground_01` | `rock_boulder_dry` |

**Check these before any reuse:**

- `assets/fx/perlin.png` and `assets/tex/water_normal.webp` come from the three.js examples. Their original authors are not recorded, and the noise image is probably computer-generated, which section 7 of the directive rules out as a texture.
- `assets/sky/moon.jpg` is described only as "NASA-based". Get the map from NASA directly.
- Most files were downloaded from GitHub mirrors rather than the original sites. Confirm each licence at its original page.

## 14. Gameplay, saves and audio

### Save format: port (`src/progress/save.js`, career branch)

- Envelope with game id, version number, timestamp, checksum and body.
- On a good load, the file is copied to a backup. A damaged file falls back to the backup, and the damaged copy is kept.
- A save from a newer version blocks writing, so progress is never overwritten.
- Upgrades run one version at a time.
- `core.js` cleans every loaded field, so bad values cannot break the game.

For native files, also write to a temporary file, flush, then rename over the old one. Replace the 32-bit FNV checksum with a stronger one such as CRC-32C or xxHash64. Store the world as a seed plus the player's changes.

### Progression: port the structure later (`src/progress/core.js`, `content.js`)

Content tables are separate from logic, the logic has no screen code, and events drive statistics, goals and achievements. That separation suits scanning and discovery. The driving content does not transfer.

Level curve: `XP(n) = 110(n−1)² + 250(n−1)`, 50 levels.

One defect in that branch: two goals need 420 and 480 km/h (`content.js:52, 97`), but the fastest vehicle reached 412 km/h in testing and slopes add no speed. They look unreachable until vehicle upgrades exist.

### Audio: port the design (`src/sound.js`)

- Ambience beds per world and time of day, with slow random drift in level and tone.
- Each loop plays twice, left and right, at different offsets and speeds (1.0 and 0.973), which hides repetition.
- Animal sounds drop with rain. The cabin view muffles outside sound with a low-pass filter.
- Engine pitch, filter and level follow speed and throttle, smoothed over about 0.4 s.

### Input: discard (`src/input.js`)

Useful values: 0.12 dead zone on the steering stick, 0.15 on the camera stick. The new dead zones should rescale, because these jump from zero to the raw value.

## 15. Overall quality

**Good:** deterministic world building, careful time budgeting, sensible module boundaries, thorough disposal of GPU resources, clear comments, and consistent art direction.

**Weak:**

- `main` has no automated tests.
- Several files pack long statements onto single lines (128 lines exceed 200 characters, the longest is 574), which makes review hard.
- Game logic and drawing are mixed in most classes, so little can be tested alone. The career branch is the exception.
- `Math.random` is used alongside seeded generators for grass, effects and cameras, so runs are not fully repeatable.
- Built files (`game.js`, `assets-pack.js`, `sound-pack.js`, about 32 MB) are committed, which has helped the Git history reach 112 MB. ASTRAEUS should keep build outputs out of Git and decide early how to store large assets.

## 16. Suggested order of use

| When | Take | For |
|---|---|---|
| Now | Seed-derivation rule and 3D noise requirements (3) | Core Engine, Planetary Generation, Universe Generation |
| Terrain work | Fractals, biome recipes, height ranges (3.3, 4) | Planetary Generation |
| Terrain work | Load priorities and layered scenery distances (5) | Planetary Generation |
| Materials | Tiling, slope and colour-matching logic (11); texture list (13) | Graphics, Asset Pipeline |
| Surface play | Placement rules, grass, herds, baked poses (6, 11, 12) | Ecosystems |
| Save/load | Envelope, backup and version handling (14) | Gameplay |
| If a hover-bike or rover is added | Handling model with the fixes (9) and chase camera (10) | Gameplay, Spaceflight |
| After the first milestone | Roads and settlements (8, 12) | Planetary Generation |
