"""The .emodel file that engine/assets/model.h reads. Little endian throughout.

    "EXOM", u32 version, u32 variant count, u32 material count
    per material: string (u32 length, UTF-8 bytes), the stem of a file in assets/materials
    per variant:  string name, f32 bounds_min[3], f32 bounds_max[3], u32 lod count
      per lod:    f32 error in metres, u32 vertex count, u32 index count, u32 submesh count
                  submeshes (u32 material, u32 first index, u32 index count)
                  vertices (VERTEX below), then u32 indices
"""
import struct

import numpy as np

MAGIC, VERSION = b"EXOM", 1
# The same 32 bytes as shader::Vertex in shaders/shared/scene.h.
VERTEX = np.dtype([("position", "<f4", 3), ("normal", "<u4"), ("uv", "<f4", 2), ("tangent", "<u4"),
                   ("color", "<u4")])


def string(text):
    data = text.encode()
    return struct.pack("<I", len(data)) + data


def encode(materials, variants):
    """variants: [{name, bounds: (min, max), lods: [{error, vertices, indices, submeshes}]}]"""
    out = [MAGIC, struct.pack("<3I", VERSION, len(variants), len(materials))]
    out += [string(m) for m in materials]
    for variant in variants:
        low, high = variant["bounds"]
        out += [string(variant["name"]), struct.pack("<6fI", *low, *high, len(variant["lods"]))]
        for lod in variant["lods"]:
            vertices, indices = lod["vertices"], np.asarray(lod["indices"], "<u4")
            out.append(struct.pack("<f3I", lod["error"], len(vertices), len(indices), len(lod["submeshes"])))
            out += [struct.pack("<3I", *s) for s in lod["submeshes"]]
            out += [vertices.astype(VERTEX).tobytes(), indices.tobytes()]
    return b"".join(out)


def decode(data):
    """The inverse of encode, for tests and tools."""
    at = 0

    def take(layout):
        nonlocal at
        values = struct.unpack_from(layout, data, at)
        at += struct.calcsize(layout)
        return values

    def text():
        nonlocal at
        (length,) = take("<I")
        at += length
        return data[at - length:at].decode()

    def array(kind, count):
        nonlocal at
        values = np.frombuffer(data, kind, count, at)
        at += values.nbytes
        return values

    if data[:4] != MAGIC:
        raise ValueError("not an .emodel file")
    at = 4
    version, variant_count, material_count = take("<3I")
    if version != VERSION:
        raise ValueError(f"version {version}")
    materials = [text() for _ in range(material_count)]
    variants = []
    for _ in range(variant_count):
        name = text()
        *bounds, lod_count = take("<6fI")
        lods = []
        for _ in range(lod_count):
            error, vertex_count, index_count, submesh_count = take("<f3I")
            submeshes = [take("<3I") for _ in range(submesh_count)]
            lods.append({"error": error, "submeshes": submeshes, "vertices": array(VERTEX, vertex_count),
                         "indices": array("<u4", index_count)})
        variants.append({"name": name, "bounds": (np.array(bounds[:3]), np.array(bounds[3:])), "lods": lods})
    return materials, variants
