#!/usr/bin/env python3
"""Build the player ship, the three wrecks of the Meridian, the hover bike, the station and the mineral deposits.

    python tools/assets/build_craft.py      # writes assets/models/*.emodel

No free source offers these, so their shapes are made here; their surfaces are the scanned metal and fabric
sets (assets/materials/craft_*.material). The result depends only on this file. Positions that the game needs
(doors, things to use) are in assets/models_anchors.ini, which this script also writes.
"""
import argparse
from pathlib import Path

import numpy as np

import build_textures as bt
import collision
import shapes as sh

# Metres covered by one repeat of each material's texture.
TILES = {"craft_hull": 2.5, "craft_worn": 2.0, "craft_bare": 1.0, "craft_dark": 1.0, "craft_accent": 1.35,
         "craft_deck": 1.0, "craft_seat": 0.4, "craft_glass": 2.0, "craft_glow": 1.0, "craft_glow_red": 1.0, "craft_glow_eye": 1.0,
         # The mineral deposits: one surface each, and the rock they sit in.
         "craft_ore_rock": 1.2, "craft_ore_ferrite": 0.7, "craft_ore_lumen_quartz": 1.5, "craft_ore_ilmenite": 0.8,
         "craft_ore_impact_glass": 1.0, "craft_ore_rock_salt": 1.0, "craft_ore_sunstone": 1.2,
         "craft_ore_clathrate": 1.0, "craft_ore_cryolite": 1.0}
HULL, WORN, BARE, DARK, ACCENT, DECK, SEAT, GLASS, GLOW, RED, EYE = list(TILES)[:11]


def mix(a, b, t):
    return np.asarray(a, float) * (1 - t) + np.asarray(b, float) * t


def panels(rng, quad, outward, worn=0.12, raise_by=0.025, detail=0, columns=1, rows=1):
    """Armour plates over one flat or nearly flat face, with gaps between them and a few replaced ones."""
    a, b, c, d = (np.asarray(p, float) for p in quad)
    parts = []
    for i in range(columns):
        for j in range(rows):
            def at(s, t):
                return mix(mix(a, b, s), mix(d, c, s), t)
            gap = 0.06
            s0, s1 = (i + gap) / columns, (i + 1 - gap) / columns
            t0, t1 = (j + gap) / rows, (j + 1 - gap) / rows
            corners = [at(s0, t0), at(s1, t0), at(s1, t1), at(s0, t1)]
            normal = np.cross(corners[2] - corners[0], corners[3] - corners[1])
            if np.linalg.norm(normal) < 1e-3:
                continue
            if normal @ outward < 0:
                normal = -normal
            material = WORN if rng.random() < worn else HULL
            parts.append(sh.slab(material, corners, normal, raise_by * (0.6 + rng.random()), 0.03, detail))
    return parts


def greebles(rng, count, low, high, size=(0.15, 0.6), detail=0):
    """Small boxes and vents scattered on a flat area."""
    parts = []
    for _ in range(count):
        centre = [rng.uniform(a, b) for a, b in zip(low, high)]
        s = (rng.uniform(*size), rng.uniform(0.06, 0.18), rng.uniform(*size))
        parts.append(sh.box((BARE, DARK, HULL)[rng.integers(3)], centre, s, 0.02, detail=detail))
        if rng.random() < 0.3:
            for k in range(3):
                parts.append(sh.box(DARK, (centre[0], centre[1] + s[1] / 2, centre[2] + (k - 1) * s[2] * 0.25),
                                    (s[0] * 0.7, 0.03, s[2] * 0.1), detail=0))
    return parts


# --- Player ship -------------------------------------------------------------------------------------------------
# Fitted to game/flight/ship.cpp: its hull and foot contact points, hatch and cockpit eye.
SHIP_EYE = (0.0, 0.9, -3.5)
# z, half width, deck height, shoulder height, chine height, belly height
SHIP_STATIONS = [(-7.0, 0.22, -0.55, -0.68, -0.9, -1.0), (-6.2, 0.6, -0.22, -0.45, -0.85, -1.05),
                 (-5.0, 1.15, 0.28, -0.02, -0.75, -1.15), (-2.2, 1.55, 0.55, 0.2, -0.7, -1.2),
                 (-0.6, 1.62, 1.55, 0.6, -0.7, -1.2), (1.5, 1.7, 1.25, 0.65, -0.7, -1.2),
                 (4.2, 1.35, 0.85, 0.45, -0.6, -1.12), (6.5, 0.8, 0.45, 0.2, -0.45, -0.95)]
COCKPIT = 2  # the section between stations 2 and 3 is open on top


def ship_ring(station):
    z, w, deck, shoulder, chine, belly = station
    xy = [(-w * 0.45, deck), (w * 0.45, deck), (w * 0.85, shoulder), (w, chine + (shoulder - chine) * 0.45),
          (w * 0.95, chine), (w * 0.55, belly), (-w * 0.55, belly), (-w * 0.95, chine),
          (-w, chine + (shoulder - chine) * 0.45), (-w * 0.85, shoulder)]
    return np.array([(x, y, z) for x, y in xy])


def ship_hull(rng):
    rings = [ship_ring(s) for s in SHIP_STATIONS]
    parts = []
    for i, j, q in sh.skin(rings):
        if i == COCKPIT and j in (9, 0, 1):
            continue  # the cockpit opening
        centre = np.mean(q, axis=0)
        outward = centre - np.array([0, -0.2, centre[2]])
        # The shell is a slab hanging inward from the outline, so there is a surface on both sides.
        inward = -sh.mesh.normalized(np.cross(q[2] - q[0], q[3] - q[1]))
        if inward @ outward > 0:
            inward = -inward
        parts.append(sh.slab(HULL if j not in (4, 5, 6) else DARK, list(q), inward, 0.07))
        length = abs(q[0][2] - q[3][2])
        if j != 5:
            parts += panels(rng, q, outward, rows=max(1, int(length / 1.1)), columns=2 if j in (0, 5) else 1,
                            worn=0.35 if centre[2] > 3 or (i == 4 and centre[0] > 0.5) else 0.07)
    parts.append(sh.loft(DARK, [rings[0], rings[0] + (0, 0, -0.12)]))
    parts.append(sh.loft(HULL, [rings[-1], rings[-1] + (0, 0, 0.1)]))
    return parts


