"""The built-in animations, designed for 8 rows, 4 radii and many slices.

Each entry is a ``Spec``: a name (the file name and the name the firmware
lists), a frame count and duration, and a renderer. Add your own by writing a
function that returns a Spec and decorating it with ``@register``.

Design notes for this display:

* Height has 8 rows and radius only 4 steps, but the angle has as many slices
  as the firmware divides a turn into. Shapes read best when their detail runs
  around the axis, and when they turn, so every side of the room sees them.
* The outer columns sweep the longest arcs, so a pixel 15 degrees wide at the
  outer radius is about as wide as the LED pitch is tall.
* Animations loop: make frame N wrap back to frame 0 (periodic motion, with
  the loop length a whole number of periods).
"""

from __future__ import annotations

from collections.abc import Callable

import numpy as np

from . import font, sdf
from .geometry import DisplayGeometry
from .sample import FINE, Quality, cylindrical
from .scenes import TAU, Spec, card, from_field
from .volume import shell

REGISTRY: dict[str, Callable[[], Spec]] = {}


def register(fn: Callable[[], Spec]) -> Callable[[], Spec]:
    REGISTRY[fn.__name__] = fn
    return fn


def get(name: str) -> Spec:
    if name not in REGISTRY:
        raise KeyError(f"unknown animation {name!r}; known: {', '.join(REGISTRY)}")
    spec = REGISTRY[name]()
    if spec.name != name:
        raise AssertionError(f"{name}: Spec name {spec.name!r} differs")
    return spec


def _smooth(x: np.ndarray | float) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3 - 2 * x)


# -- calibration and test patterns ------------------------------------------------


@register
def calib() -> Spec:
    """A still, asymmetric shape to check orientation on the real display.

    Seen from outside, standing in front of the tall bar (angle 0, where slice
    0 starts): a spoke on the top row runs from the bar to the axis, a short
    bar stands a quarter turn to the RIGHT (90 degrees counter-clockwise from
    above) at the bottom, and dots every 30 degrees ring the two bottom rows. If the
    short bar is on the left, the spin direction is set wrong; if the spoke is
    at the bottom, the rows are upside down; dots unevenly spaced mean the
    scan timing drifts within a turn. docs/animations.md has the full checklist.
    """
    def field(t: float):
        def f(p: np.ndarray, _t: float) -> np.ndarray:
            r, phi, z = cylindrical(p)
            d0 = np.abs(np.mod(phi + np.pi, TAU) - np.pi)  # angle from 0
            d90 = np.abs(np.mod(phi - np.pi / 2 + np.pi, TAU) - np.pi)
            outer = r >= 0.75
            one_slice = np.radians(7.5)
            bar = outer & (d0 <= one_slice)
            spoke = (z >= 0.75) & (d0 <= one_slice) & (np.abs(p[..., 1]) <= 0.12)
            short = outer & (d90 <= one_slice) & (z <= -0.25)
            nearest = np.round(phi / np.radians(30)) * np.radians(30)
            dots = outer & (z <= -0.5) & (np.abs(phi - nearest) <= np.radians(4))
            return bar | spoke | short | dots
        return f

    return Spec("calib", "Orientation check: bar, spoke, quarter-turn mark, dots", 1, 1000,
                from_field(field, threshold=0.4, frame_ms=1000), manual=True)


@register
def rings() -> Spec:
    """Rings climbing the cylinder: a check that every row and radius works."""
    period = 1.6

    def field(t: float):
        def f(p: np.ndarray, _t: float) -> np.ndarray:
            r, _phi, z = cylindrical(p)
            out = np.zeros(z.shape, dtype=bool)
            for k, radius in enumerate((0.875, 0.625, 0.375, 0.125)):
                h = -1.0 + 2.0 * np.mod(t / period + k / 4.0, 1.0)
                out |= (np.abs(r - radius) <= 0.125) & (np.abs(z - h) <= 0.125)
            return out
        return f

    frame_ms = 50
    return Spec("rings", "Rings climbing at every radius", int(period * 1000 / frame_ms),
                frame_ms, from_field(field, frame_ms=frame_ms, threshold=0.5), manual=True)


