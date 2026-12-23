"""Writes 2D textures as KTX 2.0 files, uncompressed on top of the GPU block format.

Specification: https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
"""
import struct

IDENTIFIER = b"\xabKTX 20\xbb\r\n\x1a\n"
SRGB, LINEAR = 2, 1  # transfer functions in the data format descriptor
# name -> (VkFormat, bytes per 4x4 block, descriptor colour model, transfer, samples)
# A sample is (channel id, first bit, bit count).
FORMATS = {
    "bc4": (139, 8, 131, LINEAR, [(0, 0, 64)]),
    "bc5": (141, 16, 132, LINEAR, [(0, 0, 64), (1, 64, 64)]),
    "bc7": (145, 16, 134, LINEAR, [(0, 0, 128)]),
    "bc7_srgb": (146, 16, 134, SRGB, [(0, 0, 128)]),
}


def data_format_descriptor(name):
    _, block_bytes, model, transfer, samples = FORMATS[name]
    size = 24 + 16 * len(samples)
    block = struct.pack("<IHHBBBB4B8B", 0, 2, size, model, 1, transfer, 0, 3, 3, 0, 0, block_bytes, *[0] * 7)
    for channel, first_bit, bits in samples:
        block += struct.pack("<HBBIII", first_bit, bits - 1, channel, 0, 0, 0xFFFFFFFF)
    return struct.pack("<I", 4 + size) + block


def key_values(pairs):
    data = b""
    for key, value in sorted(pairs.items()):
        entry = key.encode() + b"\0" + value.encode() + b"\0"
        data += struct.pack("<I", len(entry)) + entry + bytes(-len(entry) % 4)
    return data


def encode(name, width, height, levels, writer="EXODUS build_textures.py"):
    """levels is a list of block data, largest first."""
    vk_format, block_bytes = FORMATS[name][:2]
    for i, data in enumerate(levels):
        blocks = [(max(1, side >> i) + 3) // 4 for side in (width, height)]
        if len(data) != blocks[0] * blocks[1] * block_bytes:
            raise ValueError(f"level {i} has {len(data)} bytes")
    descriptor = data_format_descriptor(name)
    metadata = key_values({"KTXorientation": "rd", "KTXwriter": writer})
    descriptor_at = 80 + 24 * len(levels)
    metadata_at = descriptor_at + len(descriptor)
    end = metadata_at + len(metadata)
    # The smallest level comes first in the file, so a reader can stop early.
    index, body = [None] * len(levels), b""
    for i in reversed(range(len(levels))):
        body += bytes(-(end + len(body)) % block_bytes)
        index[i] = struct.pack("<QQQ", end + len(body), len(levels[i]), len(levels[i]))
        body += levels[i]
    header = IDENTIFIER + struct.pack("<9I", vk_format, 1, width, height, 0, 0, 1, len(levels), 0)
    header += struct.pack("<4I2Q", descriptor_at, len(descriptor), metadata_at, len(metadata), 0, 0)
    return header + b"".join(index) + descriptor + metadata + body
