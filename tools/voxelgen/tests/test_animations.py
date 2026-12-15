from __future__ import annotations

import numpy as np
import pytest

from voxelgen import animations, animfile, lint
from voxelgen.volume import NAME_MAX, Animation


@pytest.fixture(scope="module")
def built():
    from voxelgen.geometry import DisplayGeometry

    g = DisplayGeometry(slices=48)
    return g, {name: animations.get(name).build(g) for name in animations.REGISTRY}


def test_registry_names_fit_the_file_format():
    for name in animations.REGISTRY:
        assert 0 < len(name) <= NAME_MAX and name.isascii()


def test_every_animation_builds_and_lints_clean(built):
    g, anims = built
    for name, anim in anims.items():
        assert anim.matches(g), name
        errors = [f for f in lint.lint(anim, g) if f.level == "error"]
        assert not errors, (name, errors)
        assert animfile.from_text(animfile.to_text(anim)).frames.shape == anim.frames.shape


def test_animations_loop_smoothly(built):
    """The last frame should be about as close to the first as neighbours are."""
    _, anims = built
    for name, anim in anims.items():
        if len(anim.frames) < 4:
            continue
        f = anim.frames.reshape(len(anim.frames), -1)
        step = np.mean([np.mean(f[i] != f[i + 1]) for i in range(len(f) - 1)])
        seam = np.mean(f[-1] != f[0])
        assert seam <= 3 * step + 0.01, (name, seam, step)


def test_cutouts_reach_the_same_position_on_the_return_pass(built):
    g, anims = built
    half = g.slices // 2
    for name in ("alphabet", "marquee", "smiley"):
        asymmetric = False
        for frame in anims[name].frames:
            active = np.flatnonzero(frame.any(axis=(1, 2)))
            if not active.size:
                continue
            # Split the two visits without cutting a card that crosses angle zero.
            aligned = np.roll(frame, half // 2 - active[0], axis=0)
            first = aligned[:half].any(axis=0)
            second = aligned[half:].any(axis=0)
            assert np.array_equal(first, second[::-1]), name
            asymmetric |= not np.array_equal(first, second)
        assert asymmetric, name


def test_calib_is_asymmetric(built):
    _, anims = built
    f = anims["calib"].frames[0]
    # The tall bar at slice 0 (outer right column) spans all rows.
    assert f[0, 7].all()
    # The quarter-turn mark is at slice 12 on the bottom rows only.
    assert f[12, 7, :3].all() and not f[12, 7, 5:].any()
    # The spoke is on the top row, not the bottom.
    assert f[0, 4:, 7].all()


def test_unknown_name():
    with pytest.raises(KeyError):
        animations.get("nope")


def test_lint_findings(geom):
    empty = Animation("empty", np.zeros((2, 48, 8, 8), bool))
    assert any(f.level == "error" for f in lint.lint(empty, geom))
    wrong = Animation("wrong", np.ones((1, 24, 8, 8), bool))
    assert "does not match" in lint.lint(wrong, geom)[0].message
    full = Animation("full", np.ones((1, 48, 8, 8), bool), frame_ms=5)
    msgs = " ".join(f.message for f in lint.lint(full, geom))
    assert "frame_ms" in msgs and "blob" in msgs
    rng = np.random.default_rng(0)
    speckle = Animation("speckle", rng.random((1, 48, 8, 8)) < 0.03)
    assert any("neighbour" in f.message for f in lint.lint(speckle, geom))


def test_lint_reserved_names(geom):
    for name in ("all", "auto", "off", "3d", "Heart", "a-b"):
        anim = Animation(name, np.ones((1, 48, 8, 8), bool))
        assert any(f.level == "error" for f in lint.lint(anim, geom)), name
