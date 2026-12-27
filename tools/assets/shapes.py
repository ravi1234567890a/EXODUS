"""Hard-surface geometry for the craft that no free model source offers (see build_craft.py).

Everything is made of closed solids, wound counter-clockwise seen from outside, so it holds up with back faces
culled and from inside a cockpit or a wreck. Units are metres, +Y up, forward is -Z.
"""
import numpy as np

import emodel
import mesh

SMOOTH_ANGLE = 35.0  # degrees; faces meeting more sharply than this keep a hard edge


class Part:
    """Triangles of one solid. detail: the coarsest level of detail that still shows it (0, 1 or 2)."""

    def __init__(self, material, faces, detail=2):
        self.material, self.detail = material, detail
        self.faces = np.asarray(faces, np.float64).reshape(-1, 3, 3)


def signed_volume(faces):
    return float(np.einsum("ij,ij->", faces[:, 0], np.cross(faces[:, 1], faces[:, 2])) / 6)


def solid(material, faces, detail=2):
    """A closed solid; turns it right way out if it was described inside out."""
    part = Part(material, faces, detail)
    part.faces -= (centre := part.faces.reshape(-1, 3).mean(0))
    if signed_volume(part.faces) < 0:
        part.faces = part.faces[:, ::-1]
    part.faces = part.faces + centre
    return part


def fan(points):
    return [(points[0], points[i], points[i + 1]) for i in range(1, len(points) - 1)]


def skin(rings):
    """Quads between successive closed rings of equal length, as (a, b, c, d) with ring index and side index."""
    for i in range(len(rings) - 1):
        for j in range(len(rings[i])):
            k = (j + 1) % len(rings[i])
            yield i, j, (rings[i][j], rings[i][k], rings[i + 1][k], rings[i + 1][j])


def quad(a, b, c, d):
    return [(a, b, c), (a, c, d)]


def loft(material, rings, detail=2):
    """A solid through cross sections. Each ring is a convex outline with the same number of points."""
    rings = np.asarray(rings, np.float64)
    faces = [t for _, _, q in skin(rings) for t in quad(*q)]
    faces += fan(rings[0][::-1]) + fan(rings[-1])
    return solid(material, faces, detail)


def slab(material, corners, normal, thickness, bevel=0.0, detail=2):
    """A plate on a flat convex outline, standing `thickness` out along normal, its top edges bevelled."""
    corners = np.asarray(corners, np.float64)
    normal = mesh.normalized(np.asarray(normal, np.float64))
    centre = corners.mean(0)
    top = corners + (centre - corners) * min(bevel / max(np.linalg.norm(corners - centre, axis=1).min(), 1e-6), 0.4)
    return loft(material, [corners, top + normal * thickness], detail)


def prism(material, outline, low, high, axis=1, bevel=0.0, detail=2):
    """A convex 2D outline pushed along an axis. The outline gives the other two coordinates in x, y, z order."""
    outline = np.asarray(outline, np.float64)
    other = [i for i in range(3) if i != axis]

    def ring(at, shrink):
        points = np.zeros((len(outline), 3))
        centre = outline.mean(0)
        reach = np.linalg.norm(outline - centre, axis=1)[:, None]
        points[:, other] = centre + (outline - centre) * np.maximum(1 - shrink / np.maximum(reach, 1e-6), 0.3)
        points[:, axis] = at
        return points

    bevel = min(bevel, (high - low) / 3)
    if bevel <= 0:
        return loft(material, [ring(low, 0), ring(high, 0)], detail)
    return loft(material, [ring(low, bevel), ring(low + bevel, 0), ring(high - bevel, 0), ring(high, bevel)], detail)


def rotation(x=0.0, y=0.0, z=0.0):
    """Degrees about X, then Y, then Z."""
    cx, sx, cy, sy, cz, sz = (f(np.radians(a)) for a in (x, y, z) for f in (np.cos, np.sin))
    return (np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
            @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]]))


def box(material, centre, size, bevel=0.0, turn=(0, 0, 0), detail=2):
    hx, hy, hz = np.asarray(size, np.float64) / 2
    part = prism(material, [(-hx, -hz), (hx, -hz), (hx, hz), (-hx, hz)], -hy, hy, 1, bevel, detail)
    part.faces = part.faces @ rotation(*turn).T + np.asarray(centre, np.float64)
    return part


def frame_of(direction):
    d = mesh.normalized(np.asarray(direction, np.float64))
    side = mesh.normalized(np.cross(d, [0, 1.0, 0] if abs(d[1]) < 0.9 else [1.0, 0, 0]))
    return side, np.cross(d, side), d


def circle(centre, side, up, radius, sides):
    angles = (np.arange(sides) + 0.5) * 2 * np.pi / sides
    return centre + radius * (np.cos(angles)[:, None] * side + np.sin(angles)[:, None] * up)