@register
def radar() -> Spec:
    """A radar sweep: a lit half-plane turning, with a fading trail."""
    period = 2.0
    frame_ms = 40

    def field(t: float):
        lead = TAU * t / period

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            r, phi, z = cylindrical(p)
            behind = np.mod(lead - phi, TAU)  # 0 at the beam, growing behind it
            beam = behind <= np.radians(9)
            # The trail thins out with a fixed dither, so it reads as a fade.
            dither = (np.sin(phi * 37.0) * np.sin(z * 23.0 + r * 11.0) + 1.0) / 2.0
            trail = (behind <= np.radians(80)) & (dither > behind / np.radians(80))
            blips = (np.abs(r - 0.625) < 0.15) & (np.abs(z + 0.375) < 0.15) & (
                np.abs(np.mod(phi - 1.0 + np.pi, TAU) - np.pi) < 0.25) & (behind < 1.4)
            return ((beam | trail) & (z <= 0.5) & (r >= 0.2)) | blips | (
                (np.abs(z + 0.875) < 0.13) & (np.abs(r - 0.875) < 0.13) & beam)
        return f

    return Spec("radar", "Radar sweep with a fading trail",
                int(period * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.5))


# -- the shortlist -------------------------------------------------------------------


@register
def candle() -> Spec:
    """A candle: a short wax ring and wick, under a swaying, flickering flame."""
    loop = 4.0
    frame_ms = 50

    def wave(t: float, terms: tuple[tuple[int, float, float], ...]) -> float:
        # Sum of sines with whole cycles per loop, so the animation wraps.
        return sum(a * np.sin(TAU * k * t / loop + ph) for k, a, ph in terms)

    def field(t: float):
        sway_x = wave(t, ((1, 0.10, 0.3), (3, 0.06, 1.1), (7, 0.03, 2.0)))
        sway_y = wave(t, ((2, 0.09, 0.7), (5, 0.05, 2.6), (9, 0.02, 0.4)))
        tip = 0.82 + wave(t, ((6, 0.08, 0.0), (11, 0.06, 1.3), (17, 0.04, 2.2)))
        width = 0.40 + wave(t, ((4, 0.04, 0.5), (13, 0.03, 1.9)))
        base = -0.30

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            x, y, z = p[..., 0], p[..., 1], p[..., 2]
            u = np.clip((z - base) / (tip - base), 0.0, 1.0)
            cx = sway_x * u * u
            cy = sway_y * u * u
            # Teardrop: round at the bottom, pointed at the tip.
            profile = width * 1.9 * np.sqrt(u) * (1.0 - u) ** 0.85
            flame = (np.hypot(x - cx, y - cy) <= profile) & (z > base) & (z < tip)
            r = np.hypot(x, y)
            wax = (z < -0.5) & (np.abs(r - 0.45) <= 0.13)
            wick = (z >= -0.5) & (z < base + 0.05) & (r <= 0.15)
            return flame | wax | wick
        return f

    return Spec("candle", "Candle with a swaying, flickering flame",
                int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.45))


