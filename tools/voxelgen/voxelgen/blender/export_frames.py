"""Export animated geometry from Blender for voxelgen (runs inside Blender).

    blender -b scene.blend --python-exit-code 1 \
        --python tools/voxelgen/voxelgen/blender/export_frames.py -- --out shape.npz

Then, from tools/voxelgen:

    .venv/bin/python -m voxelgen mesh shape.npz --name shape

Blender is only an exporter here: for every frame it evaluates the scene
(modifiers, armatures, shape keys, physics caches, drivers) and writes the
world-space triangles of the chosen objects. voxelgen does the sampling, so
nothing is rendered and no GPU is used.

Which objects: ``--objects`` (comma-separated names), else ``--collection``,
else the selected objects, else every visible mesh-like object.

Framing: by default voxelgen scales the whole sequence to fit the display. To
frame it yourself, add an Empty named ``VoxelVolume`` (or pass
``--volume NAME``): its local space is the display, a cylinder of radius 1
and height 2 around its Z axis (an Empty of display size 1 with display type
"Circle", rotated to lie flat, shows the outline; scale it to taste). The
export is then stored in that space and voxelgen does not refit it.

Output (.npz): ``tris`` (n, 3, 3) float32, all frames concatenated;
``offsets`` (frames + 1) delimiting each frame; ``fps``; ``fitted`` (1 if
already in display space).

Standard library only (plus bpy and mathutils): distribution builds of
Blender, like Ubuntu's, run on a system Python without numpy. The .npz is
written by hand (a zip of .npy files), which numpy.load reads as usual.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zipfile
from array import array

import bpy  # type: ignore[import-not-found]
from mathutils import Matrix, Vector  # type: ignore[import-not-found]

MESH_LIKE = {"MESH", "CURVE", "SURFACE", "META", "FONT"}


def parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(prog="export_frames.py", description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", required=True, help="output .npz path")
    ap.add_argument("--objects", help="comma-separated object names")
    ap.add_argument("--collection", help="export the objects in this collection")
    ap.add_argument("--frames", help="frame range START-END (default: the scene's)")
    ap.add_argument("--step", type=int, default=1, help="export every Nth frame")
    ap.add_argument("--volume", default="VoxelVolume",
                    help="name of the Empty that marks the display volume, if present")
    return ap.parse_args(argv)


def pick_objects(args: argparse.Namespace, scene) -> list:
    if args.objects:
        names = [n.strip() for n in args.objects.split(",") if n.strip()]
        missing = [n for n in names if n not in bpy.data.objects]
        if missing:
            raise SystemExit(f"no such object(s): {', '.join(missing)}")
        objs = [bpy.data.objects[n] for n in names]
    elif args.collection:
        coll = bpy.data.collections.get(args.collection)
        if coll is None:
            raise SystemExit(f"no such collection: {args.collection}")
        objs = list(coll.all_objects)
    else:
        selected = [o for o in scene.objects if o.select_get()]
        objs = selected or [o for o in scene.objects if o.visible_get()]
    objs = [o for o in objs if o.type in MESH_LIKE]
    if not objs:
        raise SystemExit("nothing to export: no mesh-like objects chosen")
    return objs


def triangles(obj, depsgraph, to_volume: Matrix | None) -> array:
    """World-space (or volume-space) triangle corners, flat: 9 floats per triangle."""
    ev = obj.evaluated_get(depsgraph)
    mesh = ev.to_mesh()
    try:
        mesh.calc_loop_triangles()
        nv, nt = len(mesh.vertices), len(mesh.loop_triangles)
        out = array("f")
        if nt == 0:
            return out
        co = [0.0] * (nv * 3)
        mesh.vertices.foreach_get("co", co)
        idx = [0] * (nt * 3)
        mesh.loop_triangles.foreach_get("vertices", idx)
        world = ev.matrix_world.copy()
        if to_volume is not None:
            world = to_volume @ world
        pts = [world @ Vector(co[3 * i:3 * i + 3]) for i in range(nv)]
        for i in idx:
            out.extend(pts[i])
        return out
    finally:
        ev.to_mesh_clear()


def npy(data: bytes, dtype: str, shape: tuple[int, ...]) -> bytes:
    """One array in the .npy format (version 1.0)."""
    header = f"{{'descr': '{dtype}', 'fortran_order': False, 'shape': {shape!r}, }}"
    pad = 16 - (10 + len(header) + 1) % 16
    header = header + " " * pad + "\n"
    return b"\x93NUMPY\x01\x00" + struct.pack("<H", len(header)) + header.encode() + data


def save_npz(path: str, tris: array, offsets: list[int], fps: float, fitted: bool) -> None:
    if sys.byteorder != "little":
        tris.byteswap()
    n = len(tris) // 9
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("tris.npy", npy(tris.tobytes(), "<f4", (n, 3, 3)))
        zf.writestr("offsets.npy", npy(struct.pack(f"<{len(offsets)}q", *offsets), "<i8",
                                       (len(offsets),)))
        zf.writestr("fps.npy", npy(struct.pack("<d", fps), "<f8", ()))
        zf.writestr("fitted.npy", npy(struct.pack("<q", int(fitted)), "<i8", ()))


def main() -> None:
    args = parse_args()
    scene = bpy.context.scene
    start, end = scene.frame_start, scene.frame_end
    if args.frames:
        a, _, b = args.frames.partition("-")
        start, end = int(a), int(b or a)
    objs = pick_objects(args, scene)
    volume = bpy.data.objects.get(args.volume)

    tris, offsets = array("f"), [0]
    frames = range(start, end + 1, max(1, args.step))
    for frame in frames:
        scene.frame_set(frame)
        depsgraph = bpy.context.evaluated_depsgraph_get()
        to_volume = volume.matrix_world.inverted() if volume is not None else None
        before = len(tris)
        for obj in objs:
            tris.extend(triangles(obj, depsgraph, to_volume))
        count = (len(tris) - before) // 9
        if count == 0:
            raise SystemExit(f"frame {frame}: the chosen objects have no triangles")
        offsets.append(offsets[-1] + count)
        print(f"frame {frame}: {count} triangles", flush=True)

    fps = scene.render.fps / scene.render.fps_base / max(1, args.step)
    save_npz(args.out, tris, offsets, fps, volume is not None)
    print(f"wrote {args.out}: {len(frames)} frames from {len(objs)} object(s), "
          f"{'in VoxelVolume space' if volume is not None else 'to be fitted by voxelgen'}")


main()