def cockpit(rng):
    parts = []
    front, back = ship_ring(SHIP_STATIONS[COCKPIT]), ship_ring(SHIP_STATIONS[COCKPIT + 1])
    floor = -0.55
    parts.append(sh.box(DECK, (0, floor - 0.05, -3.6), (2.1, 0.1, 2.9), detail=1))
    for side in (-1, 1):
        parts.append(sh.slab(DARK, [(side * 1.0, floor, -5.0), (side * 1.02, floor, -2.2),
                                    (side * 1.3, 0.2, -2.2), (side * 0.98, -0.02, -5.0)], (-side, 0.2, 0), 0.05,
                             detail=1))
        parts.append(sh.box(BARE, (side * 0.82, -0.1, -3.6), (0.3, 0.12, 1.1), 0.03, detail=0))
        for k in range(6):
            parts.append(sh.box(GLOW if k % 3 == 0 else DARK, (side * 0.82, -0.03, -4.0 + k * 0.16),
                                (0.06, 0.03, 0.06), detail=0))
    parts.append(sh.box(DARK, (0, -0.15, -5.0), (2.0, 0.85, 0.08), detail=1))
    parts.append(sh.box(DARK, (0, -0.1, -2.15), (2.4, 1.0, 0.08), detail=1))
    # Dashboard below the line of sight, with screens.
    parts.append(sh.box(DARK, (0, 0.13, -4.62), (1.7, 0.16, 0.55), 0.05, turn=(20, 0, 0), detail=1))
    for x in (-0.5, 0.0, 0.5):
        parts.append(sh.box(GLOW, (x, 0.23, -4.57), (0.24, 0.02, 0.16), turn=(20, 0, 0), detail=0))
    parts += sh.tube(BARE, [(-0.12, floor, -3.95), (-0.12, -0.05, -4.05)], 0.035, detail=0)
    parts.append(sh.box(DARK, (-0.12, 0.0, -4.06), (0.09, 0.16, 0.09), 0.02, detail=0))
    # Seat.
    parts.append(sh.box(SEAT, (0, -0.2, -3.25), (0.62, 0.14, 0.6), 0.04, detail=1))
    parts.append(sh.box(SEAT, (0, 0.28, -2.9), (0.62, 0.95, 0.14), 0.04, turn=(10, 0, 0), detail=1))
    parts.append(sh.box(BARE, (0, -0.4, -3.2), (0.25, 0.3, 0.35), detail=0))
    # Canopy: glass panes between a few frames. Seen from inside, only the frames show.
    peak_front = np.array([(-0.55, 0.98, -4.1), (0.55, 0.98, -4.1)])
    peak_back = np.array([(-0.7, 1.55, -2.2), (0.7, 1.55, -2.2)])
    nose = (front[0], front[1])
    tail = (back[0], back[1])
    panes = [[nose[0], nose[1], peak_front[1], peak_front[0]],
             [peak_front[0], peak_front[1], peak_back[1], peak_back[0]],
             [front[9], nose[0], peak_front[0]], [front[9], peak_front[0], peak_back[0], back[9]],
             [nose[1], front[2], peak_front[1]], [front[2], back[2], peak_back[1], peak_front[1]]]
    middle = np.array((0, 0.2, -3.4))
    for pane in panes:
        pane = np.array(pane)
        normal = np.cross(pane[1] - pane[0], pane[-1] - pane[0])
        if normal @ (pane.mean(0) - middle) < 0:
            pane, normal = pane[::-1], -normal
        faces = np.array(sh.fan(list(pane)))
        if np.cross(faces[0, 1] - faces[0, 0], faces[0, 2] - faces[0, 0]) @ normal < 0:
            faces = faces[:, ::-1]
        parts.append(sh.Part(GLASS, faces))  # one-sided on purpose: invisible to the pilot
    for path in ([nose[0], peak_front[0], peak_back[0]], [nose[1], peak_front[1], peak_back[1]],
                 [peak_front[0], peak_front[1]], [peak_back[0], peak_back[1]], [front[9], nose[0], nose[1], front[2]],
                 [front[9], back[9], peak_back[0]], [front[2], back[2], peak_back[1]]):
        parts += sh.tube(BARE, path, 0.045, 6, detail=1)
    # Open ends between the canopy and the spine behind it.
    parts.append(sh.loft(HULL, [[back[9], back[0], peak_back[0]], [back[9] + (0, 0, .08), back[0] + (0, 0, .08),
                                peak_back[0] + (0, 0, .08)]]))
    parts.append(sh.loft(HULL, [[back[1], back[2], peak_back[1]], [back[1] + (0, 0, .08), back[2] + (0, 0, .08),
                                peak_back[1] + (0, 0, .08)]]))
    parts.append(sh.loft(HULL, [[back[0], back[1], peak_back[1], peak_back[0]],
                                [p + (0, 0, .08) for p in (back[0], back[1], peak_back[1], peak_back[0])]]))
    return parts


def nacelle(rng, side):
    x, y = side * 3.0, -0.2
    parts = [sh.revolve(HULL, [(0.0, 0.35), (0.0, 0.62), (0.5, 0.75), (2.6, 0.78), (2.6, 0.35)], (x, y, 0.4),
                        (0, 0, 1), 20),
             sh.revolve(WORN if side > 0 else HULL, [(0.0, 0.35), (0.0, 0.8), (1.6, 0.66), (1.6, 0.35)],
                        (x, y, 3.0), (0, 0, 1), 20),
             sh.revolve(BARE, [(0.0, 0.42), (0.0, 0.64), (0.75, 0.55), (0.75, 0.46)], (x, y, 4.55), (0, 0, 1), 20, 1),
             sh.cylinder(GLOW, (x, y, 4.5), (x, y, 4.72), 0.4, 20, detail=1),
             sh.revolve(ACCENT, [(0.0, 0.7), (0.0, 0.79), (0.22, 0.8), (0.22, 0.7)], (x, y, 1.0), (0, 0, 1), 20, 1),
             sh.cylinder(DARK, (x, y, 0.55), (x, y, 1.0), 0.45, 20, detail=1),
             sh.cylinder(BARE, (x, y, 0.1), (x, y, 0.7), 0.16, 10, 0.3, detail=1)]
    for k in range(8):
        a = k * np.pi / 4 + 0.2
        r = 0.79
        parts += sh.tube(DARK, [(x + r * np.cos(a), y + r * np.sin(a), 1.5),
                                (x + r * np.cos(a), y + r * np.sin(a), 2.7)], 0.035, 6, detail=0)
    return parts


def ship_wings(rng):
    parts = []
    for side in (-1, 1):
        root_front, root_back = (side * 1.45, -0.55, -0.3), (side * 1.45, -0.55, 3.9)
        tip_front, tip_back = (side * 5.5, -0.45, 2.55), (side * 5.5, -0.45, 3.55)
        outline = [root_front, tip_front, tip_back, root_back]
        parts.append(sh.loft(HULL, [np.array(outline) + (0, -0.09, 0), np.array(outline) + (0, 0.09, 0)]))
        parts += panels(rng, [(side * 3.8, -0.36, 1.45), (side * 5.35, -0.36, 2.7), (side * 5.35, -0.36, 3.4),
                              (side * 3.8, -0.36, 3.6)], np.array((0, 1.0, 0)), worn=0.3, rows=2)
        parts.append(sh.box(ACCENT, (side * 5.45, -0.45, 3.05), (0.14, 0.34, 1.3), 0.03))
        parts.append(sh.cylinder(BARE, (side * 5.45, -0.45, 1.7), (side * 5.45, -0.45, 2.45), 0.05, 8, detail=1))
        parts.append(sh.box(GLOW, (side * 5.54, -0.45, 3.45), (0.03, 0.08, 0.2), detail=0))
        parts += sh.tube(BARE, [(side * 1.6, -0.42, 2.9), (side * 2.3, -0.4, 3.2), (side * 2.4, -0.3, 3.9)], 0.07,
                         detail=0)
    fin = [(3.5, 0.8), (6.5, 0.35), (6.45, 2.4), (5.6, 2.4)]  # (z, y)
    parts.append(sh.loft(HULL, [[(x, y, z) for z, y in fin] for x in (-0.09, 0.09)]))
    parts.append(sh.box(ACCENT, (0, 2.2, 6.03), (0.22, 0.3, 0.75), 0.02))
    parts += sh.tube(BARE, [(0.12, 1.0, 4.4), (0.12, 2.0, 5.75), (0.12, 2.75, 5.9)], 0.03, 6, detail=1)
    return parts


def ship_details(rng):
    parts = []
    # Hatch on the left side, with a frame and a step.
    parts.append(sh.box(DARK, (-1.62, -0.25, -1.0), (0.14, 1.35, 1.1), 0.03, detail=1))
    for y, z, h, d in ((0.47, -1.0, 0.1, 1.3), (-0.97, -1.0, 0.1, 1.3), (-0.25, -1.62, 1.35, 0.1),
                       (-0.25, -0.38, 1.35, 0.1)):
        parts.append(sh.box(BARE, (-1.66, y, z), (0.16, h, d), 0.02, detail=1))
    parts.append(sh.box(ACCENT, (-1.72, -0.25, -0.75), (0.04, 0.1, 0.3), detail=0))
    parts.append(sh.box(DECK, (-1.8, -1.08, -1.0), (0.45, 0.06, 0.9), detail=1))
    # Paint stripes along the nose, and a sensor boom.
    for side in (-1, 1):
        parts += sh.tube(ACCENT, [(side * 0.58, -0.4, -6.15), (side * 1.14, 0.03, -5.0),
                                  (side * 1.48, 0.2, -2.6)], 0.045, 6, detail=1)
    parts += sh.tube(BARE, [(0.35, -0.75, -6.6), (0.35, -0.75, -7.0)], 0.04, 8, detail=1)
    parts.append(sh.cylinder(BARE, (0, -1.02, -5.6), (0, -1.18, -5.6), 0.3, 12, detail=0))
    # Dorsal machinery behind the spine.
    parts.append(sh.box(WORN, (0.35, 1.1, 2.3), (0.9, 0.45, 1.6), 0.12, detail=1))
    parts.append(sh.cylinder(BARE, (-0.55, 1.15, 1.2), (-0.55, 0.98, 3.4), 0.24, 12, detail=1))
    parts += sh.tube(DARK, [(-0.55, 1.2, 1.2), (-0.2, 1.45, 0.6), (0.35, 1.3, 1.5)], 0.06, detail=0)
    parts += greebles(rng, 14, (-0.55, 0.92, 2.8), (0.55, 1.02, 5.0))
    parts += sh.tube(BARE, [(0.62, 1.25, -0.4), (0.62, 2.05, -0.15)], 0.015, 6, detail=0)
    # Belly plate and vents.
    parts.append(sh.box(DARK, (0, -1.22, 0.6), (1.4, 0.08, 3.0), 0.02, detail=1))
    return parts