@register
def fire() -> Spec:
    """A big fire: a bed of flames over the whole floor, tongues licking up to
    the top at different places, turbulence rising through them, and sparks.

    The flame is a density that falls off with height and with radius, plus
    rising "turbulence": a sum of sine waves moving upward, periodic over the
    loop so the animation wraps. Where the sum crosses a threshold, it's fire.
    """
    loop = 4.0
    frame_ms = 50
    rng = np.random.default_rng(11)
    # The turbulence rises two display heights (4 units) per loop. Its waves use
    # whole multiples of the vertical wavenumber pi (a 2-unit wavelength), so
    # that shift maps each wave onto itself and the loop is seamless.
    kz0 = np.pi
    waves = []
    for _ in range(9):
        kz = kz0 * rng.integers(1, 4)
        k = rng.uniform(1.5, 4.0)
        a = rng.uniform(0, TAU)
        waves.append((k * np.cos(a), k * np.sin(a), kz, rng.uniform(0, TAU),
                      rng.uniform(0.6, 1.0)))
    norm = sum(w[4] for w in waves)
    # Tongues: where the fire reaches highest, slowly wandering round the axis.
    tongues = [(rng.uniform(0, TAU), rng.uniform(0.3, 0.7), rng.integers(1, 3) * (
        1 if rng.random() < 0.5 else -1), rng.uniform(0, TAU)) for _ in range(4)]
    sparks = [(rng.uniform(0, TAU), rng.uniform(0.1, 0.8), rng.uniform(0, loop))
              for _ in range(7)]

    def field(t: float):
        shift = 4.0 * t / loop

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            x, y, z = p[..., 0], p[..., 1], p[..., 2]
            r = np.hypot(x, y)
            h = (z + 1.0) / 2.0  # 0 at the floor, 1 at the top
            turb = sum(w * np.sin(kx * x + ky * y + kz * (z - shift) + ph)
                       for kx, ky, kz, ph, w in waves) / norm
            # Tongues lift the flame locally (they wander, whole turns per loop).
            lift = np.zeros_like(z)
            for ang, rad, turns, ph in tongues:
                a = ang + TAU * turns * t / loop
                d2 = (x - rad * np.cos(a)) ** 2 + (y - rad * np.sin(a)) ** 2
                pulse = 0.75 + 0.25 * np.sin(TAU * 3 * t / loop + ph)
                lift = np.maximum(lift, pulse * np.exp(-d2 / 0.09))
            # Body: full at the floor, thinning with height and towards the rim.
            body = 0.95 - 1.45 * h + 0.85 * lift - 0.55 * r ** 2
            flame = body + 0.6 * turb > 0.5
            # Sparks: small blobs rising from the flames and fading out at the top.
            out = flame
            for ang, rad, t0 in sparks:
                u = np.mod(t - t0, loop) / loop  # 0..1 over the loop
                if u > 0.55:
                    continue
                zc = -0.1 + 2.0 * u
                a = ang + 1.5 * u
                c = (rad * np.cos(a), rad * np.sin(a), zc)
                out = out | ((x - c[0]) ** 2 + (y - c[1]) ** 2 + (z - c[2]) ** 2 < 0.13 ** 2)
            return out
        return f

    return Spec("fire", "A big fire: flames, rising turbulence, sparks",
                int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.45))


@register
def heart() -> Spec:
    """A 3D heart beating (lub-dub) while it turns."""
    loop = 4.0
    frame_ms = 40

    def beat(t: float) -> float:
        ph = np.mod(t, 1.0)
        return float(np.exp(-((ph - 0.10) / 0.05) ** 2)
                     + 0.6 * np.exp(-((ph - 0.32) / 0.05) ** 2))

    def field(t: float):
        size = 0.80 + 0.08 * beat(t)
        turn = sdf.rot_z(TAU * t / loop)

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            return sdf.solid(sdf.heart(sdf.rotate(p, turn), size))
        return f

    return Spec("heart", "Beating 3D heart, turning",
                int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.5))


TICKER_TEXT = "HELLO VMOJI \u2665 "


@register
def marquee() -> Spec:
    """Text scrolling across a card, like a classic 8 x 8 sign, in mid-air.

    The card stays still (facing the 90 and 270 degree directions), because
    a flat picture only reads when the LEDs face you; from behind the text is
    mirrored. Text on the outer surface of the cylinder (``scenes.wrap``)
    looks tempting but the LEDs always see that surface edge on.
    """
    image = font.text_bitmap(TICKER_TEXT)
    frame_ms = 90

    def make(geometry: DisplayGeometry, i: int) -> np.ndarray:
        cols = np.arange(i, i + geometry.cols) % image.shape[1]
        field = card(image[:, cols], geometry, angle_deg=0.0, top_row=1)
        return _render_field(geometry, field, 0.0)

    return Spec("marquee", f"Scrolling text: {TICKER_TEXT.strip()}", image.shape[1],
                frame_ms, make)


ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"


