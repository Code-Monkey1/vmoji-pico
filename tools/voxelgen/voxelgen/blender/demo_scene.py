"""Build a small demo scene in an empty Blender session (runs inside Blender).

Suzanne, Blender's monkey head, bobbing and turning once in 48 frames. Used to
try the export path without a .blend file:

    blender -b --factory-startup --python-exit-code 1 \
        --python tools/voxelgen/voxelgen/blender/demo_scene.py \
        --python tools/voxelgen/voxelgen/blender/export_frames.py -- --out suzanne.npz
"""

from __future__ import annotations

import math

import bpy  # type: ignore[import-not-found]

scene = bpy.context.scene
for obj in list(scene.objects):
    bpy.data.objects.remove(obj, do_unlink=True)

bpy.ops.mesh.primitive_monkey_add(size=2.0)
monkey = bpy.context.active_object
monkey.name = "Suzanne"
mod = monkey.modifiers.new("Smooth", "SUBSURF")
mod.levels = 1

scene.frame_start, scene.frame_end = 1, 48
scene.render.fps = 24
for frame, turn, lift in ((1, 0.0, 0.0), (25, math.pi, 0.25), (49, 2 * math.pi, 0.0)):
    monkey.rotation_euler = (0.0, 0.0, turn)
    monkey.location = (0.0, 0.0, lift)
    monkey.keyframe_insert("rotation_euler", frame=frame)
    monkey.keyframe_insert("location", frame=frame)
# Constant speed, so the loop has no pause at the seam.
for fcurve in monkey.animation_data.action.fcurves:
    for key in fcurve.keyframe_points:
        key.interpolation = "LINEAR"

# Frame 49 equals frame 1, so frames 1..48 loop seamlessly.
monkey.select_set(True)
print("demo scene: Suzanne, frames 1-48")
