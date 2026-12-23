"""Mesh processing for build_models.py: packing, tangents, levels of detail."""
import meshoptimizer
import numpy as np


def normalized(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-20)


def pack_octahedral(n):
    """Matches exo::render::packOctahedral: two snorm16, x in the low half."""
    n = normalized(np.asarray(n, np.float32))
    n = n / np.abs(n).sum(axis=1, keepdims=True)
    e = n[:, :2].copy()
    folded = (1 - np.abs(n[:, 1::-1])) * np.where(n[:, :2] >= 0, 1.0, -1.0)
    e = np.where(n[:, 2:3] < 0, folded, e)
    q = np.rint(np.clip(e, -1, 1) * 32767).astype(np.int16).view(np.uint16).astype(np.uint32)
    return q[:, 0] | (q[:, 1] << 16)


def tangents(positions, normals, uvs, indices):
    """Packed tangent per vertex. The lowest bit is set when the bitangent is -cross(normal, tangent).

    Normal maps are +Y up while texture v grows downwards, so the bitangent points towards falling v.
    """
    faces = indices.reshape(-1, 3)
    p, t = positions[faces].astype(np.float64), uvs[faces].astype(np.float64)
    e1, e2 = p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]
    d1, d2 = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    sign = np.sign(det)[:, None]
    along_u = normalized((e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) * sign)
    along_v = normalized((e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) * sign)
    total_u, total_v = np.zeros_like(positions, np.float64), np.zeros_like(positions, np.float64)
    for corner in range(3):
        np.add.at(total_u, faces[:, corner], along_u)
        np.add.at(total_v, faces[:, corner], along_v)
    n = normalized(normals.astype(np.float64))
    tangent = total_u - n * (total_u * n).sum(1, keepdims=True)
    # A vertex with no usable UV direction still needs some tangent at right angles to its normal.
    spare = np.cross(n, np.where(np.abs(n[:, :1]) < 0.9, [1.0, 0, 0], [0, 1.0, 0]))
    tangent = normalized(np.where(np.linalg.norm(tangent, axis=1, keepdims=True) > 1e-6, tangent, spare))
    negative = (np.cross(n, tangent) * total_v).sum(1) > 0
    return (pack_octahedral(tangent) & ~np.uint32(1)) | negative.astype(np.uint32)


def weld(vertices, indices):
    """Merge vertices that are identical in every attribute."""
    unique, inverse = np.unique(vertices, return_inverse=True)
    return unique, inverse.reshape(-1)[indices].astype(np.uint32)


def components(positions, indices):
    """Component number of each triangle. Triangles that touch at a position belong together."""
    _, same = np.unique(positions, axis=0, return_inverse=True)
    faces = same.reshape(-1)[indices].reshape(-1, 3)
    label = np.arange(int(faces.max()) + 1)
    while True:
        low = label[faces].min(axis=1)
        new = label.copy()
        # Hooking the roots, not only the vertices, keeps long chains such as stems from taking thousands of passes.
        for corner in range(3):
            np.minimum.at(new, label[faces[:, corner]], low)
        while True:
            jumped = new[new]
            if np.array_equal(jumped, new):
                break
            new = jumped
        if np.array_equal(new, label):
            break
        label = new
    return np.unique(label[faces[:, 0]], return_inverse=True)[1].reshape(-1)


def simplify(vertices, indices, target_triangles):
    """(indices, error in metres) from meshoptimizer. It stops early where the shape would suffer too much."""
    positions = np.ascontiguousarray(vertices["position"], np.float32)
    out = np.zeros_like(indices)
    error = np.zeros(1, np.float32)
    count = meshoptimizer.simplify(out, indices, positions, target_index_count=target_triangles * 3,
                                   target_error=0.05, result_error=error)
    return out[:count].copy(), float(error[0]) * float(meshoptimizer.simplify_scale(positions))


def thin(vertices, indices, keep_every):
    """For foliage, which edge collapses cannot reduce: keep every n-th leaf or blade and enlarge it.

    Stems and other long pieces are all kept at their size, and nothing moves outside the bounds it started in.
    Returns (vertices, indices, error in metres). The error is an estimate: the gaps left between the leaves,
    which keep growing as more are removed.
    """
    part = components(vertices["position"], indices)
    faces = indices.reshape(-1, 3)
    points = [vertices["position"][np.unique(faces[part == n])] for n in range(int(part.max()) + 1)]
    sizes = np.array([np.linalg.norm(np.ptp(p, axis=0)) for p in points])
    used = vertices["position"][indices]
    low, high = used.min(axis=0), used.max(axis=0)
    long = sizes > 0.25 * np.linalg.norm(high - low)
    # A fixed shuffle, so that the kept leaves are spread over the plant and the output is reproducible.
    order = np.random.default_rng(1).permutation(len(sizes))
    keep = long | (order % keep_every == 0)
    result = vertices.copy()
    scale = min(np.sqrt(keep_every), 2.5)
    for number in np.flatnonzero(keep & ~long):
        mine = np.unique(faces[part == number])
        centre = points[number].mean(axis=0)
        result["position"][mine] = np.clip(centre + (points[number] - centre) * scale, low, high)
    leaf = float(np.median(sizes[~long])) if (~long).any() else float(np.median(sizes))
    return result, faces[keep[part]].reshape(-1).astype(np.uint32), leaf * (float(np.sqrt(keep_every)) - 1)


def simplify_loosely(vertices, indices, target_triangles, target_error=0.1):
    """(indices, error in metres) ignoring how triangles are joined, for scans whose UV seams stop simplify()."""
    positions = np.ascontiguousarray(vertices["position"], np.float32)
    out = np.zeros_like(indices)
    error = np.zeros(1, np.float32)
    count = meshoptimizer.simplify_sloppy(out, indices, positions, target_index_count=target_triangles * 3,
                                          target_error=target_error, result_error=error)
    return out[:count].copy(), float(error[0]) * float(meshoptimizer.simplify_scale(positions))


def compact(vertices, submeshes):
    """submeshes: [(material, indices)]. Keeps only used vertices and orders both for the GPU caches."""
    joined, parts = [], []
    first = 0
    for material, indices in submeshes:
        ordered = np.zeros_like(indices)
        meshoptimizer.optimize_vertex_cache(ordered, indices, vertex_count=len(vertices))
        parts.append((material, first, len(ordered)))
        joined.append(ordered)
        first += len(ordered)
    joined = np.concatenate(joined)
    used, position = np.unique(joined, return_index=True)
    order = used[np.argsort(position)]  # first use first
    remap = np.zeros(len(vertices), np.uint32)
    remap[order] = np.arange(len(order), dtype=np.uint32)
    return vertices[order], remap[joined], parts
