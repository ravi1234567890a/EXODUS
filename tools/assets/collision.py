"""Oriented boxes for engine/physics/collider.h, fitted to the solids and meshes of a model."""
import numpy as np


def quaternion(m):
    """(x, y, z, w) of a rotation matrix whose columns are the box axes."""
    t = np.trace(m)
    if t > 0:
        s = np.sqrt(t + 1) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, s / 4]
    else:
        i = int(np.argmax(np.diag(m)))
        j, k = (i + 1) % 3, (i + 2) % 3
        s = np.sqrt(1 + m[i, i] - m[j, j] - m[k, k]) * 2
        q = [0.0] * 4
        q[i], q[j], q[k] = s / 4, (m[j, i] + m[i, j]) / s, (m[k, i] + m[i, k]) / s
        q[3] = (m[k, j] - m[j, k]) / s
    q = np.array(q)
    return q / np.linalg.norm(q)


def fit(points, axes):
    """(centre, half extents, axes) of the box with these axes (as columns) around the points."""
    local = points @ axes
    low, high = local.min(0), local.max(0)
    return axes @ ((low + high) / 2), (high - low) / 2, axes


def around_solid(faces):
    """The smallest box that lies flat on one of the solid's faces and runs along one of that face's edges."""
    points = faces.reshape(-1, 3)
    best = fit(points, np.eye(3))
    volume = np.prod(best[1] * 2 + 0.01)
    normals = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    seen = set()
    for face, normal in zip(faces, normals):
        length = np.linalg.norm(normal)
        if length < 1e-9:
            continue
        n = normal / length
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edge = face[b] - face[a]
            edge = edge - n * (edge @ n)
            if np.linalg.norm(edge) < 1e-6:
                continue
            e = edge / np.linalg.norm(edge)
            key = (tuple(np.round(np.abs(n), 3)), tuple(np.round(np.abs(e), 3)))
            if key in seen:
                continue
            seen.add(key)
            box = fit(points, np.stack([n, e, np.cross(n, e)], axis=1))
            if np.prod(box[1] * 2 + 0.01) < volume:
                best, volume = box, np.prod(box[1] * 2 + 0.01)
    return best


def principal(points):
    _, axes = np.linalg.eigh(np.cov(points.T))
    if np.linalg.det(axes) < 0:
        axes[:, 0] *= -1
    return fit(points, axes)


def around_surface(triangles, limit=8, small=0.6):
    """Boxes around a scanned surface: split the largest box across its longest side until all are small."""
    # Points spread over every triangle, so that a split does not leave a gap between large ones.
    steps = np.linspace(0, 1, 5)
    weights = np.array([(a, b, 1 - a - b) for a in steps for b in steps if a + b <= 1.0001])
    points = np.einsum("sk,tkx->tsx", weights, triangles).reshape(-1, 3)
    extent = np.ptp(points, axis=0).max()
    groups = [(points, principal(points))]
    while len(groups) < limit:
        number = max(range(len(groups)), key=lambda i: groups[i][1][1].max())
        points, (centre, half, axes) = groups[number]
        if half.max() * 2 <= max(small, extent / 3):
            break
        along = (points - centre) @ axes[:, np.argmax(half)]
        parts = [points[along <= 0], points[along > 0]]
        if min(len(p) for p in parts) < 4:
            break
        groups[number:number + 1] = [(p, principal(p)) for p in parts]
    return [box for _, box in groups]


def text(colliders):
    """colliders: {variant name: [(centre, half extents, axes)]}."""
    lines = ["# Written by tools/assets/collision.py. Per box: centre, half extents, rotation (x y z w).", ""]
    for name, boxes in colliders.items():
        lines.append(f"[{name}]")
        for i, (centre, half, axes) in enumerate(boxes):
            numbers = [*centre, *np.maximum(half + 0.002, 0.02), *quaternion(axes)]  # no slits where boxes meet
            lines.append(f"box{i} = " + " ".join(f"{x:.4f}" for x in numbers))
        lines.append("")
    return "\n".join(lines)


def write(assets_dir, model, colliders):
    folder = assets_dir / "collision"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / f"{model}.ini").write_text(text(colliders), encoding="utf-8", newline="\n")