def ship_gear():
    parts = []
    feet = [(0.0, -4.5, -4.3, -0.95), (-3.0, 2.25, 2.25, -0.65), (3.0, 2.25, 2.25, -0.65)]
    for x, z, top_z, top_y in feet:
        parts.append(sh.cylinder(BARE, (x, top_y, top_z), (x, -1.55, z), 0.14, 10))
        parts.append(sh.cylinder(DARK, (x, -1.5, z), (x, -2.08, z), 0.09, 10))
        parts.append(sh.box(BARE, (x, -2.14, z), (0.7, 0.12, 0.95), 0.04))
        parts.append(sh.box(ACCENT, (x, -1.52, z), (0.34, 0.1, 0.34), 0.02, detail=1))
        parts += sh.tube(BARE, [(x, top_y, top_z + 0.55), (x, -1.6, z + 0.05)], 0.05, detail=1)
        parts += sh.tube(DARK, [(x + 0.16, top_y, top_z), (x + 0.18, -1.3, z), (x + 0.1, -2.05, z)], 0.025, 6,
                         detail=0)
    return parts


def ship():
    rng = np.random.default_rng(7)
    hull = ship_hull(rng) + cockpit(rng) + ship_wings(rng) + ship_details(rng)
    hull += nacelle(rng, -1) + nacelle(rng, 1)
    return {"hull": hull, "gear": ship_gear()}


def ship_mule():
    """The Haulers' freighter: the same frame with cargo containers on its back."""
    base = ship()
    parts = base["hull"]
    for z in (0.3, 2.5, 4.7):
        for x in (-0.78, 0.78):
            parts.append(sh.box(WORN if z == 2.5 else ACCENT, (x, 2.05, z), (1.45, 1.3, 2.0), 0.12))
            for dz in (-0.7, 0.0, 0.7):
                parts.append(sh.box(DARK, (x, 2.05, z + dz), (1.52, 1.36, 0.12), 0.02, detail=1))
    parts.append(sh.box(BARE, (0, 1.35, 2.5), (3.0, 0.16, 6.6), 0.03))
    return base


def ship_dart():
    """The Cutters' racer: long prongs past the nose and blades on the wing tips."""
    base = ship()
    parts = base["hull"]
    for side in (-1, 1):
        parts.append(sh.loft(DARK, [[(side * 0.9 - 0.05, -0.55, -9.4), (side * 0.9 + 0.05, -0.55, -9.4),
                                     (side * 0.9 + 0.05, -0.45, -9.4), (side * 0.9 - 0.05, -0.45, -9.4)],
                                    [(side * 1.35 - 0.2, -0.75, -3.0), (side * 1.35 + 0.2, -0.75, -3.0),
                                     (side * 1.35 + 0.2, -0.3, -3.0), (side * 1.35 - 0.2, -0.3, -3.0)]]))
        parts.append(sh.box(GLOW, (side * 0.9, -0.5, -9.35), (0.14, 0.14, 0.2), detail=1))
        blade = [(2.3, -0.45), (4.0, -0.45), (5.4, 1.5), (4.8, 1.5)]  # (z, y)
        parts.append(sh.loft(ACCENT, [[(side * x, y, z) for z, y in blade] for x in (5.42, 5.56)]))
    return base


# --- Wrecks of the freighter Meridian ----------------------------------------------------------------------------
# Each is one broken length of an eight-sided hull, part buried: ground is y = 0, the floor inside is just above
# it, the way in is the broken +Z end and the thing to use is near the -Z end.
SECTION = np.array([(-3.0, -2.0), (3.0, -2.0), (6.0, 0.5), (6.0, 5.0), (3.0, 8.0), (-3.0, 8.0), (-6.0, 5.0),
                    (-6.0, 0.5)])
FLOOR = 0.25
BAY = 4.0


def at_z(z, scale=1.0, lift=3.0):
    return np.array([(x * scale, (y - lift) * scale + lift, z) for x, y in SECTION])


def freighter_shell(rng, length, windows=False):
    parts = []
    bays = int(round(length / BAY))
    start = -length / 2
    for i in range(bays):
        z0, z1 = start + i * BAY, start + (i + 1) * BAY
        broken = (i + 1) / bays  # plates are missing more often towards the broken end
        for j, q in ((j, q) for _, j, q in sh.skin([at_z(z0), at_z(z1)])):
            a, b, c, d = q
            roof = j in (3, 4, 5)
            for k in range(2):
                if j not in (0, 1, 7) and rng.random() < (0.45 if roof else 0.2) * broken ** 3 * 1.8:
                    continue
                s0, s1 = k / 2 + 0.008, (k + 1) / 2 - 0.008
                corners = [mix(a, d, s0), mix(b, c, s0), mix(b, c, s1), mix(a, d, s1)]
                if i == bays - 1 and j not in (0, 1, 7):  # torn edge
                    for n in (2, 3):
                        corners[n] = corners[n] - (0, 0, rng.uniform(0.0, 1.6))
                middle = np.mean(corners, axis=0)
                inward = np.cross(corners[2] - corners[0], corners[3] - corners[1])
                if inward @ (np.array((0, 3.0, middle[2])) - middle) < 0:
                    inward = -inward
                material = WORN if rng.random() < 0.28 else HULL
                if windows and j in (2, 6) and k == 0:
                    lower = [corners[0], corners[1], mix(corners[1], corners[2], 0.3), mix(corners[0], corners[3], 0.3)]
                    upper = [mix(corners[0], corners[3], 0.7), mix(corners[1], corners[2], 0.7), corners[2], corners[3]]
                    parts += [sh.slab(material, lower, inward, 0.25, 0.05), sh.slab(material, upper, inward, 0.25, 0.05)]
                    continue
                parts.append(sh.slab(material, corners, inward, 0.25, 0.06))
    for i in range(bays + 1):
        z = start + i * BAY
        ring = at_z(z, 0.955)
        torn = i == bays
        for j in range(len(ring)):
            if torn and j in (3, 4, 5) and rng.random() < 0.7:
                continue
            parts += sh.tube(BARE, [ring[j], ring[(j + 1) % len(ring)]], 0.16, 6, detail=1)
    for z in np.arange(start + 1.0, length / 2 - 1.0, 4.0):  # deck lamps
        for x in (-4.9, 4.9):
            parts.append(sh.box(GLOW, (x, FLOOR + 0.12, z), (0.12, 0.2, 0.5), detail=0))
    for i in range(bays):  # one slab per bay, so that each can be culled and lit on its own
        parts.append(sh.box(DECK, (0, FLOOR - 0.15, start + (i + 0.5) * BAY), (10.6, 0.3, BAY), detail=2))
    parts.append(sh.prism(DECK, [(-0.3, length / 2), (FLOOR, length / 2), (-0.3, length / 2 + 2.2)], -3.0, 3.0, 0))
    return parts


def interior(rng, length):
    """Cargo, pipes and fallen beams along the sides; the middle stays clear to walk."""
    parts = []
    for side in (-1, 1):
        parts += sh.tube(BARE, [(side * 2.6, 7.2, -length / 2), (side * 2.6, 7.2, length / 4),
                                (side * 2.9, 5.8, length / 2 - 3)], 0.18, 8, detail=1)
        parts += sh.tube(DARK, [(side * 5.5, 3.4, -length / 2), (side * 5.5, 3.4, length / 2 - 5)], 0.11, 6, detail=0)
        z = -length / 2 + 2.0
        while z < length / 2 - 3.0:
            size = rng.uniform(0.8, 1.7)
            if rng.random() < 0.65:
                centre = (side * (4.9 - size / 2), FLOOR + size / 2, z)
                turn = (0, rng.uniform(-20, 20), 0)
                parts.append(sh.box((HULL, WORN, BARE)[rng.integers(3)], centre, (size, size, size), 0.08, turn, 1))
                for dy in (-0.42, 0.42):
                    parts.append(sh.box(DARK, (centre[0], centre[1] + dy * size, centre[2]),
                                        (size * 1.04, 0.08, size * 1.04), turn=turn, detail=0))
            z += rng.uniform(1.8, 3.2)
    for _ in range(3):
        z = rng.uniform(-length / 4, length / 3)
        side = 1 if rng.random() < 0.5 else -1
        parts += sh.tube(BARE, [(side * 2.8, 7.6, z), (side * 4.6, FLOOR + 0.2, z + rng.uniform(-2, 2))], 0.14,
                         detail=1)
    return parts


