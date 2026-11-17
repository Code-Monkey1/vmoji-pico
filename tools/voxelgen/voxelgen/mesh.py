"""Triangle meshes as scenes: load OBJ, STL or a Blender export, fit them into
the display, and test which sample points are inside.

Inside-ness: by default each frame is voxelised on a fine grid by ray parity
along the three axes, with a majority vote (``voxelize``), which takes
milliseconds. The exact alternative is the generalised winding number
(Jacobson et al., 2013): the solid angle the mesh subtends at a point, divided
by 4 pi, 1 inside a closed mesh and 0 outside, graceful on meshes with holes
or doubled faces, but slow (``--exact``). Pure numpy either way, so no
trimesh, rtree or embree.

A Blender export (voxelgen/blender/export_frames.py) is an .npz file with all
the frames' triangles concatenated in ``tris`` (n, 3, 3), ``offsets`` (frames
+ 1) delimiting each frame, ``fps``, and ``fitted`` (1 when the export is
already in display space, framed by a ``VoxelVolume`` empty).
"""

from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .sample import Field
from .sdf import rot_z, rotate


@dataclass
class MeshSequence:
    """One or more frames of triangles, in scene space once ``fit`` has run."""

    frames: list[np.ndarray]  # each (n, 3, 3) float
    fps: float = 25.0
    #: Already in scene space (a Blender export framed by VoxelVolume): don't refit.
    fitted: bool = False

    def fit(self, radius: float = 0.95, half_height: float = 0.95,
            centre: bool = True) -> MeshSequence:
        """Scale (and centre) every frame by the same amount so the whole
        sequence fits in the cylinder. One transform for all frames, so a
        moving object does not jitter."""
        allpts = np.concatenate([f.reshape(-1, 3) for f in self.frames])
        lo, hi = allpts.min(axis=0), allpts.max(axis=0)
        offset = np.zeros(3)
        if centre:
            offset = -(lo + hi) / 2.0
        shifted = allpts + offset
        r = np.max(np.hypot(shifted[:, 0], shifted[:, 1]))
        h = np.max(np.abs(shifted[:, 2]))
        scale = min(radius / max(r, 1e-9), half_height / max(h, 1e-9))
        return MeshSequence([(f + offset) * scale for f in self.frames], self.fps, True)


