from __future__ import annotations

import numpy as np
import pytest

from voxelgen.geometry import FIRMWARE_DIR, DisplayGeometry, _define


def test_columns_straddle_the_axis(geom):
    r = geom.col_radius
    assert np.allclose(r, -r[::-1])  # symmetric, no zero column
    assert r[0] < 0 < r[-1]
    assert np.isclose(geom.max_radius, 1.0)
    assert np.allclose(geom.row_z, np.linspace(-0.875, 0.875, 8))


def test_column_windows_tile_the_slice(geom):
    win = geom.col_window
    assert win[0, 0] == 0.0 and win[-1, 1] == 1.0
    assert np.allclose(win[1:, 0], win[:-1, 1])
    widths = win[:, 1] - win[:, 0]
    assert np.allclose(widths / widths.sum(), np.array(geom.col_weights) / 32)


def test_positions_follow_the_rotor(geom):
    c = geom.voxel_centres()
    assert c.shape == (48, 8, 8, 3)
    # Slice 0, right half: just past angle 0 on the +x side.
    x, y, _ = c[0, 7, 0]
    assert x > 0.8 and 0 < y < 0.875 * np.sin(2 * np.pi / 48)  # within slice 0
    # The left half is half a turn away.
    assert c[0, 0, 0, 0] < -0.8
    # Height: z index 0 is the bottom.
    assert c[0, 0, 0, 2] < c[0, 0, 7, 2]


def test_samples_stay_in_the_lit_volume(geom):
    p = geom.led_positions(3, 2, 2)
    assert p.shape == (48, 8, 8, 12, 3)
    assert np.max(np.hypot(p[..., 0], p[..., 1])) <= geom.max_radius
    assert np.max(np.abs(p[..., 2])) <= 1.0


def test_clockwise_mirrors_the_column_timing(geom):
    cw = geom.with_(spin_ccw=False)
    assert np.allclose(cw.col_arc(), 1.0 - geom.col_arc()[:, ::-1])


def test_each_point_is_visited_by_both_halves(geom):
    c = geom.voxel_centres()
    # Column 7 at slice k and column 0 at slice k + S/2 are close in space;
    # not identical, because the columns are lit at different times in a slice.
    d = np.linalg.norm(c[:24, 7] - c[24:, 0], axis=-1)
    assert d.max() < 0.12


def test_reads_the_firmware():
    g = DisplayGeometry.from_firmware(FIRMWARE_DIR)
    assert g.cols == 8 and g.rows == 8
    assert g.col_weights == (7, 5, 3, 1, 1, 3, 5, 7)
    assert g.slices >= 24


def test_define_parsing():
    text = "#define A 12\n  #  define   B 3 // note\n"
    assert _define(text, "A") == 12
    assert _define(text, "B") == 3
    assert _define(text, "C", default=1) == 1
    with pytest.raises(ValueError):
        _define(text, "C")


def test_rejects_bad_geometry():
    with pytest.raises(ValueError):
        DisplayGeometry(col_weights=(1, 2))
    with pytest.raises(ValueError):
        DisplayGeometry(rows=9, col_weights=(1,) * 8)