def bulkhead(length):
    ring = at_z(-length / 2)
    return [sh.loft(HULL, [ring, ring + (0, 0, 0.35)])]


def console(z, accent=ACCENT):
    return [sh.box(BARE, (0, FLOOR + 0.5, z), (1.6, 1.0, 0.7), 0.08, detail=2),
            sh.box(DARK, (0, FLOOR + 1.12, z + 0.05), (1.8, 0.18, 0.8), 0.04, turn=(18, 0, 0), detail=1),
            sh.box(GLOW, (0, FLOOR + 1.24, z + 0.09), (1.2, 0.03, 0.45), turn=(18, 0, 0), detail=2),
            sh.box(accent, (0, FLOOR + 0.55, z + 0.37), (1.0, 0.16, 0.04), detail=0)]


def debris(rng, length, count=16):
    """Torn plates and pipes around the hull, never in front of the way in."""
    parts = []
    while count:
        x, z = rng.uniform(-17, 17), rng.uniform(-length / 2 - 6, length / 2 + 10)
        if abs(x) < 7.5 and (abs(z) < length / 2 + 1 or z > 0):
            continue
        count -= 1
        if rng.random() < 0.7:
            size = (rng.uniform(1.0, 3.5), 0.14, rng.uniform(0.8, 2.6))
            turn = (rng.uniform(-30, 30), rng.uniform(0, 180), rng.uniform(-30, 30))
            parts.append(sh.box((HULL, WORN)[rng.integers(2)], (x, 0.15, z), size, 0.05, turn, 1))
        else:
            end = (x + rng.uniform(-3, 3), rng.uniform(0.1, 1.2), z + rng.uniform(-3, 3))
            parts += sh.tube(BARE, [(x, -0.2, z), end], rng.uniform(0.1, 0.35), 8, detail=1)
    return parts


def wreck_bow():
    rng = np.random.default_rng(11)
    length = 32.0
    parts = freighter_shell(rng, length) + interior(rng, length)
    nose = -length / 2
    parts += [sh.loft(HULL, [at_z(nose - 7.0, 0.55, 1.0), at_z(nose)]),
              sh.loft(WORN, [at_z(nose - 10.0, 0.16, 0.0), at_z(nose - 7.0, 0.55, 1.0)])]
    # The bridge tower, leaning, with a band of windows.
    lean = sh.rotation(z=-9)
    base = np.array((1.0, 7.8, -8.0))
    for size, y, material in (((4.6, 9.0, 5.0), 4.5, HULL), ((7.2, 0.5, 6.6), 9.2, ACCENT),
                              ((6.6, 2.0, 6.0), 10.4, GLASS), ((7.0, 0.7, 6.4), 11.7, HULL),
                              ((2.0, 3.0, 2.0), 13.5, WORN)):
        part = sh.box(material, (0, y, 0), size, 0.15)
        part.faces = part.faces @ lean.T + base
        parts.append(part)
    parts += sh.tube(BARE, [base + lean @ (0, 14, 0), base + lean @ (0, 20, 0)], 0.16)
    parts.append(sh.box(GLOW, base + lean @ (0, 20.3, 0), (0.6, 0.6, 0.6), 0.15))
    parts += console(-length / 2 + 3.0)
    return parts + debris(rng, length), length, base + lean @ (0, 10.4, 0)


def wreck_habitat():
    rng = np.random.default_rng(23)
    length = 28.0
    parts = freighter_shell(rng, length, windows=True) + bulkhead(length)
    for side in (-1, 1):  # bunks
        for z in (-9.0, -5.5, -2.0, 1.5):
            for y in (FLOOR + 0.6, FLOOR + 1.9):
                parts.append(sh.box(BARE, (side * 4.5, y, z), (1.2, 0.12, 2.4), 0.02, detail=1))
                parts.append(sh.box(SEAT, (side * 4.5, y + 0.15, z), (1.05, 0.18, 2.2), 0.06, detail=0))
            for dz in (-1.2, 1.2):
                parts.append(sh.box(DARK, (side * 3.95, FLOOR + 1.3, z + dz), (0.1, 2.6, 0.1), detail=1))
    parts.append(sh.cylinder(HULL, (-7.0, 10.6, -3.0), (7.0, 10.6, -3.0), 2.8, 20))  # the spin drum
    for x in (-7.0, -2.4, 2.4, 7.0):
        parts.append(sh.cylinder(ACCENT if abs(x) > 3 else BARE, (x - 0.3, 10.6, -3.0), (x + 0.3, 10.6, -3.0),
                                 3.0, 20, detail=1))
    for x in (-4.5, 4.5):
        parts.append(sh.box(BARE, (x * 0.6, 8.6, -3.0), (0.8, 1.8, 1.2), 0.1))
    parts += sh.tube(BARE, [(1.5, 8.0, 5.0), (2.5, 24.0, 4.0)], 0.3, 8)
    for y in (16.0, 20.0):
        x = 1.5 + (y - 8) / 16
        parts += sh.tube(BARE, [(x - 1.8, y, 4.4), (x + 1.8, y, 4.4)], 0.09, 6, detail=1)
    parts.append(sh.revolve(HULL, [(0, 0.2), (0.7, 2.6), (0.85, 2.55), (0.25, 0.2)], (2.5, 24.0, 4.0),
                            (0.3, 0.5, 0.8), 20))
    parts.append(sh.box(GLOW, (2.5, 24.7, 3.9), (0.4, 0.4, 0.4)))
    parts += console(-length / 2 + 3.0, BARE)
    return parts + debris(rng, length, 12), length, np.array((2.5, 24.0, 4.0))


def wreck_core():
    rng = np.random.default_rng(37)
    length = 28.0
    parts = freighter_shell(rng, length) + interior(rng, length) + bulkhead(length)
    # The engine stack broke loose and stands on end behind the hull.
    axis, foot = sh.mesh.normalized(np.array((0.12, 1.0, -0.1))), np.array((0.0, -2.0, -length / 2 - 5.0))
    parts.append(sh.cylinder(HULL, foot, foot + axis * 13, 4.2, 20))
    for d in (2.0, 6.5, 11.0):
        parts.append(sh.cylinder(ACCENT if d > 10 else BARE, foot + axis * d, foot + axis * (d + 0.8), 4.5, 20))
    parts.append(sh.revolve(WORN, [(0, 2.0), (0, 3.2), (8.0, 5.2), (8.0, 4.7)], foot + axis * 13, axis, 24))
    parts.append(sh.cylinder(GLOW, foot + axis * 13.0, foot + axis * 13.3, 1.9, 24))
    for x in (-3.6, 3.6):
        parts += sh.tube(BARE, [(x, 0.5, -length / 2 - 8), (x, 9.0, -length / 2 - 9), (x * 0.5, 13, -length / 2 - 6)],
                         0.45, 10, detail=1)
    # The core itself, in its cradle at the far end.
    z = -length / 2 + 2.6
    parts.append(sh.cylinder(GLOW, (0, FLOOR + 1.5, z), (0, FLOOR + 3.3, z), 0.55, 16))
    for y in (FLOOR + 0.2, FLOOR + 1.4, FLOOR + 3.4):
        parts.append(sh.cylinder(BARE, (0, y - 0.2, z), (0, y + 0.2, z), 1.0, 16, detail=2))
    for x, dz in ((-0.8, -0.5), (0.8, -0.5), (-0.8, 0.5), (0.8, 0.5)):
        parts.append(sh.box(DARK, (x, FLOOR + 1.8, z + dz), (0.18, 3.6, 0.18), detail=1))
    parts += console(z + 2.2)
    return parts + debris(rng, length, 18), length, foot + axis * 21


