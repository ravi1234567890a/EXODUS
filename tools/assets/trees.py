"""Levels of detail with fixed triangle budgets, for models that are drawn by the thousand (see "triangles" in
models.json).

Scanned trees have around a million triangles, nearly all in leaves that edge collapses cannot reduce. So wood (and
rock) is simplified, and foliage is replaced by flat cards: one per cluster of leaves, showing a piece of the model's
own leaf texture that one leaf or twig used.
"""
import numpy as np

import emodel
import mesh

WOOD_SHARE = 0.3  # of a level's triangles, when there is also foliage


def sprites(vertices, indices, mask, count=4):
    """UV rectangles (low, high) of the largest separate pieces: the leaves or twigs painted in the texture.

    mask is the alpha map, rows by columns. A rectangle that it fills (bark) or leaves nearly empty is no leaf.
    """
    part = mesh.components(vertices["position"], indices)
    uv = vertices["uv"][indices].reshape(-1, 3, 2)
    low, high = np.full((part.max() + 1, 2), np.inf), np.full((part.max() + 1, 2), -np.inf)
    for corner in range(3):
        np.minimum.at(low, part, uv[:, corner])
        np.maximum.at(high, part, uv[:, corner])
    size = high - low
    area = size[:, 0] * size[:, 1]
    covered = np.ones(len(area))
    if mask is not None:
        rows, columns = mask.shape[:2]
        for i in np.flatnonzero((area > 0.001) & (size.max(axis=1) <= 0.5)):
            (u0, v0), (u1, v1) = np.clip(low[i], 0, 1), np.clip(high[i], 0, 1)
            cut = mask[int(v0 * (rows - 1)):int(v1 * (rows - 1)) + 1, int(u0 * (columns - 1)):int(u1 * (columns - 1)) + 1]
            covered[i] = float((cut > 0.5).mean())
    leafy = (covered >= 0.12) & (covered <= 0.85) if mask is not None else np.ones(len(area), bool)
    chosen, seen = [], set()
    for i in np.argsort(-area * covered, kind="stable"):
        key = tuple(np.round(np.r_[low[i], high[i]], 2))
        # A rectangle wider than half the texture is a whole branch layout, not one sprite.
        if leafy[i] and area[i] > 0 and size[i].max() <= 0.5 and key not in seen:
            chosen.append((low[i], high[i]))
            seen.add(key)
            if len(chosen) == count:
                break
    return chosen or [(np.zeros(2), np.ones(2))]


def clusters(points, wanted):
    """(label per point, cell size) from the finest cubic grid with no more than `wanted` occupied cells."""
    from_corner = points - points.min(axis=0)
    extent = float(from_corner.max()) or 1.0

    def keys(cell):
        at = (from_corner / cell).astype(np.int64)
        return at[:, 0] << 42 | at[:, 1] << 21 | at[:, 2]  # one number per cell sorts far faster than three

    small, large = extent / 4096, extent * 1.01
    for _ in range(20):
        middle = np.sqrt(small * large)
        small, large = (small, middle) if len(np.unique(keys(middle))) <= wanted else (middle, large)
    return np.unique(keys(large), return_inverse=True)[1].reshape(-1), float(large)


