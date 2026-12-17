"""Convert binary .mesh files (v2.00-v5.00) to 2007 ASCII version 1.00."""

import re
import struct
from typing import List, Optional, Tuple


_NUM_RE = r"[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?"
_V1_TRIPLE_RE = re.compile(
    rf"\[({_NUM_RE}),({_NUM_RE}),({_NUM_RE})\]"
    rf"\[({_NUM_RE}),({_NUM_RE}),({_NUM_RE})\]"
    rf"\[({_NUM_RE}),({_NUM_RE}),({_NUM_RE})\]"
)


def _fmt_float(val: float) -> str:
    if abs(val) < 1e-7:
        return "0"
    return f"{val:.6g}"


def _build_v1_mesh(
    vertices: List[Tuple[float, float, float, float, float, float, float, float]],
    faces: List[Tuple[int, int, int]],
) -> bytes:
    if not faces or not vertices:
        raise ValueError("Mesh contains no geometry.")
    parts: List[str] = [f"version 1.00\n{len(faces)}\n"]
    nv = len(vertices)
    for a, b, c in faces:
        if a >= nv or b >= nv or c >= nv:
            raise ValueError("Mesh face references out-of-range vertex index.")
        for idx in (a, b, c):
            vx, vy, vz, nx, ny, nz, tu, tv = vertices[idx]
            parts.append(
                f"[{_fmt_float(vx * 2.0)},{_fmt_float(vy * 2.0)},{_fmt_float(vz * 2.0)}]"
                f"[{_fmt_float(nx)},{_fmt_float(ny)},{_fmt_float(nz)}]"
                f"[{_fmt_float(tu)},{_fmt_float(1.0 - tv)},0]"
            )
    return "".join(parts).encode("ascii")


def _parse_v1(text: str, scale_positions: float) -> bytes:
    lines = text.splitlines()
    if len(lines) < 3:
        raise ValueError("Invalid ASCII mesh header.")
    num_faces = int(lines[1].strip())
    if num_faces <= 0:
        raise ValueError("Mesh must contain at least one triangle.")
    body = "".join(lines[2:])
    triples = _V1_TRIPLE_RE.findall(body)
    if len(triples) != num_faces * 3:
        raise ValueError("Invalid ASCII mesh vertex count.")
    if scale_positions == 1.0 and lines[0].strip() == "version 1.00" and not re.search(r"\s", body):
        return (lines[0].strip() + "\n" + str(num_faces) + "\n" + body).encode("ascii")

    out: List[str] = [f"version 1.00\n{num_faces}\n"]
    for t in triples:
        vx, vy, vz = float(t[0]) * scale_positions, float(t[1]) * scale_positions, float(t[2]) * scale_positions
        nx, ny, nz = float(t[3]), float(t[4]), float(t[5])
        tu, tv, tw = float(t[6]), float(t[7]), float(t[8])
        out.append(
            f"[{_fmt_float(vx)},{_fmt_float(vy)},{_fmt_float(vz)}]"
            f"[{_fmt_float(nx)},{_fmt_float(ny)},{_fmt_float(nz)}]"
            f"[{_fmt_float(tu)},{_fmt_float(tv)},{_fmt_float(tw)}]"
        )
    return "".join(out).encode("ascii")


def _extract_vertices(buf: bytes, offset: int, count: int, stride: int) -> List[Tuple[float, float, float, float, float, float, float, float]]:
    if stride < 32 or offset + count * stride > len(buf):
        raise ValueError("Truncated vertex buffer in .mesh file.")
    verts = []
    for i in range(count):
        verts.append(struct.unpack_from("<3f3f2f", buf, offset + i * stride))
    return verts


def _extract_faces(buf: bytes, offset: int, count: int, stride: int = 12) -> List[Tuple[int, int, int]]:
    if stride < 12 or offset + count * stride > len(buf):
        raise ValueError("Truncated face buffer in .mesh file.")
    faces = []
    for i in range(count):
        faces.append(struct.unpack_from("<III", buf, offset + i * stride))
    return faces


