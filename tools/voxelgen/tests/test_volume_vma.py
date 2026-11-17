from __future__ import annotations

import struct
import zlib

import numpy as np
import pytest

from voxelgen import vma
from voxelgen.volume import (
    Animation,
    fill_ratio,
    neighbours_lit,
    pack_frame,
    shell,
    unpack_frame,
)


def random_frames(n=3, s=12, seed=1):
    return np.random.default_rng(seed).random((n, s, 8, 8)) < 0.3


def test_pack_bit_order():
    f = np.zeros((2, 8, 8), dtype=bool)
    f[0, 0, 0] = True  # slice 0, col 0, bottom row -> bit 0 of byte 0
    f[1, 7, 7] = True  # slice 1, col 7, top row -> bit 7 of byte 15
    data = pack_frame(f)
    assert len(data) == 16
    assert data[0] == 0x01 and data[15] == 0x80
    assert sum(data) == 0x81


def test_pack_roundtrip():
    f = random_frames(1)[0]
    assert np.array_equal(unpack_frame(pack_frame(f), 12, 8, 8), f)


def test_unpack_rejects_bits_above_the_rows():
    with pytest.raises(ValueError):
        unpack_frame(bytes([0x80] * 4), 2, 2, 7)


def test_vma_roundtrip_and_layout():
    anim = Animation("demo", random_frames(), frame_ms=40, loops=2)
    blob = vma.to_bytes(anim)
    assert len(blob) == 36 + 3 * 12 * 8
    assert blob[:4] == b"VMA1" and blob[4] == 1 and blob[5] == 36
    assert tuple(blob[6:10]) == (12, 8, 8, 0)
    assert struct.unpack_from("<HHBB", blob, 10) == (3, 40, 2, 0)
    assert blob[16:32] == b"demo".ljust(16, b"\0")
    crc = zlib.crc32(blob[36:], zlib.crc32(blob[:32])) & 0xFFFFFFFF
    assert struct.unpack_from("<I", blob, 32)[0] == crc
    assert blob[15] == 0
    assert vma.to_bytes(Animation("demo", random_frames(), manual=True))[15] == vma.FLAG_MANUAL
    assert vma.from_bytes(vma.to_bytes(Animation("m", random_frames(), manual=True))).manual
    back = vma.from_bytes(blob)
    assert back.name == "demo" and back.frame_ms == 40 and back.loops == 2
    assert np.array_equal(back.frames, anim.frames)


@pytest.mark.parametrize("mutate, message", [
    (lambda b: b[:20], "shorter"),
    (lambda b: b"XMA1" + b[4:], "magic"),
    (lambda b: b[:4] + b"\x02" + b[5:], "version"),
    (lambda b: b[:9] + b"\x01" + b[10:], "encoding"),
    (lambda b: b[:-1], "bytes of frames"),
    (lambda b: b[:-1] + bytes([b[-1] ^ 1]), "CRC"),
])
def test_vma_rejects_damage(mutate, message):
    blob = vma.to_bytes(Animation("demo", random_frames()))
    with pytest.raises(vma.VmaError, match=message):
        vma.from_bytes(mutate(blob))


def recrc(blob: bytes) -> bytes:
    crc = zlib.crc32(blob[36:], zlib.crc32(blob[:32])) & 0xFFFFFFFF
    return blob[:32] + struct.pack("<I", crc) + blob[36:]


def test_vma_rejects_unterminated_name():
    blob = vma.to_bytes(Animation("demo", random_frames()))
    with pytest.raises(vma.VmaError, match="NUL"):
        vma.from_bytes(recrc(blob[:16] + b"x" * 16 + blob[32:]))


def test_vma_header_can_grow():
    """Readers skip to header_size, so a later version can append fields."""
    blob = vma.to_bytes(Animation("demo", random_frames()))
    grown = blob[:5] + bytes([40]) + blob[6:36] + b"\0\0\0\0" + blob[36:]
    crc = zlib.crc32(grown[40:], zlib.crc32(grown[:32])) & 0xFFFFFFFF
    grown = grown[:32] + struct.pack("<I", crc) + grown[36:]
    assert vma.from_bytes(grown).name == "demo"


def test_animation_validation():
    frames = random_frames(1)
    with pytest.raises(ValueError):
        Animation("x" * 16, frames)
    with pytest.raises(ValueError):
        Animation("", frames)
    with pytest.raises(ValueError):
        Animation("ok", frames, frame_ms=0)
    with pytest.raises(ValueError):
        Animation("ok", frames, loops=0)
    a = Animation("ok", frames[0])  # a single frame is promoted
    assert a.frames.shape == (1, 12, 8, 8)


def test_shell_hollows_a_solid():
    full = np.ones((12, 8, 8), dtype=bool)
    s = shell(full)
    assert s[:, :, 0].all() and s[:, :, 7].all()  # bottom and top
    assert s[:, 0, :].all() and s[:, 7, :].all()  # outer columns
    assert not s[:, 3:5, 1:7].any()  # inside, around the axis
    single = np.zeros_like(full)
    single[0, 2, 3] = True
    assert np.array_equal(shell(single), single)


def test_neighbours_wrap_around_the_turn():
    f = np.zeros((12, 8, 8), dtype=bool)
    f[0, 2, 3] = True
    n = neighbours_lit(f)
    assert n[11, 2, 3] == 1 and n[1, 2, 3] == 1
    assert n[0, 1, 3] == 1 and n[0, 3, 3] == 1
    assert n[0, 2, 2] == 1 and n[0, 2, 4] == 1
    assert n.sum() == 6


def test_fill_ratio():
    f = np.zeros((2, 12, 8, 8), dtype=bool)
    f[1] = True
    assert list(fill_ratio(f)) == [0.0, 1.0]


@pytest.mark.parametrize("offset, value", [(12, 0), (13, 0), (14, 0), (16, 0xC3), (16, 0x01)])
def test_vma_bad_fields_raise_vma_error(offset, value):
    """Fields the firmware rejects are a VmaError here too, never a crash."""
    blob = bytearray(vma.to_bytes(Animation("demo", random_frames())))
    blob[offset] = value
    if offset in (12, 13):
        blob[12] = blob[13] = 0
    with pytest.raises(vma.VmaError):
        vma.from_bytes(recrc(bytes(blob)))