def cards(vertices, indices, shapes, wanted):
    """(vertices, indices, cell size) of at most `wanted` quads that stand in for the foliage."""
    positions = vertices["position"].astype(np.float64)
    corners = positions[indices].reshape(-1, 3, 3)
    centroids = corners.mean(axis=1)
    label, cell = clusters(centroids, max(wanted, 1))
    count = label.max() + 1
    centres = np.zeros((count, 3))
    np.add.at(centres, label, centroids)
    centres /= np.bincount(label)[:, None]
    low, high = corners.reshape(-1, 3).min(axis=0), corners.reshape(-1, 3).max(axis=0)
    # A fixed seed, so that the output is reproducible.
    random = np.random.default_rng(1)
    outward = mesh.normalized(centres - (low + high) / 2)
    facing = mesh.normalized(outward * 0.5 + mesh.normalized(random.normal(size=(count, 3))))
    spin = mesh.normalized(random.normal(size=(count, 3)))
    across = mesh.normalized(np.cross(facing, spin))
    along = np.cross(facing, across)
    pick = random.integers(len(shapes), size=count)
    uv_low = np.array([shapes[i][0] for i in pick])
    uv_high = np.array([shapes[i][1] for i in pick])
    size = uv_high - uv_low
    aspect = np.sqrt(size[:, 0] / size[:, 1])[:, None]
    half_u, half_v = across * cell * 0.75 * aspect, along * cell * 0.75 / aspect
    signs = np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)])
    quad = centres[:, None] + signs[None, :, :1] * half_u[:, None] + signs[None, :, 1:] * half_v[:, None]
    quad = np.clip(quad, low, high).reshape(-1, 3)
    uv = (uv_low[:, None] + (signs[None] > 0) * size[:, None]).reshape(-1, 2)
    # Lit as a rounded crown rather than as separate flat cards.
    normals = np.repeat(mesh.normalized(outward + np.array([0, 0.5, 0])), 4, axis=0)
    faces = (np.arange(count)[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3])).reshape(-1).astype(np.uint32)
    result = np.zeros(count * 4, emodel.VERTEX)
    result["position"], result["uv"], result["color"] = quad, uv, 0xFFFFFFFF
    result["normal"] = mesh.pack_octahedral(normals)
    result["tangent"] = mesh.tangents(quad.astype(np.float32), normals, uv, faces)
    return result, faces, cell


def levels(submeshes, cutout, budgets, masks):
    """Same result as build_models.levels, with one level per triangle budget.

    A tree's error is the size of its leaf cards; what its wood loses is hidden inside the crown.
    """
    wood = [(m, v, i) for m, v, i in submeshes if not cutout[m]]
    leaves = [(m, v, i, sprites(v, i, masks[m])) for m, v, i in submeshes if cutout[m]]
    wood_total = sum(len(i) for _, _, i in wood) // 3
    leaf_total = sum(len(i) for *_, i, _ in leaves) // 3
    result = []
    for budget in budgets:
        parts, error, used = [], 0.0, 0
        allowed = int(budget * WOOD_SHARE) if leaves else budget
        for material, vertices, indices in wood:
            goal = max(len(indices) // 3 * allowed // wood_total, 1)
            if goal >= len(indices) // 3:
                fewer, deviation = indices, 0.0
            else:
                fewer, deviation = mesh.simplify(vertices, indices, goal)
                if len(fewer) // 3 > goal * 5 // 4:
                    # A trunk must give up its share however rough it gets, or no triangles are left for the leaves.
                    fewer, deviation = mesh.simplify_loosely(vertices, indices, goal, 1.0 if leaves else 0.1)
            if len(fewer):
                parts.append((material, vertices, fewer))
                used += len(fewer) // 3
                error = error if leaves else max(error, deviation)
        for material, vertices, indices, shapes in leaves:
            wanted = max((budget - used) * (len(indices) // 3) // leaf_total // 2, 4)
            quads, faces, cell = cards(vertices, indices, shapes, wanted)
            parts.append((material, quads, faces))
            if result:  # the finest level is what there is to compare with
                error = max(error, cell / 2)
        if result:
            # Too few triangles to go round: a level that saves nothing over the one before is not worth having.
            if sum(len(i) for _, _, i in parts) >= 0.8 * sum(len(i) for _, i in result[-1][2]):
                break
            error = max(error, result[-1][0] * 1.5, 0.001)
        offsets = np.cumsum([0] + [len(v) for _, v, _ in parts])
        result.append((error, np.concatenate([v for _, v, _ in parts]),
                       [(m, i + np.uint32(o)) for (m, _, i), o in zip(parts, offsets)]))
    return result