def _slice_lod0(faces: List[Tuple[int, int, int]], buf: bytes, offset: int, lod_count: int, lod_stride: int = 4) -> List[Tuple[int, int, int]]:
    if lod_count >= 2 and lod_stride >= 4 and offset + lod_count * lod_stride <= len(buf):
        offsets = [struct.unpack_from("<I", buf, offset + i * lod_stride)[0] for i in range(lod_count)]
        start, end = offsets[0], offsets[1]
        if 0 <= start < end <= len(faces):
            return faces[start:end]
    return faces


def is_v1_mesh(raw: bytes) -> bool:
    if not raw:
        return False
    nl = raw.find(b"\n")
    if nl == -1:
        return False
    return raw[:nl].strip() == b"version 1.00"


def normalize_mesh_to_v1(raw: bytes) -> Tuple[Optional[bytes], Optional[str]]:
    """Convert any supported .mesh (v1.00-v5.00) into 2007-compatible version 1.00 ASCII bytes."""
    if not raw:
        return None, "Mesh file is empty."

    nl = raw.find(b"\n")
    if nl == -1 or nl > 64:
        return None, "Unrecognized .mesh file header."

    header_str = raw[:nl].decode("ascii", errors="ignore").strip()
    rest = raw[nl + 1:]

    try:
        if header_str == "version 1.00":
            return _parse_v1(raw.decode("ascii"), 1.0), None
        if header_str == "version 1.01":
            return _parse_v1(raw.decode("ascii"), 2.0), None

        if header_str == "version 2.00":
            if len(rest) < 12:
                return None, "Corrupt version 2.00 .mesh header."
            cb_size, cb_vertex, cb_face, num_verts, num_faces = struct.unpack_from("<HBBII", rest, 0)
            v_off = cb_size
            f_off = v_off + num_verts * cb_vertex
            verts = _extract_vertices(rest, v_off, num_verts, cb_vertex)
            faces = _extract_faces(rest, f_off, num_faces, cb_face)
            return _build_v1_mesh(verts, faces), None

        if header_str in ("version 3.00", "version 3.01"):
            if len(rest) < 16:
                return None, f"Corrupt {header_str} .mesh header."
            cb_size, cb_vertex, cb_face, cb_lod, c_lods, num_verts, num_faces = struct.unpack_from("<HBBHHII", rest, 0)
            v_off = cb_size
            f_off = v_off + num_verts * cb_vertex
            lod_off = f_off + num_faces * cb_face
            verts = _extract_vertices(rest, v_off, num_verts, cb_vertex)
            faces = _extract_faces(rest, f_off, num_faces, cb_face)
            faces = _slice_lod0(faces, rest, lod_off, c_lods, cb_lod)
            return _build_v1_mesh(verts, faces), None

        if header_str in ("version 4.00", "version 4.01", "version 5.00"):
            if len(rest) < 24:
                return None, f"Corrupt {header_str} .mesh header."
            cb_size, _lod_type, num_verts, num_faces, num_lods, num_bones, _bone_names_sz, _num_subsets, _hq_lod, _unused = (
                struct.unpack_from("<HHIIHHIHBB", rest, 0)
            )
            v_off = cb_size
            f_off = v_off + num_verts * 40 + (num_verts * 8 if num_bones > 0 else 0)
            lod_off = f_off + num_faces * 12
            verts = _extract_vertices(rest, v_off, num_verts, 40)
            faces = _extract_faces(rest, f_off, num_faces, 12)
            faces = _slice_lod0(faces, rest, lod_off, num_lods, 4)
            return _build_v1_mesh(verts, faces), None

        return None, f"Unsupported .mesh version '{header_str}'. Upload a supported .mesh file (v1.00 - v5.00)."
    except (ValueError, UnicodeDecodeError, struct.error) as exc:
        return None, f"Invalid .mesh file: {exc}"
