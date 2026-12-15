#!/usr/bin/env bash
# Rebuild the full shipped playlist, including Blender's Suzanne.
set -euo pipefail

usage() {
    cat <<'HELP'
Usage: tools/regenerate-animations.sh [-h|--help]

Read vmoji-fw/MAGIC_FLAGS.h, rebuild the built-ins and Blender demo with
voxelgen, then check the firmware playlist. Requires Blender on PATH and
tools/voxelgen/.venv (see docs/animations.md). Leaves playlist.h alone.
HELP
}
if (( $# )); then
    if (( $# == 1 )) && [[ $1 == -h || $1 == --help ]]; then usage; exit 0; fi
    usage >&2
    exit 2
fi

cd "$(dirname "$(readlink -f "$0")")/voxelgen"
python="$PWD/.venv/bin/python"
if [[ ! -x $python ]] || ! command -v blender >/dev/null; then
    usage >&2
    exit 1
fi

# Keep the intermediate mesh out of the tree and its random path out of the header.
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
blender -b --factory-startup --python-exit-code 1 \
    --python voxelgen/blender/demo_scene.py \
    --python voxelgen/blender/export_frames.py -- --out "$tmp/suzanne.npz"
(
    export PYTHONPATH="$PWD"
    cd "$tmp"
    "$python" -m voxelgen mesh suzanne.npz --name suzanne --frame-ms 60 --out suzanne.h
)
# Preserve the scene title and the complete recipe, including the export step.
"$python" - "$tmp/suzanne.h" <<'PY'
import sys
from voxelgen import animfile
from voxelgen.geometry import FIRMWARE_DIR

clip = animfile.read(sys.argv[1])
clip.title = "Suzanne, Blender's monkey head, bobbing and turning"
animfile.write(clip, FIRMWARE_DIR / "animations/suzanne.h",
               "tools/regenerate-animations.sh (blender -b --factory-startup "
               "--python voxelgen/blender/demo_scene.py --python voxelgen/blender/export_frames.py "
               "-- --out suzanne.npz, then python -m voxelgen mesh suzanne.npz "
               "--name suzanne --frame-ms 60)")
PY
"$python" -m voxelgen build
"$python" -m voxelgen check
