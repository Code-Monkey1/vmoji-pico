"""Shared fixtures. Tests run from tools/voxelgen: ``.venv/bin/python -m pytest tests``."""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from voxelgen.geometry import DisplayGeometry


@pytest.fixture
def geom() -> DisplayGeometry:
    """The geometry the built-in animations are designed for."""
    return DisplayGeometry(slices=48)


@pytest.fixture
def small() -> DisplayGeometry:
    """A cheap geometry for tests that only need the plumbing."""
    return DisplayGeometry(slices=12)