def cylinder(material, start, end, radius, sides=12, end_radius=None, detail=2):
    start, end = np.asarray(start, np.float64), np.asarray(end, np.float64)
    side, up, _ = frame_of(end - start)
    return loft(material, [circle(start, side, up, radius, sides),
                           circle(end, side, up, radius if end_radius is None else end_radius, sides)], detail)


def tube(material, points, radius, sides=8, detail=2):
    """A pipe along a path: one capped cylinder per segment, which overlap slightly at the bends."""
    parts = []
    for a, b in zip(points[:-1], points[1:]):
        a, b = np.asarray(a, np.float64), np.asarray(b, np.float64)
        along = mesh.normalized(b - a) * radius * 0.6
        parts.append(cylinder(material, a - along, b + along, radius, sides, detail=detail))
    return parts


def revolve(material, profile, centre, direction, sides=24, detail=2):
    """A ring-shaped solid: a closed outline of (distance along direction, radius) turned round the axis."""
    side, up, d = frame_of(direction)
    centre = np.asarray(centre, np.float64)
    rings = [circle(centre + d * along, side, up, radius, sides) for along, radius in profile]
    return solid(material, [t for _, _, q in skin(rings + rings[:1]) for t in quad(*q)], detail)


def mirrored(parts):
    """The same parts reflected across x = 0."""
    result = []
    for p in parts:
        faces = p.faces.copy()
        faces[..., 0] *= -1
        result.append(Part(p.material, faces[:, ::-1], p.detail))
    return result


def vertex_normals(faces):
    """Per corner: the area-weighted mean of the faces that meet there within SMOOTH_ANGLE of this one."""
    cross = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    unit = mesh.normalized(cross)
    _, point = np.unique(np.round(faces.reshape(-1, 3), 5), axis=0, return_inverse=True)
    meeting = [[] for _ in range(point.max() + 1)]
    for corner, p in enumerate(point.reshape(-1)):
        meeting[p].append(corner // 3)
    limit = np.cos(np.radians(SMOOTH_ANGLE))
    normals = np.empty((len(faces) * 3, 3))
    for corner, p in enumerate(point.reshape(-1)):
        near = np.array(meeting[p])
        near = near[unit[near] @ unit[corner // 3] >= limit]
        normals[corner] = cross[near].sum(0)
    return mesh.normalized(normals)


def box_uvs(faces, tile):
    """Texture coordinates in repeats, projected along the axis each face looks down most."""
    normal = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    axis = np.abs(normal).argmax(1)
    u_axis, v_axis = np.array([2, 0, 0])[axis], np.array([1, 2, 1])[axis]
    n = np.arange(len(faces))[:, None]
    u = faces[n, np.arange(3)[None], u_axis[:, None]]
    v = -faces[n, np.arange(3)[None], v_axis[:, None]]  # v grows downwards on walls
    return np.stack([u, v], axis=2) / tile


def build_lod(parts, materials, tiles, level):
    """(vertices, indices, submeshes) of the parts still visible at this level."""
    vertices, submeshes, count = [], [], 0
    for number, name in enumerate(materials):
        chosen = [p for p in parts if p.material == name and p.detail >= level]
        if not chosen:
            continue
        faces = np.concatenate([p.faces for p in chosen])
        area = np.linalg.norm(np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0]), axis=1)
        normals = np.concatenate([vertex_normals(p.faces[a > 1e-10]) for p, a in
                                  zip(chosen, np.split(area, np.cumsum([len(p.faces) for p in chosen])[:-1]))])
        faces = faces[area > 1e-10]
        uvs = box_uvs(faces, tiles[name]).reshape(-1, 2).astype(np.float32)
        positions = faces.reshape(-1, 3).astype(np.float32)
        plain = np.arange(len(positions), dtype=np.uint32)
        v = np.zeros(len(positions), emodel.VERTEX)
        v["position"], v["uv"], v["color"] = positions, uvs, 0xFFFFFFFF
        v["normal"] = mesh.pack_octahedral(normals)
        v["tangent"] = mesh.tangents(positions, normals.astype(np.float32), uvs, plain)
        welded, indices = mesh.weld(v, plain)
        submeshes.append((number, indices + np.uint32(count)))
        vertices.append(welded)
        count += len(welded)
    return mesh.compact(np.concatenate(vertices), submeshes)


def model(variants, tiles, errors=(0.0, 0.06, 0.4)):
    """variants: {name: [Part]}. Returns the bytes of an .emodel file whose origin is the parts' own."""
    materials = sorted({p.material for parts in variants.values() for p in parts})
    result = []
    for name, parts in variants.items():
        lods = []
        for level, error in enumerate(errors):
            if not any(p.detail >= level for p in parts):
                break
            vertices, indices, submeshes = build_lod(parts, materials, tiles, level)
            if lods and len(indices) > len(lods[-1]["indices"]) * 0.8:
                continue
            lods.append({"error": error, "vertices": vertices, "indices": indices, "submeshes": submeshes})
        points = lods[0]["vertices"]["position"]
        result.append({"name": name, "bounds": (points.min(0), points.max(0)), "lods": lods})
    return emodel.encode(materials, result)
