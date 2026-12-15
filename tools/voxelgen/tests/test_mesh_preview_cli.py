from __future__ import annotations

import struct

import numpy as np
import pytest

from voxelgen import animfile, cli, mesh, preview
from voxelgen.sample import NORMAL, Sampler
from voxelgen.volume import Animation

CUBE_OBJ = """
v -1 -1 -1
v 1 -1 -1
v 1 1 -1
v -1 1 -1
v -1 -1 1
v 1 -1 1
v 1 1 1
v -1 1 1
f 1 4 3 2
f 5 6 7 8
f 1 2 6 5
f 2 3 7 6
f 3 4 8 7
f 4 1 5 8
"""


@pytest.fixture
def cube_tris(tmp_path):
    path = tmp_path / "cube.obj"
    path.write_text(CUBE_OBJ)
    return mesh.load_obj(path)


def test_obj_fans_quads(cube_tris):
    assert cube_tris.shape == (12, 3, 3)


def test_winding_number_inside_outside(cube_tris):
    pts = np.array([[0.0, 0.0, 0.0], [0.9, 0.9, 0.9], [1.5, 0.0, 0.0], [0.0, 0.0, -3.0]])
    w = np.abs(mesh.winding_number(pts, cube_tris))
    assert np.allclose(w[:2], 1.0, atol=1e-6)
    assert np.allclose(w[2:], 0.0, atol=1e-6)


def test_stl_binary_and_ascii(tmp_path, cube_tris):
    binary = tmp_path / "c.stl"
    with binary.open("wb") as fh:
        fh.write(b"\0" * 80 + struct.pack("<I", len(cube_tris)))
        for t in cube_tris:
            fh.write(struct.pack("<3f", 0, 0, 0) + t.astype("<f4").tobytes() + b"\0\0")
    assert np.allclose(mesh.load_stl(binary), cube_tris)
    ascii_ = tmp_path / "a.stl"
    lines = ["solid c"]
    for t in cube_tris:
        lines += ["facet normal 0 0 0", "outer loop"]
        lines += [f"vertex {x} {y} {z}" for x, y, z in t]
        lines += ["endloop", "endfacet"]
    ascii_.write_text("\n".join([*lines, "endsolid c"]))
    assert np.allclose(mesh.load_stl(ascii_), cube_tris)


def test_npz_sequence_and_fit(tmp_path, cube_tris):
    path = tmp_path / "seq.npz"
    tris = np.concatenate([cube_tris * 3, cube_tris * 3 + [0, 0, 1]])
    np.savez(path, tris=tris, offsets=np.array([0, 12, 24]), fps=np.array(10.0))
    seq = mesh.load(path)
    assert len(seq.frames) == 2 and seq.fps == 10.0
    assert not seq.fitted
    fitted = seq.fit()
    assert fitted.fitted
    pts = np.concatenate([f.reshape(-1, 3) for f in fitted.frames])
    assert np.max(np.hypot(pts[:, 0], pts[:, 1])) <= 0.95 + 1e-9
    assert np.max(np.abs(pts[:, 2])) <= 0.95 + 1e-9


def test_cli_mesh_respects_a_framed_export(tmp_path, cube_tris):
    """A VoxelVolume-framed export keeps its size; an unframed one is fitted."""
    small = cube_tris * 0.3  # a 0.6-wide cube in display space
    for flag, expect_outer in ((1, False), (0, True)):
        path = tmp_path / f"c{flag}.npz"
        np.savez(path, tris=small, offsets=np.array([0, 12]), fps=np.array(20.0),
                 fitted=np.array(flag))
        out = tmp_path / f"c{flag}.h"
        assert cli.main(["mesh", str(path), "--name", "c", "--out", str(out),
                         "--slices", "48"]) == 0
        anim = animfile.read(out)
        assert anim.frame_ms == 50
        assert anim.frames[0][:, [0, 7]].any() == expect_outer


def test_mesh_field_fills_the_cube(geom, cube_tris):
    tris = cube_tris * 0.5
    f = Sampler(geom, NORMAL).frame(mesh.mesh_field(tris))
    assert f.any()
    assert not f[:, [0, 7]].any()  # the outer columns are outside a 0.5 cube


def test_preview_images(geom):
    frame = np.zeros((48, 8, 8), dtype=bool)
    v = preview.Viewer(geom, 0, 20, 64)
    dark = np.asarray(v.render(frame))
    frame[:, 7, 4] = True
    lit = np.asarray(v.render(frame))
    assert dark.shape == (64, 64, 3)
    assert lit[..., 0].sum() > dark[..., 0].sum()
    assert preview.slices_image(frame).size[0] > 0