# --- Hover bike ----------------------------------------------------------------------------------------------------
# Origin at the centre of mass; the undersides of the two lift pads are at y = -0.45. About 2.9 m long.
def bike():
    parts = []
    for z, r in ((-1.05, 0.34), (0.95, 0.42)):
        parts.append(sh.revolve(HULL, [(0.0, r * 0.5), (0.0, r * 0.85), (0.09, r), (0.2, r * 0.85), (0.2, r * 0.5)],
                                (0, -0.42, z), (0, 1, 0), 24))
        parts.append(sh.cylinder(DARK, (0, -0.4, z), (0, -0.2, z), r * 0.52, 24, detail=1))
        parts.append(sh.revolve(GLOW, [(0.0, r * 0.56), (0.0, r * 0.78), (0.03, r * 0.78), (0.03, r * 0.56)],
                                (0, -0.45, z), (0, 1, 0), 24, 1))
        for side in (-1, 1):
            parts += sh.tube(BARE, [(side * 0.14, 0.02, z * 0.45), (side * r * 0.7, -0.24, z)], 0.035, 8, detail=1)
    for side in (-1, 1):
        parts += sh.tube(BARE, [(side * 0.14, 0.25, -0.75), (side * 0.14, 0.02, -0.45), (side * 0.14, 0.02, 0.55),
                                (side * 0.12, 0.22, 1.05)], 0.04, 8)
        parts.append(sh.cylinder(WORN, (side * 0.27, -0.02, 0.15), (side * 0.27, -0.02, 1.35), 0.11, 14,
                                 0.09, detail=1))
        parts.append(sh.cylinder(DARK, (side * 0.27, -0.02, 1.34), (side * 0.27, -0.02, 1.42), 0.075, 14, detail=0))
        parts.append(sh.box(DECK, (side * 0.3, -0.13, -0.35), (0.18, 0.04, 0.36), detail=0))
        parts += sh.tube(BARE, [(side * 0.14, 0.02, -0.35), (side * 0.26, -0.12, -0.35)], 0.025, 6, detail=1)
    parts.append(sh.box(DARK, (0, 0.05, 0.05), (0.26, 0.26, 0.85), 0.05))
    for k in range(6):
        parts.append(sh.box(BARE, (0, 0.05, -0.2 + k * 0.09), (0.34, 0.2, 0.025), detail=0))
    # Tank, nose fairing with its lamp, seat and tail.
    parts.append(sh.loft(HULL, [[(-0.1, 0.18, -0.55), (0.1, 0.18, -0.55), (0.07, 0.36, -0.5), (-0.07, 0.36, -0.5)],
                                [(-0.2, 0.18, 0.0), (0.2, 0.18, 0.0), (0.14, 0.46, -0.08), (-0.14, 0.46, -0.08)],
                                [(-0.13, 0.18, 0.18), (0.13, 0.18, 0.18), (0.09, 0.34, 0.16), (-0.09, 0.34, 0.16)]]))
    parts.append(sh.loft(HULL, [[(-0.07, 0.08, -1.35), (0.07, 0.08, -1.35), (0.06, 0.2, -1.33), (-0.06, 0.2, -1.33)],
                                [(-0.23, 0.04, -0.82), (0.23, 0.04, -0.82), (0.17, 0.52, -0.72),
                                 (-0.17, 0.52, -0.72)],
                                [(-0.14, 0.14, -0.6), (0.14, 0.14, -0.6), (0.11, 0.4, -0.6), (-0.11, 0.4, -0.6)]]))
    parts.append(sh.box(GLOW, (0, 0.14, -1.355), (0.09, 0.07, 0.02), detail=1))
    parts.append(sh.box(ACCENT, (0, 0.375, -1.025), (0.09, 0.03, 0.6), turn=(-28, 0, 0), detail=1))
    parts.append(sh.box(SEAT, (0, 0.27, 0.53), (0.27, 0.13, 0.72), 0.05))
    parts.append(sh.loft(HULL, [[(-0.14, 0.1, 0.86), (0.14, 0.1, 0.86), (0.12, 0.36, 0.9), (-0.12, 0.36, 0.9)],
                                [(-0.05, 0.3, 1.4), (0.05, 0.3, 1.4), (0.04, 0.4, 1.4), (-0.04, 0.4, 1.4)]]))
    parts.append(sh.box(ACCENT, (0, 0.35, 1.41), (0.08, 0.05, 0.02), detail=1))
    parts += sh.tube(BARE, [(0, 0.3, -0.62), (0, 0.62, -0.5)], 0.035, 8)
    parts += sh.tube(BARE, [(-0.34, 0.6, -0.42), (0, 0.63, -0.5), (0.34, 0.6, -0.42)], 0.022, 8)
    for side in (-1, 1):
        parts.append(sh.cylinder(DARK, (side * 0.26, 0.605, -0.438), (side * 0.4, 0.59, -0.405), 0.033, 10, detail=1))
    return {"bike": parts}


# --- Kestrel Relay, the station in orbit -----------------------------------------------------------------------
# Origin at the middle of the hub, +Y away from the planet. The docking arm hangs below; a ship berths under it, at
# BERTH (the flight code holds the same numbers, game/flight/station.h).
BERTH = (0.0, -44.5, 0.0)


def ring(material, inner, outer, low, high, sides=64, detail=2):
    profile = [(0.0, inner), (0.0, outer), (high - low, outer), (high - low, inner)]
    part = sh.revolve(material, profile, (0, low, 0), (0, 1, 0), sides, detail)
    # One box around a ring would fill its middle, so it is solid as a chain of boxes.
    part.boxes = []
    count = 32 if outer > 20 else 8
    for k in range(count):
        a = (k + 0.5) * 2 * np.pi / count
        radial = np.array((np.cos(a), 0.0, np.sin(a)))
        axes = np.stack([radial, (0.0, 1.0, 0.0), np.cross(radial, (0.0, 1.0, 0.0))], axis=1)
        centre = radial * (inner + outer) / 2 + (0, (low + high) / 2, 0)
        half = np.array(((outer - inner) / 2, (high - low) / 2, outer * np.sin(np.pi / count)))
        part.boxes.append((centre, half, axes))
    return part


def station():
    parts = [sh.cylinder(HULL, (0, -20, 0), (0, 20, 0), 12.0, 32),
             sh.cylinder(WORN, (0, 20, 0), (0, 26, 0), 8.0, 24),
             sh.cylinder(DARK, (0, -23, 0), (0, -20, 0), 9.0, 24)]
    for y in (-14.0, 14.0):
        parts.append(ring(ACCENT, 11.8, 12.8, y - 1.0, y + 1.0, 32, 1))
    # The habitat ring on four spokes, with rows of lit windows.
    parts.append(ring(HULL, 50.0, 58.0, -4.0, 4.0))
    parts.append(ring(ACCENT, 57.8, 58.4, -1.0, 1.0, 64, 1))
    for k in range(4):
        a = k * np.pi / 2 + np.pi / 4
        out = np.array((np.cos(a), 0.0, np.sin(a)))
        parts.append(sh.cylinder(BARE, out * 11.0, out * 51.0, 2.2, 12))
        for side in (-1, 1):
            parts += sh.tube(DARK, [out * 11.0 + (0, side * 12.0, 0), out * 50.5 + (0, side * 3.0, 0)], 0.4, 6,
                             detail=1)
    for k in range(48):
        a = k * np.pi / 24
        out = np.array((np.cos(a), 0.0, np.sin(a)))
        turn = (0, -np.degrees(a), 0)
        for y in (-2.4, 2.4):
            parts.append(sh.box(GLOW, out * 58.05 + (0, y, 0), (0.2, 0.9, 3.0), turn=turn,
                                detail=2 if k % 4 == 0 else 1))
    for k in range(12):
        a = k * np.pi / 6
        out = np.array((np.cos(a), 0.0, np.sin(a)))
        parts.append(sh.box(WORN if k % 3 == 0 else DARK, out * 54.0 + (0, 5.0, 0), (6.0, 2.0, 6.0), 0.3,
                            (0, -np.degrees(a), 0), 1))
    # Two solar wings beyond the ring.
    for side in (-1, 1):
        parts.append(sh.cylinder(BARE, (side * 57.0, 0, 0), (side * 118.0, 0, 0), 0.9, 10))
        for x in (72.0, 90.0, 108.0):
            for z in (-13.0, 13.0):
                parts.append(sh.box(DARK, (side * x, 0, z), (16.0, 0.3, 23.0)))
                for dz in (-11.6, 11.6):
                    parts.append(sh.box(BARE, (side * x, 0, z + dz), (16.4, 0.8, 1.0)))
                parts.append(sh.box(BARE, (side * x, 0.25, z), (0.3, 0.2, 23.0), detail=1))
        for z in (-24.5, 0.0, 24.5):  # lamps at the wing tips, so that the wings show at night
            parts.append(sh.box(GLOW, (side * 117.5, 0, z), (1.5, 1.0, 1.5), 0.2))
    # Mast and dish.
    parts += sh.tube(BARE, [(0, 26, 0), (0, 48, 0)], 0.6, 8)
    parts.append(sh.revolve(HULL, [(0.0, 0.5), (2.0, 7.0), (2.4, 6.8), (0.6, 0.5)], (0, 34, 0), (0.4, 0.8, 0.4), 24))
    parts.append(sh.box(GLOW, (0, 48.5, 0), (1.2, 1.2, 1.2), 0.3))
    # The docking arm, its clamp, and two lamp booms that frame the berth from the sides.
    top = BERTH[1] + 4.0
    parts.append(sh.cylinder(BARE, (0, -23, 0), (0, top, 0), 2.0, 16))
    parts.append(ring(DARK, 2.0, 5.0, top, top + 1.2, 24))
    parts.append(ring(GLOW, 4.2, 4.8, top - 0.2, top, 24, 1))
    for side in (-1, 1):
        parts += sh.tube(HULL, [(side * 8, -20, 0), (side * 14, -27, 0), (side * 14, -36, 0)], 0.8, 8)
        for y in (-29.0, -32.5, -36.0):
            parts.append(sh.box(GLOW, (side * 14, y, 0), (2.0, 0.6, 2.0), 0.1))
    return {"station": parts}


