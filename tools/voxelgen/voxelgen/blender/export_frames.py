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
"""

from __future__ import annotations

import argparse
import sys

import bpy  # type: ignore[import-not-found]
import numpy as np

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


def triangles(obj, depsgraph, to_volume: np.ndarray | None) -> np.ndarray:
    ev = obj.evaluated_get(depsgraph)
    mesh = ev.to_mesh()
    try:
        mesh.calc_loop_triangles()
        nv, nt = len(mesh.vertices), len(mesh.loop_triangles)
        if nt == 0:
            return np.zeros((0, 3, 3), dtype=np.float32)
        co = np.empty(nv * 3, dtype=np.float64)
        mesh.vertices.foreach_get("co", co)
        idx = np.empty(nt * 3, dtype=np.int64)
        mesh.loop_triangles.foreach_get("vertices", idx)
        world = np.array(ev.matrix_world, dtype=np.float64)
        if to_volume is not None:
            world = to_volume @ world
        pts = co.reshape(-1, 3) @ world[:3, :3].T + world[:3, 3]
        return pts[idx.reshape(-1, 3)].astype(np.float32)
    finally:
        ev.to_mesh_clear()


def main() -> None:
    args = parse_args()
    scene = bpy.context.scene
    start, end = scene.frame_start, scene.frame_end
    if args.frames:
        a, _, b = args.frames.partition("-")
        start, end = int(a), int(b or a)
    objs = pick_objects(args, scene)
    volume = bpy.data.objects.get(args.volume)

    chunks, offsets = [], [0]
    for frame in range(start, end + 1, max(1, args.step)):
        scene.frame_set(frame)
        depsgraph = bpy.context.evaluated_depsgraph_get()
        to_volume = (np.array(volume.matrix_world.inverted(), dtype=np.float64)
                     if volume is not None else None)
        tris = [triangles(o, depsgraph, to_volume) for o in objs]
        frame_tris = np.concatenate(tris) if tris else np.zeros((0, 3, 3), np.float32)
        if len(frame_tris) == 0:
            raise SystemExit(f"frame {frame}: the chosen objects have no triangles")
        chunks.append(frame_tris)
        offsets.append(offsets[-1] + len(frame_tris))
        print(f"frame {frame}: {len(frame_tris)} triangles", flush=True)

    fps = scene.render.fps / scene.render.fps_base / max(1, args.step)
    np.savez_compressed(args.out, tris=np.concatenate(chunks), offsets=np.array(offsets),
                        fps=np.array(fps), fitted=np.array(1 if volume is not None else 0))
    print(f"wrote {args.out}: {len(chunks)} frames from {len(objs)} object(s), "
          f"{'in VoxelVolume space' if volume is not None else 'to be fitted by voxelgen'}")


main()
