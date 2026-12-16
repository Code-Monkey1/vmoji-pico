"""Command line: python -m voxelgen <command> --help (run from tools/voxelgen).

    list                   the built-in animations
    build [NAME ...]       write animation headers (default: all built-ins)
    preview FILE|NAME      GIF / contact sheet / raw slices of an animation
    info FILE ...          size and statistics of animation headers
    check                  validate the firmware playlist (scripts/check.sh runs this)
    text "HELLO"           an animation from text, on a card
    mesh MODEL             an animation from an OBJ/STL model or a Blender export
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

from . import animations, animfile, font, lint, mesh, preview
from .geometry import FIRMWARE_DIR, REPO_ROOT, DisplayGeometry, default_geometry
from .sample import NORMAL, Sampler
from .scenes import card_frame, readable_card
from .volume import Animation, shell

ANIM_DIR = FIRMWARE_DIR / "animations"
PLAYLIST = ANIM_DIR / "playlist.h"
PREVIEW_DIR = REPO_ROOT / "tools" / "voxelgen" / "preview"  # git-ignored


def _geometry(args: argparse.Namespace) -> DisplayGeometry:
    g = default_geometry()
    if getattr(args, "slices", None):
        g = g.with_(slices=args.slices)
    return g


def _load(target: str, geometry: DisplayGeometry) -> Animation:
    path = Path(target)
    if path.suffix == ".h" or path.exists():
        return animfile.read(path)
    return animations.get(target).build(geometry)


def cmd_list(args: argparse.Namespace) -> int:
    for name, make in animations.REGISTRY.items():
        spec = make()
        secs = spec.frames * spec.frame_ms / 1000
        manual = " (manual)" if spec.manual else ""
        print(f"{name:10s} {spec.frames:4d} frames {secs:5.1f} s  {spec.title}{manual}")
    return 0


def cmd_build(args: argparse.Namespace) -> int:
    g = _geometry(args)
    names = args.names or list(animations.REGISTRY)
    out = Path(args.out)
    for name in names:
        anim = animations.get(name).build(g)
        path = animfile.write(anim, out / f"{name}.h",
                              f"python -m voxelgen build {name}")
        print(lint.summary(anim), "->", path)
        for finding in lint.lint(anim, g):
            print("   ", finding)
        if args.preview:
            pdir = Path(args.preview)
            preview.animation_gif(anim, g, pdir / f"{name}.gif")
            preview.contact_sheet(anim, g).save(pdir / f"{name}.png")
    return 0


def cmd_preview(args: argparse.Namespace) -> int:
    g = _geometry(args)
    anim = _load(args.target, g)
    if not anim.matches(g):
        g = g.with_(slices=anim.slices, cols=anim.cols, rows=anim.rows,
                    col_weights=g.col_weights if anim.cols == g.cols else (1,) * anim.cols)
    stem = Path(args.out_dir) / anim.name
    stem.parent.mkdir(parents=True, exist_ok=True)
    wrote = [
        preview.animation_gif(anim, g, f"{stem}.gif", azimuth=args.azimuth,
                              elevation=args.elevation, orbit_deg=args.orbit),
    ]
    sheet = Path(f"{stem}-sheet.png")
    preview.contact_sheet(anim, g).save(sheet)
    slices = Path(f"{stem}-slices.png")
    frame = min(max(args.frame, 0), len(anim.frames) - 1)
    preview.slices_image(anim.frames[frame]).save(slices)
    wrote += [sheet, slices]
    for p in wrote:
        print("wrote", p)
    return 0


def cmd_info(args: argparse.Namespace) -> int:
    g = default_geometry()
    status = 0
    for target in args.files:
        try:
            anim = animfile.read(target)
        except (OSError, animfile.AnimFileError) as exc:
            print(f"{target}: {exc}")
            status = 1
            continue
        print(f"{target}: {lint.summary(anim)}")
        for finding in lint.lint(anim, g):
            print("   ", finding)
    return status


def cmd_check(args: argparse.Namespace) -> int:
    """playlist.h: every included header must parse, match the firmware
    geometry and be listed once in VMOJI_PLAYLIST_ENTRIES, and vice versa."""
    g = default_geometry()
    playlist = Path(args.playlist)
    errors = 0
    total = 0
    try:
        includes, entries = animfile.read_playlist(playlist)
    except OSError as exc:
        print(f"error: {exc}")
        return 1
    if not entries:
        print(f"{playlist}: empty playlist (no VMOJI_PLAYLIST_ENTRIES)")
        return 1
    names: dict[str, str] = {}  # animation name -> header file
    for header in includes:
        try:
            anim = animfile.read(playlist.parent / header)
        except (OSError, animfile.AnimFileError) as exc:
            print(f"error: {header}: {exc}")
            errors += 1
            continue
        if header != f"{anim.name}.h":
            print(f"error: {header}: holds anim_{anim.name}; name the file {anim.name}.h")
            errors += 1
        names[anim.name] = header
        total += anim.frames.shape[0] * anim.slices * anim.cols
        for finding in lint.lint(anim, g):
            print(f"{finding.level}: {header}: {finding.message}")
            errors += finding.level == "error"
    for name in entries:
        if name not in names:
            print(f"error: VMOJI_PLAYLIST_ENTRIES lists anim_{name}, but no included "
                  "header defines it")
            errors += 1
    for name, header in names.items():
        if entries.count(name) != 1:
            print(f"error: {header} is included but listed {entries.count(name)} times in "
                  "VMOJI_PLAYLIST_ENTRIES (once expected)")
            errors += 1
    if len(entries) > lint.MAX_CLIPS:
        print(f"error: {len(entries)} animations, the firmware loads at most {lint.MAX_CLIPS}")
        errors += 1
    if total > lint.MAX_TOTAL_BYTES:
        print(f"error: playlist is {total} bytes of frames, over {lint.MAX_TOTAL_BYTES}")
        errors += 1
    print(f"{len(entries)} animations, {total} bytes of frames, {errors} errors"
          + (" - ok" if not errors else ""))
    return 1 if errors else 0


def cmd_text(args: argparse.Namespace) -> int:
    g = _geometry(args)
    render = readable_card if args.readable_both_sides else card_frame
    frames = []
    if args.frame_ms <= 0 or args.hold_ms <= 0:
        raise SystemExit("--frame-ms and --hold-ms must be positive")
    if args.mode == "scroll":
        image = font.text_bitmap(args.text)
        if image.shape[1] <= g.cols:  # pad, or a short text shows twice side by side
            pad = np.zeros((image.shape[0], g.cols + 1 - image.shape[1]), dtype=bool)
            image = np.concatenate([image, pad], axis=1)
        for i in range(image.shape[1]):
            cols = np.arange(i, i + g.cols) % image.shape[1]
            frames.append(render(image[:, cols], g, args.angle, top_row=1))
    else:  # one character at a time, on a turning card
        per = max(1, args.hold_ms // args.frame_ms)
        n = per * len(args.text)
        turn = args.turn_deg
        if turn is None:  # about 7.5 degrees a frame, rounded to whole turns per loop
            turn = max(1, round(n * 7.5 / 360)) * 360.0 / n
        for i in range(n):
            angle = args.angle + i * turn
            ch = font.glyph(args.text[i // per])
            frames.append(render(ch, g, angle, top_row=1))
    anim = Animation(args.name, np.stack(frames), args.frame_ms, geometry=g)
    path = animfile.write(anim, args.out or ANIM_DIR / f"{args.name}.h",
                          "python -m voxelgen " + " ".join(sys.argv[1:]))
    print(lint.summary(anim), "->", path)
    return 0


def cmd_mesh(args: argparse.Namespace) -> int:
    g = _geometry(args)
    seq = mesh.load(args.model)
    if args.fit == "yes" or (args.fit == "auto" and not seq.fitted):
        seq = seq.fit(radius=args.radius, half_height=args.half_height)
    sampler = Sampler(g, NORMAL)
    n = args.frames or len(seq.frames)
    frame_ms = args.frame_ms or round(1000 / seq.fps)
    frames = []
    for i in range(n):
        tris = seq.frames[i % len(seq.frames)]
        spin = 2 * np.pi * args.turns * i / n
        f = sampler.frame(mesh.mesh_field(tris, spin, exact=args.exact),
                          threshold=args.threshold)
        frames.append(shell(f) if args.shell else f)
        print(f"\rframe {i + 1}/{n}", end="", file=sys.stderr)
    print(file=sys.stderr)
    anim = Animation(args.name, np.stack(frames), frame_ms, geometry=g)
    path = animfile.write(anim, args.out or ANIM_DIR / f"{args.name}.h",
                          "python -m voxelgen " + " ".join(sys.argv[1:]))
    print(lint.summary(anim), "->", path)
    for finding in lint.lint(anim, g):
        print("   ", finding)
    return 0


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(prog="voxelgen", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    def with_slices(p: argparse.ArgumentParser) -> argparse.ArgumentParser:
        p.add_argument("--slices", type=int,
                       help="override the firmware's ANGULAR_SLICES (for experiments)")
        return p

    sub.add_parser("list", help="list the built-in animations").set_defaults(fn=cmd_list)

    p = with_slices(sub.add_parser("build", help="write built-in animations as C headers"))
    p.add_argument("names", nargs="*", help="animations to build (default: all)")
    p.add_argument("--out", default=str(ANIM_DIR), help="output directory")
    p.add_argument("--preview", metavar="DIR",
                   help="also write a GIF and a sheet per animation")
    p.set_defaults(fn=cmd_build)

    p = with_slices(sub.add_parser("preview", help="render an animation to images"))
    p.add_argument("target", help="an animation header (.h) or a built-in animation name")
    p.add_argument("--out-dir", default=str(PREVIEW_DIR), help="where the images go")
    p.add_argument("--azimuth", type=float, default=0.0, help="viewer direction, degrees")
    p.add_argument("--elevation", type=float, default=20.0, help="viewer height, degrees")
    p.add_argument("--orbit", type=float, default=0.0,
                   help="turn the viewpoint by this many degrees over the GIF")
    p.add_argument("--frame", type=int, default=0, help="frame for the raw slices image")
    p.set_defaults(fn=cmd_preview)

    p = sub.add_parser("info", help="describe animation headers")
    p.add_argument("files", nargs="+")
    p.set_defaults(fn=cmd_info)

    p = sub.add_parser("check", help="validate the firmware playlist (playlist.h)")
    p.add_argument("--playlist", default=str(PLAYLIST))
    p.set_defaults(fn=cmd_check)

    p = with_slices(sub.add_parser("text", help="text on a card"))
    p.add_argument("text", help=f"characters from: {font.supported()}")
    p.add_argument("--name", required=True,
                   help="animation name: a lowercase C identifier, 15 characters at most")
    p.add_argument("--mode", choices=("scroll", "spin"), default="scroll",
                   help="scroll across a still card, or one character at a time on a "
                        "turning card")
    p.add_argument("--readable-both-sides", action="store_true",
                   help="print a sign in reading order on each face (default: one cutout)")
    p.add_argument("--angle", type=float, default=0.0, help="card direction, degrees")
    p.add_argument("--frame-ms", type=int, default=90)
    p.add_argument("--hold-ms", type=int, default=600, help="spin mode: time per character")
    p.add_argument("--turn-deg", type=float,
                   help="spin mode: turn per frame (default: about 7.5, adjusted so the "
                        "loop is whole turns)")
    p.add_argument("--out", help="output header (default: vmoji-fw/animations/NAME.h)")
    p.set_defaults(fn=cmd_text)

    p = with_slices(sub.add_parser("mesh", help="a model or a Blender export as voxels"))
    p.add_argument("model", help=".obj, .stl, or .npz from voxelgen/blender/export_frames.py")
    p.add_argument("--name", required=True,
                   help="animation name: a lowercase C identifier, 15 characters at most")
    p.add_argument("--frames", type=int, help="frame count (default: the model's frames)")
    p.add_argument("--frame-ms", type=int, help="default: from the export's fps, else 40")
    p.add_argument("--turns", type=float, default=0.0,
                   help="turn the model this many times about the axis over the animation")
    p.add_argument("--shell", action="store_true", help="keep only the skin of the solid")
    p.add_argument("--exact", action="store_true",
                   help="winding-number inside test: robust to broken meshes, very slow")
    p.add_argument("--fit", choices=("auto", "yes", "no"), default="auto",
                   help="scale the model into the display (auto: unless a Blender export "
                        "was framed with a VoxelVolume empty)")
    p.add_argument("--radius", type=float, default=0.95, help="fit radius, scene units")
    p.add_argument("--half-height", type=float, default=0.95, help="fit half height")
    p.add_argument("--threshold", type=float, default=0.5,
                   help="share of a voxel's samples that must be inside")
    p.add_argument("--out", help="output header (default: vmoji-fw/animations/NAME.h)")
    p.set_defaults(fn=cmd_mesh)
    return ap


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    return args.fn(args)


if __name__ == "__main__":
    raise SystemExit(main())