@register
def alphabet() -> Spec:
    """Letters and digits, one at a time, on a card that keeps turning."""
    frame_ms = 100
    per_glyph = 6
    # Five whole turns over the loop (about one per 7 glyphs): a fractional
    # count would make the card jump, and flip the side it reads from, at the seam.
    turn_deg_per_frame = 5 * 360.0 / (per_glyph * len(ALPHABET))

    def make(geometry: DisplayGeometry, i: int) -> np.ndarray:
        ch = ALPHABET[(i // per_glyph) % len(ALPHABET)]
        field = card(font.glyph(ch), geometry, angle_deg=i * turn_deg_per_frame, top_row=1)
        return _render_field(geometry, field, 0.0)

    return Spec("alphabet", "A to Z and 0 to 9 on a turning card",
                per_glyph * len(ALPHABET), frame_ms, make)


@register
def smiley() -> Spec:
    """An 8 x 8 smiley on a turning card, winking now and then."""
    frame_ms = 50
    frames = 96  # 4.8 s: two full turns of the card
    smile, wink = font.sprite("smile"), font.sprite("wink")

    def make(geometry: DisplayGeometry, i: int) -> np.ndarray:
        winking = (i % 48) in range(30, 38)
        field = card(wink if winking else smile, geometry, angle_deg=i * 360.0 / 48)
        return _render_field(geometry, field, 0.0)

    return Spec("smiley", "Winking smiley on a turning card", frames, frame_ms, make)


@register
def fireworks() -> Spec:
    """Rockets rise and burst into falling sparks; four bursts per loop."""
    loop = 6.0
    frame_ms = 40
    count = 4
    rng = np.random.default_rng(7)
    bursts = []
    for k in range(count):
        n = 18
        v = rng.normal(size=(n, 3))
        v /= np.linalg.norm(v, axis=1, keepdims=True)
        v[:, 2] = np.abs(v[:, 2]) * 0.6 + 0.2  # a fountain: mostly up and out
        a = rng.uniform(0, TAU)
        rad = rng.uniform(0.0, 0.3)
        bursts.append({
            "t0": k * loop / count,
            "origin": np.array([rad * np.cos(a), rad * np.sin(a), -1.0]),
            "height": rng.uniform(0.1, 0.35),
            "dirs": v * rng.uniform(0.7, 1.1, size=(n, 1)),
            "fade": rng.uniform(0.55, 1.0, size=n),
        })
    # Slow sparks: at this scale a real burst would leave the volume at once.
    rise, life, speed, gravity = 0.7, 1.6, 0.75, 0.9

    def field(t: float):
        spheres: list[tuple[np.ndarray, float]] = []
        for b in bursts:
            tau = np.mod(t - b["t0"], loop)
            top = b["origin"] + np.array([0.0, 0.0, 1.0 + b["height"]])
            if tau < rise:
                s = tau / rise
                pos = b["origin"] + (top - b["origin"]) * (1 - (1 - s) ** 2)
                spheres.append((pos, 0.15))
            elif tau < rise + life:
                s = tau - rise
                for d, fade in zip(b["dirs"], b["fade"], strict=True):
                    if s / life > fade:
                        continue
                    for lag, size in ((0.0, 0.17), (0.12, 0.12)):  # spark and its trail
                        u = max(s - lag, 0.0)
                        pos = top + d * speed * u - np.array([0.0, 0.0, 0.5 * gravity * u * u])
                        spheres.append((pos, size * (1.0 - 0.35 * s / life)))

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            out = np.zeros(p.shape[:-1], dtype=bool)
            for c, rad in spheres:
                out |= np.sum((p - c) ** 2, axis=-1) <= rad * rad
            return out
        return f

    return Spec("fireworks", "Fireworks: rockets and falling sparks",
                int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.3))


@register
def helix() -> Spec:
    """A DNA double helix, with base-pair rungs, turning."""
    period = 2.0  # half a turn: the two strands swap places, which looks the same
    frame_ms = 40
    radius, twist = 0.62, np.pi  # one full twist over the display's height

    def field(t: float):
        spin = np.pi * t / period

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            x, y, z = p[..., 0], p[..., 1], p[..., 2]
            out = np.zeros(z.shape, dtype=bool)
            ang = twist * z + spin
            for strand in (0.0, np.pi):
                cx = radius * np.cos(ang + strand)
                cy = radius * np.sin(ang + strand)
                out |= np.hypot(x - cx, y - cy) <= 0.2
            for zr in (-0.75, -0.25, 0.25, 0.75):
                a = twist * zr + spin
                across = np.abs(-np.sin(a) * x + np.cos(a) * y)
                out |= (np.abs(z - zr) <= 0.13) & (across <= 0.13) & (np.hypot(x, y) <= radius)
            return out
        return f

    return Spec("helix", "DNA double helix, turning", int(period * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.45))


@register
def ripple() -> Spec:
    """A water surface: rings spreading from the centre over a slow swell."""
    loop = 2.0
    frame_ms = 40

    def field(t: float):
        w = TAU * t / loop

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            r, phi, z = cylindrical(p)
            h = (0.32 * np.cos(2.2 * np.pi * r - w) * (1.0 - 0.35 * r)
                 + 0.22 * r * np.sin(phi - w) - 0.1)
            return np.abs(z - h) <= 0.16
        return f

    return Spec("ripple", "Water surface with spreading ripples",
                int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.4))


