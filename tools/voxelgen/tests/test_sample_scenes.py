from __future__ import annotations

import numpy as np

from voxelgen import font, preview, sdf
from voxelgen.sample import DRAFT, NORMAL, Sampler
from voxelgen.scenes import card, card_frame, image_lookup, readable_card, wrap


def test_everything_and_nothing(small):
    s = Sampler(small, DRAFT)
    assert s.frame(lambda p, t: np.ones(p.shape[:-1], bool)).all()
    assert not s.frame(lambda p, t: np.zeros(p.shape[:-1], bool)).any()


def test_half_space_lights_the_right_columns(geom):
    s = Sampler(geom, NORMAL)
    f = s.frame(lambda p, t: p[..., 0] > 0)
    # Slice 0 points along +x: the right half (cols 4..7) is lit, the left is not.
    assert f[0, 4:].all() and not f[0, :4].any()
    # Half a turn later the halves swap.
    assert f[24, :4].all() and not f[24, 4:].any()


def test_threshold_uses_coverage(small):
    s = Sampler(small, NORMAL)
    cov = s.coverage(lambda p, t: (p[..., 2] > -0.875).astype(float))
    # The bottom row's samples straddle z = -0.875: half of them are inside.
    assert np.allclose(cov[:, :, 0], 0.5)
    assert np.allclose(cov[:, :, 1:], 1.0)


def test_field_gets_the_time(small):
    s = Sampler(small, DRAFT)
    f = s.frame(lambda p, t: np.full(p.shape[:-1], t > 1.0), t=2.0)
    assert f.all()


def test_image_lookup_edges_and_tiling():
    img = np.array([[True, False, False]])
    u = np.array([0.5, 1.5, 3.5, -0.5])
    v = np.zeros(4) + 0.5
    assert list(image_lookup(img, u, v)) == [True, False, False, False]
    assert list(image_lookup(img, u, v, tile=True)) == [True, False, True, False]


def test_card_puts_picture_columns_on_led_columns(geom):
    img = np.zeros((8, 8), dtype=bool)
    img[:, 0] = True  # the picture's left column
    f = Sampler(geom, NORMAL).frame(card(img, geom, angle_deg=0.0))
    lit_slices = np.flatnonzero(f.any(axis=(1, 2)))
    # Left of the picture is the +x end of a card at angle 0. Column 7 is lit
    # last in its slice, so it crosses angle 0 at the end of slice 47; column 0
    # is lit first, so it crosses angle 180 at the start of slice 24.
    assert f[47, 7].all() and f[24, 0].all()
    assert set(lit_slices) <= {0, 47, 24, 23}
    assert f.sum() <= 2 * 2 * 8


def test_cutout_stays_in_place_as_seen_from_opposite_sides(geom):
    glyph = font.glyph("L")
    expected = np.zeros((8, 8), bool)
    expected[1:, 1:6] = glyph
    for ccw in (True, False):
        g = geom.with_(spin_ccw=ccw)
        theta = g.slice_angle(np.arange(g.slices) + 0.5)
        for angle in (0, 37):
            frame = card_frame(glyph, g, angle, top_row=1)
            front = np.cos(theta - np.radians(angle)) > 0
            # Integrate the lit windows, since opposite columns are scanned
            # at slightly different times inside a slice.
            assert np.array_equal(frame[front].any(axis=0).T[::-1], expected)
            assert np.array_equal(frame[~front].any(axis=0).T[::-1], expected[:, ::-1])


def test_readable_card_shows_one_left_hand_l_from_either_side(geom):
    glyph = font.glyph("L")
    expected = np.zeros((8, 8), bool)
    expected[1:, 1:6] = glyph
    for ccw in (True, False):
        g = geom.with_(spin_ccw=ccw)
        for angle in (0, 37):
            frame = readable_card(glyph, g, angle, top_row=1)
            assert np.array_equal(frame[:24], frame[24:])
            assert np.array_equal(frame.any(axis=0).T[::-1], expected)
            for azimuth in (angle + 90, angle + 270):
                view = preview.Viewer(g, azimuth, elevation=0, size=96)
                # The stem should be on the left in both views. Ignore the
                # bottom rows where the foot extends to the right.
                red = np.asarray(view.render(frame))[20:60, :, 0]
                assert red[:, :48].max() > red[:, 48:].max()


def test_card_is_as_thick_at_the_middle_as_at_the_edge(geom):
    img = np.ones((8, 8), dtype=bool)
    f = Sampler(geom, NORMAL).frame(card(img, geom, angle_deg=90.0))
    per_col = f.sum(axis=(0, 2))
    # Inner columns sweep short arcs, so they need more slices for the same
    # thickness (the dwell weights assume this).
    assert per_col[3] > per_col[2] >= per_col[1] >= per_col[0] > 0


def test_wrap_lights_only_the_outer_columns(geom):
    img = font.text_bitmap("HI")
    f = Sampler(geom, NORMAL).frame(wrap(img, geom, top_row=1))
    assert f.any()
    assert not f[:, 1:7].any()


def test_sdf_primitives():
    p = np.array([[0.0, 0.0, 0.0], [2.0, 0.0, 0.0]])
    assert np.allclose(sdf.sphere(p, 1.0), [-1.0, 1.0])
    assert np.allclose(sdf.box(p, (1, 1, 1)), [-1.0, 1.0])
    assert sdf.torus(np.array([[0.5, 0.0, 0.0]]), 0.5, 0.1)[0] < 0
    assert sdf.segment(np.array([[0.5, 0.1, 0.0]]), (0, 0, 0), (1, 0, 0), 0.2)[0] < 0
    assert sdf.heart(np.zeros((1, 3)))[0] < 0
    # rotate() gives the object's frame: a point on +y of an object turned by 90
    # degrees about z was on +x before the turn.
    q = sdf.rotate(np.array([[0.0, 1.0, 0.0]]), sdf.rot_z(np.pi / 2))
    assert np.allclose(q, [[1.0, 0.0, 0.0]])


def test_font_covers_the_alphabet():
    for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789":
        g = font.glyph(ch)
        assert g.shape == (7, 5) and g.any()
    assert font.text_bitmap("AB").shape == (7, 12)
    assert font.sprite("smile").shape == (8, 8)