PLAYLIST = """// test playlist
#include "calib.h"
#include "rings.h"   // a comment
#define VMOJI_PLAYLIST_ENTRIES \\
    &anim_calib, \\
    &anim_rings
"""


def test_cli_build_check_info(tmp_path, capsys):
    out = tmp_path / "anims"
    assert cli.main(["build", "calib", "rings", "--out", str(out)]) == 0
    (out / "playlist.h").write_text(PLAYLIST)
    assert animfile.read_playlist(out / "playlist.h") == (["calib.h", "rings.h"],
                                                         ["calib", "rings"])
    assert cli.main(["info", str(out / "calib.h")]) == 0
    status = cli.main(["check", "--playlist", str(out / "playlist.h")])
    text = capsys.readouterr().out
    # The firmware's slice count decides whether these match; both outcomes print.
    assert ("ok" in text) == (status == 0)


def test_cli_check_reports_problems(tmp_path, capsys):
    animfile.write(Animation("a", np.ones((1, 48, 8, 8), bool)), tmp_path / "a.h")
    animfile.write(Animation("d", np.ones((1, 48, 8, 8), bool)), tmp_path / "d.h")
    (tmp_path / "b.h").write_text("// not an animation\n")
    (tmp_path / "playlist.h").write_text(
        '#include "a.h"\n#include "b.h"\n#include "c.h"\n#include "d.h"\n'
        "#define VMOJI_PLAYLIST_ENTRIES &anim_a, &anim_e\n")
    assert cli.main(["check", "--playlist", str(tmp_path / "playlist.h")]) == 1
    text = capsys.readouterr().out
    assert "b.h" in text            # unparsable
    assert "c.h" in text            # missing
    assert "anim_e" in text         # listed, never included
    assert "d.h is included but listed 0 times" in text


def test_cli_text(tmp_path):
    out = tmp_path / "t.h"
    assert cli.main(["text", "HI", "--name", "hi", "--out", str(out), "--slices", "48"]) == 0
    anim = animfile.read(out)
    assert anim.name == "hi" and len(anim.frames) == 12


def test_voxelize_matches_the_exact_test(cube_tris):
    """The fast grid agrees with the winding number on a tilted cube."""
    from voxelgen.sdf import rot_x, rot_z

    tris = cube_tris * 0.5 @ (rot_z(0.4) @ rot_x(0.3)).T
    rng = np.random.default_rng(3)
    pts = rng.uniform(-1, 1, size=(2000, 3))
    exact = np.abs(mesh.winding_number(pts, tris)) > 0.5
    fast = mesh.mesh_field(tris)(pts, 0.0)
    assert exact.sum() > 100
    # Only points within a grid cell of the surface may disagree.
    assert np.mean(fast != exact) < 0.02


def test_voxelize_tolerates_a_missing_face(cube_tris):
    open_box = cube_tris[2:] * 0.5  # one face (two triangles) removed
    grid = mesh.voxelize(open_box, 48)
    centre = grid[20:28, 20:28, 20:28]
    assert centre.mean() > 0.9  # two of three axes still see it as inside


def test_cli_text_short_scroll_and_spin_loop(tmp_path):
    out = tmp_path / "a.h"
    assert cli.main(["text", "A", "--name", "a1", "--out", str(out), "--slices", "48"]) == 0
    anim = animfile.read(out)
    # One copy of the glyph per frame, never two side by side.
    assert anim.frames[0].any()
    assert not np.array_equal(anim.frames[:, :24], anim.frames[:, 24:])
    assert len(anim.frames) == 9  # glyph (6 columns) padded to 9
    out = tmp_path / "s.h"
    assert cli.main(["text", "AB", "--name", "s", "--mode", "spin", "--out", str(out),
                     "--slices", "48"]) == 0
    frames = animfile.read(out).frames
    assert len(frames) == 2 * (600 // 90)
    assert not np.array_equal(frames[:, :24], frames[:, 24:])


def test_cli_text_can_print_a_two_sided_sign(tmp_path):
    out = tmp_path / "sign.h"
    assert cli.main(["text", "L", "--name", "sign", "--readable-both-sides",
                     "--out", str(out), "--slices", "48"]) == 0
    frames = animfile.read(out).frames
    assert frames.any()
    assert np.array_equal(frames[:, :24], frames[:, 24:])
