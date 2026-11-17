"""The .vma file: one animation, as the firmware embeds and plays it.

Layout (little-endian). The firmware reader is vmoji-fw/anim/animation.c; the two
must change together. The host test test_animations_embedded parses every
playlist file with the C reader, which keeps them honest (docs/animations.md).

    offset size field
    0      4    magic "VMA1"
    4      1    version (1)
    5      1    header size (36); frame data starts there
    6      1    slices
    7      1    cols
    8      1    rows
    9      1    encoding (0 = raw: one byte per column, bit z = height z)
    10     2    frame count
    12     2    frame duration, ms
    14     1    loops: at least this many per playlist turn (the firmware plays
                each clip about ANIM_PLAYLIST_SLOT_MS, in whole loops)
    15     1    flags: bit 0 = manual only (not in the auto playlist); others 0
    16     16   name, ASCII, NUL padded (at most 15 characters)
    32     4    CRC-32 (zlib) of bytes 0..31 followed by the frame data
    36     ...  frames, each slices * cols bytes
"""

from __future__ import annotations

import struct
import zlib
from pathlib import Path

import numpy as np

from .volume import NAME_MAX, Animation, pack_frame, unpack_frame

MAGIC = b"VMA1"
VERSION = 1
ENCODING_RAW = 0
FLAG_MANUAL = 0x01
_HEADER = struct.Struct("<4sBBBBBBHHBB16s")
HEADER_SIZE = _HEADER.size + 4  # plus the CRC

assert HEADER_SIZE == 36


class VmaError(ValueError):
    """The bytes are not a valid .vma file."""


def to_bytes(anim: Animation) -> bytes:
    name = anim.name.encode("ascii")
    head = _HEADER.pack(
        MAGIC, VERSION, HEADER_SIZE, anim.slices, anim.cols, anim.rows, ENCODING_RAW,
        len(anim.frames), anim.frame_ms, anim.loops, FLAG_MANUAL if anim.manual else 0,
        name.ljust(16, b"\0"),
    )
    data = b"".join(pack_frame(f) for f in anim.frames)
    crc = zlib.crc32(data, zlib.crc32(head)) & 0xFFFFFFFF
    return head + struct.pack("<I", crc) + data


def from_bytes(blob: bytes) -> Animation:
    if len(blob) < HEADER_SIZE:
        raise VmaError("shorter than the header")
    (magic, version, header_size, slices, cols, rows, encoding, count, frame_ms, loops,
     flags, name) = _HEADER.unpack_from(blob)
    if magic != MAGIC:
        raise VmaError(f"bad magic {magic!r}")
    if version != VERSION:
        raise VmaError(f"unsupported version {version}")
    if header_size < HEADER_SIZE or header_size > len(blob):
        raise VmaError(f"bad header size {header_size}")
    if encoding != ENCODING_RAW:
        raise VmaError(f"unsupported encoding {encoding}")
    if not (slices and cols and 1 <= rows <= 8 and count):
        raise VmaError("zero-sized animation")
    frame_bytes = slices * cols
    data = blob[header_size:]
    if len(data) != count * frame_bytes:
        raise VmaError(f"{len(data)} bytes of frames, expected {count * frame_bytes}")
    (stored_crc,) = struct.unpack_from("<I", blob, 32)
    crc = zlib.crc32(data, zlib.crc32(blob[:32])) & 0xFFFFFFFF
    if crc != stored_crc:
        raise VmaError(f"CRC mismatch: stored {stored_crc:08x}, computed {crc:08x}")
    if frame_ms == 0 or loops == 0:
        raise VmaError("zero frame time or loop count")
    raw_name = name.split(b"\0", 1)[0]
    if len(raw_name) > NAME_MAX:
        raise VmaError("name is not NUL terminated")
    if not raw_name or any(b < 0x20 or b > 0x7E for b in raw_name):
        raise VmaError("name is empty or not printable ASCII")
    frames = np.stack([
        unpack_frame(data[i * frame_bytes:(i + 1) * frame_bytes], slices, cols, rows)
        for i in range(count)
    ])
    try:
        return Animation(name=raw_name.decode("ascii"), frames=frames, frame_ms=frame_ms,
                         loops=loops, manual=bool(flags & FLAG_MANUAL))
    except ValueError as exc:  # anything Animation refuses is a bad file here
        raise VmaError(str(exc)) from exc


def write(anim: Animation, path: Path | str) -> Path:
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(to_bytes(anim))
    return path


def read(path: Path | str) -> Animation:
    return from_bytes(Path(path).read_bytes())