# --- What stands and flies on the worlds (assets/places/places.ini) ----------------------------------------------------
def habitat():
    """A pressure dome with an airlock facing -Z, about 10 m across. Ground is y = 0."""
    profile = [(0.0, 4.9), (0.7, 5.0), (1.9, 4.75), (3.0, 4.0), (3.8, 2.8), (4.25, 1.4), (4.4, 0.0)]
    parts = [sh.revolve(HULL, profile, (0, 0, 0), (0, 1, 0), 28)]
    parts.append(sh.cylinder(WORN, (0, -0.4, 0), (0, 0.35, 0), 5.3, 28))
    parts.append(ring(ACCENT, 4.96, 5.08, 0.75, 1.05, 28, 1))
    parts.append(sh.box(HULL, (0, 1.3, -5.0), (2.6, 2.6, 2.2), 0.25))
    parts.append(sh.box(DARK, (0, 1.15, -6.12), (1.3, 2.1, 0.08), 0.02, detail=1))
    parts.append(sh.box(ACCENT, (0, 2.35, -6.12), (1.7, 0.18, 0.1), detail=1))
    parts.append(sh.box(DECK, (0, 0.06, -6.8), (2.2, 0.12, 1.4), detail=1))
    for k in range(9):  # lit windows, none behind the airlock
        a = np.radians(30 + k * 37.5)
        out = np.array((np.sin(a), 0.0, -np.cos(a)))
        turn = (0, -np.degrees(a), 0)
        parts.append(sh.box(DARK, out * 4.86 + (0, 1.75, 0), (1.05, 0.75, 0.2), 0.05, turn, 1))
        parts.append(sh.box(GLOW, out * 4.98 + (0, 1.75, 0), (0.8, 0.5, 0.04), turn=turn, detail=1))
    parts.append(sh.cylinder(BARE, (1.6, 3.9, 1.0), (1.6, 5.3, 1.0), 0.28, 10))
    parts.append(sh.box(DARK, (-1.5, 4.25, 0.8), (1.4, 0.5, 1.1), 0.1, detail=1))
    return {"habitat": parts}


def radio_mast():
    """A radio mast 16 m high, with guys and a dish."""
    parts = [sh.box(DECK, (0, 0.15, 0), (2.2, 0.3, 2.2), 0.05)]
    for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        parts += sh.tube(BARE, [(x * 0.6, 0.3, z * 0.6), (x * 0.18, 15.0, z * 0.18)], 0.07, 6)
    for k in range(8):
        y0, y1 = 0.4 + k * 1.8, 0.4 + (k + 1) * 1.8
        w0, w1 = 0.6 - 0.42 * (y0 - 0.3) / 14.7, 0.6 - 0.42 * (y1 - 0.3) / 14.7
        for a, b in (((-1, -1), (1, -1)), ((1, -1), (1, 1)), ((1, 1), (-1, 1)), ((-1, 1), (-1, -1))):
            parts += sh.tube(DARK, [(a[0] * w0, y0, a[1] * w0), (b[0] * w1, y1, b[1] * w1)], 0.035, 5, detail=1)
    parts += sh.tube(BARE, [(0, 15.0, 0), (0, 16.3, 0)], 0.08, 6)
    parts.append(sh.revolve(HULL, [(0.0, 0.1), (0.3, 1.1), (0.4, 1.05), (0.1, 0.1)], (0, 12.0, -0.45),
                            (0.2, 0.35, -0.9), 20))
    parts.append(sh.box(ACCENT, (0, 8.0, -0.42), (0.9, 0.6, 0.1), 0.02, detail=1))
    for x, z in ((-6, -4), (6, -4), (0, 7)):
        parts += sh.tube(DARK, [(0, 13.0, 0), (x, 0.0, z)], 0.02, 4, detail=0)
    return {"radio_mast": parts}


def lamp_post():
    parts = [sh.cylinder(DARK, (0, 0, 0), (0, 0.25, 0), 0.22, 10),
             sh.cylinder(BARE, (0, 0.25, 0), (0, 3.45, 0), 0.07, 8),
             sh.cylinder(WORN, (0, 3.68, 0), (0, 3.8, 0), 0.28, 10, 0.1, detail=1)]
    for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        parts += sh.tube(DARK, [(x * 0.13, 3.45, z * 0.13), (x * 0.13, 3.7, z * 0.13)], 0.015, 4, detail=0)
    return {"lamp_post": parts}


def skiff():
    """A small craft, seen only going over: a flat hull, two engines and fins. About 14 m long, nose towards -Z."""
    hull = [[(-0.2, -0.1, -7.0), (0.2, -0.1, -7.0), (0.15, 0.15, -6.8), (-0.15, 0.15, -6.8)],
            [(-1.6, -0.5, -2.0), (1.6, -0.5, -2.0), (1.0, 0.9, -1.8), (-1.0, 0.9, -1.8)],
            [(-2.0, -0.6, 4.0), (2.0, -0.6, 4.0), (1.3, 1.1, 4.0), (-1.3, 1.1, 4.0)],
            [(-1.2, -0.4, 6.5), (1.2, -0.4, 6.5), (0.8, 0.6, 6.5), (-0.8, 0.6, 6.5)]]
    parts = [sh.loft(HULL, hull)]
    for side in (-1, 1):
        wing = [(-0.12, -0.5), (0.12, -0.5), (0.05, 5.0), (-0.05, 5.0)]  # (y, z)
        low, high = sorted((side * 1.4, side * 5.2))
        parts.append(sh.prism(WORN, wing, low, high, 0))
        parts.append(sh.cylinder(DARK, (side * 2.3, 0.0, 1.5), (side * 2.3, 0.0, 6.8), 0.65, 14))
        parts.append(sh.cylinder(GLOW, (side * 2.3, 0.0, 6.8), (side * 2.3, 0.0, 6.95), 0.45, 14, detail=1))
        parts.append(sh.box(ACCENT, (side * 1.0, 1.5, 4.8), (0.14, 1.6, 2.0), 0.03, (0, 0, -side * 20)))
    parts.append(sh.box(GLASS, (0, 0.75, -2.8), (1.2, 0.45, 2.0), 0.15, (-18, 0, 0)))
    return {"skiff": parts}


def hauler(rng):
    """An ore hauler: a command head, a long spine of cargo boxes and four engines. About 46 m long."""
    parts = [sh.box(HULL, (0, 0.5, -19.0), (7.0, 5.0, 8.0), 1.2),
             sh.box(GLASS, (0, 1.8, -23.05), (5.0, 1.2, 0.2), detail=1),
             sh.box(BARE, (0, -0.5, 0.0), (2.0, 2.0, 32.0), 0.3)]
    for k in range(5):
        z = -11.5 + k * 5.6
        for side in (-1, 1):
            material = (WORN, HULL, ACCENT, DARK)[rng.integers(4)]
            parts.append(sh.box(material, (side * 2.9, -0.5 + rng.uniform(-0.2, 0.2), z), (3.6, 3.8, 4.9), 0.2))
            parts.append(sh.box(DARK, (side * 4.72, -0.5, z), (0.12, 0.25, 4.6), detail=1))
    parts.append(sh.box(WORN, (0, 0.0, 18.5), (8.0, 5.0, 6.0), 0.8))
    for x in (-2.4, 2.4):
        for y in (-1.3, 1.3):
            parts.append(sh.cylinder(DARK, (x, y, 21.0), (x, y, 23.5), 1.05, 14, 1.25))
            parts.append(sh.cylinder(GLOW, (x, y, 23.5), (x, y, 23.65), 0.85, 14, detail=1))
    for x in np.arange(-2.4, 2.5, 1.2):
        parts.append(sh.box(GLOW, (x, 0.2, -23.05), (0.5, 0.25, 0.1), detail=1))
    parts += sh.tube(BARE, [(0, 3.0, -18.0), (0, 7.0, -17.0)], 0.15, 6)
    return {"hauler": parts}