@register
def cube() -> Spec:
    """A wireframe cube tumbling in the volume."""
    loop = 6.0
    frame_ms = 40
    h = 0.55
    corners = np.array([[x, y, z] for x in (-h, h) for y in (-h, h) for z in (-h, h)])
    edges = [(i, j) for i in range(8) for j in range(i + 1, 8)
             if np.sum(corners[i] != corners[j]) == 1]

    def field(t: float):
        rot = sdf.rot_z(TAU * t / loop) @ sdf.rot_x(TAU * 2 * t / loop + 0.6) @ sdf.rot_y(0.5)
        pts = corners @ rot.T
        starts = np.array([pts[i] for i, _ in edges])
        ends = np.array([pts[j] for _, j in edges])

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            return sdf.solid(sdf.segments(p, starts, ends, 0.13))
        return f

    return Spec("cube", "Tumbling wireframe cube", int(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.35))


@register
def morph() -> Spec:
    """A shell that morphs: sphere, torus, cube, and back, slowly turning."""
    hold, change = 0.6, 0.8
    shapes = (
        lambda p: sdf.sphere(p, 0.78),
        lambda p: sdf.torus(sdf.rotate(p, sdf.rot_x(0.5)), 0.58, 0.3),
        lambda p: sdf.box(sdf.rotate(p, sdf.rot_z(0.6)), (0.58, 0.58, 0.58)),
    )
    loop = len(shapes) * (hold + change)
    frame_ms = 50

    def field(t: float):
        step = hold + change
        k = int(t // step) % len(shapes)
        s = _smooth((np.mod(t, step) - hold) / change)
        a, b = shapes[k], shapes[(k + 1) % len(shapes)]
        turn = sdf.rot_z(TAU * t / loop)

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            q = sdf.rotate(p, turn)
            return sdf.surface((1 - s) * a(q) + s * b(q), 0.28)
        return f

    return Spec("morph", "Sphere, torus, cube: a morphing shell",
                round(loop * 1000 / frame_ms), frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.45))


@register
def globe() -> Spec:
    """A wire globe: meridians and parallels on a sphere, turning slowly."""
    frame_ms = 50
    frames = 40  # a quarter turn: the four meridians repeat every 90 degrees

    def field(t: float):
        spin = (np.pi / 2) * t / (frames * frame_ms / 1000)

        def f(p: np.ndarray, _t: float) -> np.ndarray:
            r, phi, z = cylindrical(p)
            on_sphere = np.abs(np.linalg.norm(p, axis=-1) - 0.85) <= 0.16
            lat = np.arcsin(np.clip(z / 0.85, -1, 1))
            parallels = np.isclose(lat, 0.0, atol=0.15) | np.isclose(np.abs(lat), 0.75,
                                                                       atol=0.15)
            m = np.mod(phi - spin, np.pi / 2)
            meridians = (np.minimum(m, np.pi / 2 - m) * np.maximum(r, 0.2)) <= 0.1
            return on_sphere & (parallels | meridians)
        return f

    return Spec("globe", "Wire globe, turning", frames, frame_ms,
                from_field(field, frame_ms=frame_ms, threshold=0.4, post=None))


def _render_field(geometry: DisplayGeometry, field, t: float,
                  quality: Quality = FINE, threshold: float = 0.5) -> np.ndarray:
    from .sample import Sampler

    sampler = _SAMPLERS.get((geometry, quality))
    if sampler is None:
        sampler = _SAMPLERS[(geometry, quality)] = Sampler(geometry, quality)
    return sampler.frame(field, t, threshold)


_SAMPLERS: dict = {}

# Kept importable for user scripts that build their own shelled solids.
__all__ = ["REGISTRY", "get", "register", "shell"]
