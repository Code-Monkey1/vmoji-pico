from __future__ import annotations

import re

import numpy as np
import pytest

from voxelgen import animfile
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


def test_header_roundtrip_and_layout():
    anim = Animation("demo", random_frames(), frame_ms=40, loops=2, title="A demo",
                     manual=True)
    text = animfile.to_text(anim, "python -m voxelgen build demo")
    # Plain C: a comment first, the geometry check, the frames, the descriptor.
    assert text.startswith("// demo: A demo\n")
    assert "python -m voxelgen build demo" in text
    assert "_Static_assert(ANGULAR_SLICES == 12 && NB_COL == 8 && NB_ROW == 8," in text
    assert "static const uint8_t anim_demo_frames[3][96] = {" in text
    assert "static const AnimClip anim_demo = {" in text
    assert ".flags = 1," in text
    # The bytes are pack_frame's, in frame order.
    first = bytes(int(v, 16) for v in re.findall(r"0x([0-9a-f]{2})", text)[:96])
    assert first == pack_frame(anim.frames[0])
    back = animfile.from_text(text)
    assert back.name == "demo" and back.frame_ms == 40 and back.loops == 2
    assert back.manual and back.title == "A demo"
    assert np.array_equal(back.frames, anim.frames)


@pytest.mark.parametrize("mutate, message", [
    (lambda t: t.replace("_Static_assert", "_Static_asert"), "geometry"),
    (lambda t: t.replace("anim_demo_frames", "frames_demo"), "array"),
    (lambda t: t.replace("0x", "0y", 1), "bytes of frames"),
    (lambda t: t.replace(".frame_count = 3", ".frame_count = 4"), "frame_count"),
    (lambda t: t.replace(".frame_ms = 40", ".frame_ms = 0"), "frame_ms"),
    (lambda t: t.replace('.name = "demo"', '.name = "other"'), "name"),
    (lambda t: t.replace("    .loops = 1,\n", ""), "loops"),
])
def test_header_rejects_damage(mutate, message):
    text = animfile.to_text(Animation("demo", random_frames(), frame_ms=40))
    with pytest.raises(animfile.AnimFileError, match=message):
        animfile.from_text(mutate(text))


def test_names_must_be_c_identifiers():
    for bad in ("Heart", "3d", "a-b", "x" * 16, "playlist"):
        with pytest.raises(ValueError):
            animfile.to_text(Animation(bad, random_frames(1)))
    assert animfile.NAME_RE.match("x" * 15)


def test_write_never_replaces_a_hand_written_file(tmp_path):
    path = tmp_path / "mine.h"
    path.write_text("// my own header\n")
    with pytest.raises(animfile.AnimFileError, match="not written by voxelgen"):
        animfile.write(Animation("mine", random_frames(1)), path)
    assert path.read_text() == "// my own header\n"
    animfile.write(Animation("ok", random_frames(1)), tmp_path / "ok.h")
    animfile.write(Animation("ok", random_frames(2)), tmp_path / "ok.h")  # regenerating is fine
    assert len(animfile.read(tmp_path / "ok.h").frames) == 2


def test_reader_tolerates_hand_formatting_and_checks_frames_pointer():
    text = animfile.to_text(Animation("demo", random_frames(), frame_ms=40))
    loose = text.replace("    .flags = 0,\n", "    .flags=0\n")  # last field, no comma
    assert animfile.from_text(loose).frame_ms == 40
    with pytest.raises(animfile.AnimFileError, match="frames does not point"):
        animfile.from_text(text.replace("&anim_demo_frames[0][0]", "&other[0][0]"))


def test_source_comment_never_ends_in_a_backslash():
    text = animfile.to_text(Animation("demo", random_frames(1)), "x " * 41 + "\\ tail")
    assert not any(line.endswith("\\") for line in text.splitlines())


def test_playlist_parsing(tmp_path):
    path = tmp_path / "playlist.h"
    path.write_text('// "x.h" in a comment is ignored\n#include "a.h"\n/* #include "z.h" */\n'
                    '#include "b.h"\n#define VMOJI_PLAYLIST_ENTRIES \\\n    &anim_a, \\\n'
                    '    &anim_b\n')
    assert animfile.read_playlist(path) == (["a.h", "b.h"], ["a", "b"])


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


def test_timing_round_trip_and_stale_headers(geom):
    from voxelgen import lint

    anim = Animation("test", np.ones((1, 48, 8, 8), bool), geometry=geom)
    text = animfile.to_text(anim)
    back = animfile.from_text(text)
    assert back.geometry == geom
    for stale in (geom.with_(spin_ccw=False), geom.with_(col_weights=(5, 7, 3, 1, 1, 3, 5, 7))):
        assert any(f.level == "error" for f in lint.lint(back, stale))
    legacy = animfile.from_text(text.replace("VMOJI_WEIGHTS_MATCH", "OLD"))
    assert any(f.level == "error" for f in lint.lint(legacy, geom))