# --- Mineral deposits ----------------------------------------------------------------------------------------------
# Origin on the ground. One variant for each mineral, named after its scannable (game/data/discoveries.ini): lumps of
# rock with the mineral breaking out of them, in a shape that tells them apart at a distance.
def chunk(rng, material, centre, radius, squash=1.0, points=7, detail=2):
    """An irregular faceted lump."""
    rings = []
    for level, width in ((-0.8, 0.55), (-0.2, 1.0), (0.45, 0.8), (0.9, 0.3)):
        angles = (np.arange(points) + rng.uniform(-0.25, 0.25, points)) * 2 * np.pi / points
        reach = radius * width * rng.uniform(0.75, 1.15, points)
        ring = np.stack([np.cos(angles) * reach, np.full(points, level * radius * squash),
                         np.sin(angles) * reach], axis=1)
        rings.append(ring + centre)
    return sh.loft(material, rings, detail)


def crystal(material, base, direction, length, radius, sides=6, detail=2):
    """A prism that ends in a point."""
    side, up, d = sh.frame_of(direction)
    base = np.asarray(base, float)
    rings = [sh.circle(base, side, up, radius, sides), sh.circle(base + d * length * 0.72, side, up, radius * 0.9, sides),
             sh.circle(base + d * length, side, up, radius * 0.06, sides)]
    return sh.loft(material, rings, detail)


def cluster(rng, material, count, length, radius, lean, sides=6):
    """Crystals splaying from one root. The first is the tallest and nearly upright."""
    parts = []
    for k in range(count):
        a = k * 2.4 + rng.uniform(-0.4, 0.4)
        out = 0.0 if k == 0 else rng.uniform(0.5, 1.0)
        base = (np.cos(a) * out * 0.45, 0.1, np.sin(a) * out * 0.45)
        direction = (np.cos(a) * out * lean, 1.0, np.sin(a) * out * lean)
        size = 1.0 if k == 0 else rng.uniform(0.4, 0.75)
        parts.append(crystal(material, base, direction, length * size, radius * (0.5 + 0.5 * size), sides,
                             2 if k < 4 else 1))
    return parts


def lumps(rng, material, count, spread, low, high, squash=0.8):
    parts = []
    for k in range(count):
        a = k * 2.4
        out = spread * np.sqrt(k / count)
        radius = rng.uniform(low, high)
        parts.append(chunk(rng, material, (np.cos(a) * out, radius * 0.45, np.sin(a) * out), radius, squash,
                           detail=2 if k < 4 else 1))
    return parts


def deposits():
    rock = "craft_ore_rock"
    variants = {}

    def add(name, seed, make):
        rng = np.random.default_rng(seed)
        # A ring of broken host rock, partly sunk, so that no deposit floats on uneven ground.
        base = lumps(rng, rock, 6, 0.8, 0.22, 0.42, 0.6)
        variants[name] = base + make(rng)

    # A heap tall enough to stand clear of grass and of ground that rises on one side.
    add("ferrite", 11, lambda rng: [chunk(rng, "craft_ore_ferrite", (0, 0.65, 0), 0.6, 1.1),
                                    chunk(rng, "craft_ore_ferrite", (0.1, 1.3, 0.05), 0.32, 1.0),
                                    chunk(rng, "craft_ore_ferrite", (-0.55, 0.55, 0.25), 0.4, 1.0),
                                    chunk(rng, "craft_ore_ferrite", (0.45, 0.45, -0.45), 0.42, 1.0),
                                    *lumps(rng, "craft_ore_ferrite", 6, 0.9, 0.18, 0.3, 1.0)])
    add("lumen_quartz", 12, lambda rng: cluster(rng, "craft_ore_lumen_quartz", 8, 1.5, 0.17, 0.6))
    add("ilmenite", 13, lambda rng: [
        sh.box("craft_ore_ilmenite", (np.cos(k * 2.4) * 0.3, 0.25 + 0.09 * k, np.sin(k * 2.4) * 0.3),
               (0.75 - 0.05 * k, 0.16, 0.6 - 0.04 * k), 0.03,
               (rng.uniform(-18, 18), rng.uniform(0, 180), rng.uniform(-18, 18))) for k in range(7)])
    add("impact_glass", 14, lambda rng: cluster(rng, "craft_ore_impact_glass", 9, 1.1, 0.16, 1.1, 3))
    add("rock_salt", 15, lambda rng: [
        sh.box("craft_ore_rock_salt", (np.cos(k * 2.4) * 0.12 * k, 0.28 + (0.3 if k == 0 else 0.0),
                                       np.sin(k * 2.4) * 0.12 * k), (s, s, s), 0.04,
               (rng.uniform(-25, 25), rng.uniform(0, 90), rng.uniform(-25, 25)))
        for k, s in enumerate((0.62, 0.45, 0.4, 0.36, 0.3, 0.28))])
    add("sunstone", 16, lambda rng: cluster(rng, "craft_ore_sunstone", 6, 0.9, 0.24, 0.8, 5))
    add("clathrate", 17, lambda rng: lumps(rng, "craft_ore_clathrate", 7, 0.5, 0.3, 0.55, 1.3))
    add("cryolite", 18, lambda rng: cluster(rng, "craft_ore_cryolite", 7, 1.3, 0.22, 0.7, 4))
    return variants


# --- The Wardens, a salvage crate and the wrecks' distress masts ---------------------------------------------------
def warden():
    """A patrol machine, hovering. Origin at its eye, which looks along -Z. One variant for each colour of the eye."""
    def build(eye):
        parts = [sh.cylinder(HULL, (0, 0, -0.34), (0, 0, 0.3), 0.36, 10, 0.3),
                 sh.cylinder(DARK, (0, 0, -0.46), (0, 0, -0.34), 0.25, 12, 0.3),
                 sh.cylinder(eye, (0, 0, -0.5), (0, 0, -0.46), 0.15, 12),
                 sh.box(ACCENT, (0, 0.33, 0.02), (0.34, 0.1, 0.5), 0.03),
                 sh.box(DARK, (0, -0.4, 0.05), (0.3, 0.22, 0.4), 0.05),
                 sh.cylinder(BARE, (0.12, 0.34, 0.2), (0.16, 0.85, 0.3), 0.012, 6, detail=1),
                 sh.box(eye, (0.16, 0.87, 0.3), (0.05, 0.05, 0.05), detail=1)]
        for side in (-1, 1):
            # An arm out to a ducted thruster, lit from below, and a jointed leg hanging under the body.
            parts.append(sh.box(DARK, (side * 0.45, 0.02, 0.06), (0.34, 0.1, 0.18), 0.02))
            parts.append(sh.revolve(WORN, [(0.0, 0.17), (0.0, 0.29), (0.26, 0.31), (0.26, 0.19)],
                                    (side * 0.82, -0.1, 0.06), (0, 1, 0), 14))
            parts.append(sh.cylinder(GLOW, (side * 0.82, -0.04, 0.06), (side * 0.82, 0.0, 0.06), 0.16, 12, detail=1))
            parts += sh.tube(BARE, [(side * 0.18, -0.48, 0.05), (side * 0.36, -0.74, 0.14),
                                    (side * 0.28, -1.05, -0.02)], 0.035, 6)
            parts.append(sh.box(DARK, (side * 0.28, -1.09, -0.02), (0.09, 0.08, 0.16), 0.02, detail=1))
        return parts
    return {"calm": build(EYE), "alert": build(RED)}