def winding_number(points: np.ndarray, tris: np.ndarray, chunk: int | None = None
                   ) -> np.ndarray:
    """Generalised winding number of every point; shape points.shape[:-1]."""
    if chunk is None:
        # Bound the (points x triangles x 3 x 3) temporaries to tens of MB.
        chunk = max(8, 400_000 // max(len(tris), 1))
    pts = points.reshape(-1, 3)
    out = np.empty(len(pts))
    for s in range(0, len(pts), chunk):
        p = pts[s:s + chunk, None, None, :]  # (m, 1, 1, 3)
        v = tris[None, :, :, :] - p  # (m, n, 3, 3)
        a, b, c = v[:, :, 0], v[:, :, 1], v[:, :, 2]
        la = np.linalg.norm(a, axis=-1)
        lb = np.linalg.norm(b, axis=-1)
        lc = np.linalg.norm(c, axis=-1)
        det = np.einsum("mnk,mnk->mn", a, np.cross(b, c))
        dot = (la * lb * lc + np.einsum("mnk,mnk->mn", a, b) * lc
               + np.einsum("mnk,mnk->mn", b, c) * la + np.einsum("mnk,mnk->mn", c, a) * lb)
        out[s:s + chunk] = np.arctan2(det, dot).sum(axis=1) / (2.0 * np.pi)
    return out.reshape(points.shape[:-1])


def _parity_along_z(tris: np.ndarray, res: int, lo: float, h: float) -> np.ndarray:
    """Inside-ness on a res^3 grid by casting rays up +z through every column.

    Every (triangle, column) pair whose column passes inside the triangle's
    footprint is a crossing; a cell is inside when an odd number of crossings
    lie below it. Vectorised over all pairs at once.
    """
    # Rays are nudged off the cell centres by an irrational fraction of a cell,
    # so a ray never passes exactly through an edge shared by two triangles
    # (that would count one crossing twice and flip the whole column).
    nudge = 1e-4 * np.array([np.sqrt(2.0), np.sqrt(3.0)])
    xy = tris[:, :, :2]
    mn = np.ceil((xy.min(axis=1) - lo) / h - 0.5 - nudge).astype(int)
    mx = np.floor((xy.max(axis=1) - lo) / h - 0.5 - nudge).astype(int)
    mn = np.clip(mn, 0, res)
    mx = np.clip(mx, -1, res - 1)
    w = np.maximum(mx[:, 0] - mn[:, 0] + 1, 0)
    hgt = np.maximum(mx[:, 1] - mn[:, 1] + 1, 0)
    counts = w * hgt
    toggles = np.zeros((res, res, res + 1), dtype=np.int32)
    total = int(counts.sum())
    if total == 0:
        return np.zeros((res, res, res), dtype=bool)
    tri = np.repeat(np.arange(len(tris)), counts)
    k = np.arange(total) - np.repeat(np.cumsum(counts) - counts, counts)
    i = mn[tri, 0] + k % w[tri]
    j = mn[tri, 1] + k // w[tri]
    px = lo + (i + 0.5 + nudge[0]) * h
    py = lo + (j + 0.5 + nudge[1]) * h
    a, b, c = tris[tri, 0], tris[tri, 1], tris[tri, 2]

    def edge(p, q):  # 2D cross product: which side of p->q the column is on
        return (q[:, 0] - p[:, 0]) * (py - p[:, 1]) - (q[:, 1] - p[:, 1]) * (px - p[:, 0])

    e0, e1, e2 = edge(b, c), edge(c, a), edge(a, b)
    area = e0 + e1 + e2
    inside = (((e0 >= 0) & (e1 >= 0) & (e2 >= 0)) | ((e0 <= 0) & (e1 <= 0) & (e2 <= 0)))
    inside &= area != 0
    if not inside.any():
        return np.zeros((res, res, res), dtype=bool)
    sel = np.flatnonzero(inside)
    z = (e0[sel] * a[sel, 2] + e1[sel] * b[sel, 2] + e2[sel] * c[sel, 2]) / area[sel]
    cell = np.clip(np.ceil((z - lo) / h - 0.5).astype(int), 0, res)
    np.add.at(toggles, (i[sel], j[sel], cell), 1)
    return (np.cumsum(toggles, axis=2)[:, :, :res] % 2) == 1


def voxelize(tris: np.ndarray, res: int = 96, extent: float = 1.0) -> np.ndarray:
    """Bool grid (res, res, res) over [-extent, extent]^3, indexed [x, y, z].

    Ray parity along each of the three axes, then a majority vote: a single
    axis gets stray columns wrong where a ray grazes an edge or the mesh has a
    small hole, but rarely two axes at the same cell. Much faster than the
    winding number (milliseconds per frame instead of minutes) at 96^3, where a
    cell is a twelfth of the LED pitch.
    """
    lo, h = -extent, 2.0 * extent / res
    t = np.asarray(tris, dtype=float)
    vz = _parity_along_z(t, res, lo, h)
    vx = _parity_along_z(t[:, :, [1, 2, 0]], res, lo, h).transpose(2, 0, 1)
    vy = _parity_along_z(t[:, :, [2, 0, 1]], res, lo, h).transpose(1, 2, 0)
    return (vz.astype(np.int8) + vx + vy) >= 2


def mesh_field(tris: np.ndarray, spin_rad: float = 0.0, exact: bool = False,
               res: int = 96) -> Field:
    """A field that is True inside the mesh, optionally turned about z.

    The default voxelises the mesh on a fine grid (``voxelize``); ``exact``
    uses the generalised winding number at every sample point instead: more
    robust to broken meshes, but minutes per frame on a few thousand triangles.
    """
    turn = rot_z(spin_rad)
    if not exact:
        grid = voxelize(tris, res)
        h = 2.0 / res

        def field(p: np.ndarray, _t: float) -> np.ndarray:
            q = rotate(p, turn) if spin_rad else p
            idx = np.floor((q + 1.0) / h).astype(int)
            ok = np.all((idx >= 0) & (idx < res), axis=-1)
            out = np.zeros(q.shape[:-1], dtype=bool)
            ii = idx[ok]
            out[ok] = grid[ii[:, 0], ii[:, 1], ii[:, 2]]
            return out

        return field

    # Cull: only test points inside the mesh's bounding sphere.
    centre = tris.reshape(-1, 3).mean(axis=0)
    radius = np.max(np.linalg.norm(tris.reshape(-1, 3) - centre, axis=1))

    def exact_field(p: np.ndarray, _t: float) -> np.ndarray:
        q = rotate(p, turn) if spin_rad else p
        out = np.zeros(q.shape[:-1], dtype=bool)
        near = np.linalg.norm(q - centre, axis=-1) <= radius
        if near.any():
            # abs(): a mesh with inverted normals is still a solid.
            out[near] = np.abs(winding_number(q[near], tris)) > 0.5
        return out

    return exact_field


# -- loaders --------------------------------------------------------------------------


def load(path: Path | str) -> MeshSequence:
    path = Path(path)
    ext = path.suffix.lower()
    if ext == ".obj":
        return MeshSequence([load_obj(path)])
    if ext == ".stl":
        return MeshSequence([load_stl(path)])
    if ext == ".npz":
        return load_npz(path)
    raise ValueError(f"unsupported mesh format {ext!r} (use .obj, .stl or a Blender .npz)")


def load_obj(path: Path | str) -> np.ndarray:
    """Triangles of a Wavefront OBJ (polygons are fanned). Ignores materials."""
    verts: list[list[float]] = []
    faces: list[np.ndarray] = []
    for line in Path(path).read_text(errors="replace").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "v":
            verts.append([float(x) for x in parts[1:4]])
        elif parts[0] == "f":
            idx = [int(tok.split("/")[0]) for tok in parts[1:]]
            idx = [i - 1 if i > 0 else len(verts) + i for i in idx]
            for k in range(1, len(idx) - 1):
                faces.append(np.array([idx[0], idx[k], idx[k + 1]]))
    if not faces:
        raise ValueError(f"{path}: no faces")
    v = np.asarray(verts, dtype=float)
    return v[np.asarray(faces)]


def load_stl(path: Path | str) -> np.ndarray:
    data = Path(path).read_bytes()
    if len(data) >= 84:
        (count,) = struct.unpack_from("<I", data, 80)
        if 84 + count * 50 == len(data):
            rec = np.frombuffer(data, dtype=np.dtype([("n", "<f4", 3), ("v", "<f4", (3, 3)),
                                                      ("attr", "<u2")]), offset=84)
            return rec["v"].astype(float)
    text = data.decode(errors="replace")
    verts = [[float(x) for x in line.split()[1:4]] for line in text.splitlines()
             if line.strip().startswith("vertex")]
    if not verts or len(verts) % 3:
        raise ValueError(f"{path}: not a valid STL")
    return np.asarray(verts, dtype=float).reshape(-1, 3, 3)


def load_npz(path: Path | str) -> MeshSequence:
    with np.load(path) as z:
        tris = z["tris"].astype(float)
        offsets = z["offsets"]
        fps = float(z["fps"]) if "fps" in z else 25.0
        fitted = bool(z["fitted"]) if "fitted" in z else False
    frames = [tris[offsets[i]:offsets[i + 1]] for i in range(len(offsets) - 1)]
    if not frames or any(len(f) == 0 for f in frames):
        raise ValueError(f"{path}: a frame has no triangles")
    return MeshSequence(frames, fps, fitted)