def crate():
    """Cargo off the Meridian. Origin on the floor under its middle."""
    parts = [sh.box(WORN, (0, 0.42, 0), (1.3, 0.72, 0.85), 0.05)]
    for x in (-0.62, 0.62):
        for z in (-0.4, 0.4):
            parts.append(sh.box(DARK, (x, 0.42, z), (0.14, 0.84, 0.14), 0.02, detail=1))
    for x in (-0.32, 0.32):
        parts.append(sh.box(ACCENT, (x, 0.42, 0), (0.12, 0.75, 0.89), 0.01))
    parts.append(sh.box(BARE, (0, 0.8, 0), (0.6, 0.06, 0.45), 0.02, detail=1))
    parts.append(sh.box(RED, (0, 0.56, -0.44), (0.16, 0.07, 0.03)))
    for side in (-1, 1):
        parts += sh.tube(BARE, [(side * 0.66, 0.6, -0.22), (side * 0.76, 0.56, -0.2), (side * 0.76, 0.56, 0.2),
                                (side * 0.66, 0.6, 0.22)], 0.025, 6, detail=1)
    return {"crate": parts}


def mast():
    """The Meridian's emergency beacon, thrown clear and still standing. Origin on the ground. `lit` flashes until the
    site has been searched; `dark` is left afterwards."""
    def build(lamp):
        parts = [sh.box(WORN, (0, 0.35, 0), (1.6, 0.9, 1.6), 0.15, (4, 25, -3))]
        top = 30.0
        for k in range(3):
            a = k * 2 * np.pi / 3
            foot = np.array((np.cos(a) * 1.1, 0.0, np.sin(a) * 1.1))
            head = np.array((np.cos(a) * 0.16, top, np.sin(a) * 0.16))
            parts += sh.tube(BARE, [foot, head], 0.07, 6)
            for rung in range(1, 7):
                t, u = rung / 7, (k + 1) * 2 * np.pi / 3
                other = np.array((np.cos(u) * (1.1 - 0.94 * t), top * t, np.sin(u) * (1.1 - 0.94 * t)))
                parts += sh.tube(DARK, [foot + (head - foot) * t, other], 0.035, 5, detail=1)
        parts.append(sh.cylinder(ACCENT, (0, top, 0), (0, top + 0.6, 0), 1.1, 12))
        parts.append(sh.cylinder(lamp, (0, top + 0.6, 0), (0, top + 2.2, 0), 0.85, 12))
        parts.append(sh.cylinder(ACCENT, (0, top + 2.2, 0), (0, top + 2.6, 0), 1.1, 12))
        return parts
    return {"lit": build(RED), "dark": build(DARK)}


# --- What the player holds on foot ---------------------------------------------------------------------------------
def scanner():
    """A hand scanner held in a gloved hand, seen from behind by the one holding it. Origin at the grip; -Z is away from
    the player, and the screen faces back at them. `scanning` lights the lens and the screen."""
    def build(screen, lens):
        lean = (-18, 0, 0)
        parts = [sh.box(WORN, (0, 0.075, -0.02), (0.115, 0.085, 0.06), 0.012, lean),
                 sh.box(DARK, (0, 0.078, 0.013), (0.092, 0.062, 0.008), 0.003, lean),
                 sh.box(screen, (0, 0.079, 0.0185), (0.076, 0.046, 0.004), 0.001, lean),
                 sh.box(ACCENT, (0, 0.122, -0.034), (0.1, 0.012, 0.045), 0.004, lean),
                 sh.cylinder(DARK, (0.022, 0.085, -0.045), (0.022, 0.092, -0.11), 0.022, 10),
                 sh.cylinder(lens, (0.022, 0.092, -0.11), (0.022, 0.0926, -0.116), 0.015, 10),
                 sh.cylinder(BARE, (-0.045, 0.11, -0.04), (-0.05, 0.17, -0.06), 0.004, 6),
                 sh.cylinder(DARK, (0, -0.045, 0.006), (0, 0.04, -0.008), 0.02, 10)]
        # The glove: the palm behind the grip, fingers wrapped round its front, the thumb up one side.
        parts.append(sh.box(SEAT, (0.012, -0.012, 0.035), (0.075, 0.085, 0.04), 0.018, (0, 12, 0)))
        for k in range(4):
            y = 0.022 - 0.021 * k
            parts += sh.tube(SEAT, [(0.042, y, 0.03), (0.03, y - 0.002, -0.022), (-0.022, y - 0.004, -0.024)],
                             0.0105, 8, detail=0)
        parts += sh.tube(SEAT, [(-0.02, -0.012, 0.045), (-0.042, 0.03, 0.02), (-0.038, 0.055, 0.004)], 0.012, 8, detail=0)
        # The sleeve, running back and down out of the picture, with a cuff.
        wrist, elbow = np.array((0.035, -0.055, 0.06)), np.array((0.19, -0.27, 0.27))
        parts.append(sh.cylinder(DARK, wrist, mix(wrist, elbow, 0.12), 0.043, 12))
        parts.append(sh.cylinder(ACCENT, mix(wrist, elbow, 0.12), mix(wrist, elbow, 0.2), 0.047, 12))
        parts.append(sh.cylinder(SEAT, mix(wrist, elbow, 0.2), elbow, 0.046, 12, 0.062))
        return parts
    return {"idle": build(GLOW, GLASS), "scanning": build(EYE, EYE)}


# --- Output --------------------------------------------------------------------------------------------------------
def anchors_text(wrecks):
    """Where the game finds doors and things to use, in each model's own metres."""
    lines = ["# Written by tools/assets/build_craft.py. Positions in model space, metres, +Y up.",
             "# The way in of every wreck faces +Z. Names of things to use match game/data/first_planet.ini.", "",
             "[ship]", "hatch = -2 -1 -1", f"cockpit_eye = {SHIP_EYE[0]:g} {SHIP_EYE[1]:g} {SHIP_EYE[2]:g}",
             "", "[station]", f"berth = {BERTH[0]:g} {BERTH[1]:g} {BERTH[2]:g}"]
    used = {"wreck_bow": "bow_manifest", "wreck_habitat": "habitat_recorder", "wreck_core": "core_engine"}
    for name, (length, high) in wrecks.items():
        use_z = -length / 2 + (4.8 if name == "wreck_core" else 3.0)
        guards = [(-10.0, 0, length / 2 + 4), (11.0, 0, 2.0), (-9.0, 0, -length / 2 - 8)]
        lines += ["", f"[{name}]", f"entrance = 0 0 {length / 2 + 2.5:g}",
                  f"{used[name]} = 0 {FLOOR + 1.2:g} {use_z:g}",
                  f"scan = {high[0]:.2f} {high[1]:.2f} {high[2]:.2f}"]
        lines += [f"guard_{i + 1} = {x:g} {y:g} {z:g}" for i, (x, y, z) in enumerate(guards)]
    return "\n".join(lines) + "\n"


def solids(parts):
    """A box for every part that is big enough to stop someone; small fittings can be walked through."""
    return [box for p in parts
            if p.detail >= 1 and np.ptp(p.faces.reshape(-1, 3), axis=0).max() > 0.6
            for box in getattr(p, "boxes", None) or [collision.around_solid(p.faces)]]


def build(assets_dir):
    models = {"ship": ship(), "ship_mule": ship_mule(), "ship_dart": ship_dart(), "hover_bike": bike(),
              "station": station(), "deposits": deposits(), "warden": warden(), "crate": crate(), "mast": mast(),
              "scanner": scanner(),
              "habitat": habitat(), "radio_mast": radio_mast(), "lamp_post": lamp_post(), "skiff": skiff(),
              "hauler": hauler(np.random.default_rng(11))}
    wrecks = {}
    for name, make in (("wreck_bow", wreck_bow), ("wreck_habitat", wreck_habitat), ("wreck_core", wreck_core)):
        parts, length, high = make()
        models[name] = {name: parts}
        wrecks[name] = (length, high)
    target = assets_dir / "models"
    target.mkdir(parents=True, exist_ok=True)
    for name, variants in models.items():
        (target / f"{name}.emodel").write_bytes(sh.model(variants, TILES))
        if name not in ("deposits", "warden", "crate", "mast", "scanner"):
            collision.write(assets_dir, name, {variant: solids(parts) for variant, parts in variants.items()})
    (assets_dir / "models_anchors.ini").write_text(anchors_text(wrecks), encoding="utf-8", newline="\n")
    return models


def main(argv=None, assets_dir=bt.ASSETS):
    parser = argparse.ArgumentParser(description="Build the ship, wrecks, bike, station and deposits.")
    parser.parse_args(argv)
    build(assets_dir)
    return 0


if __name__ == "__main__":
    main()
