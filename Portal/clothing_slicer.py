"""Roblox 585x559 Shirt & Pants UV template slicer.

Slices standard 585x559 classic Roblox clothing templates into per-part, per-face
RGBA PNG textures so 2007 OpenRBX renders real UV-mapped Shirts and Pants on
Torso, Left Arm, Right Arm, Left Leg, and Right Leg using native Decals.
"""

import io
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from PIL import Image

TEMPLATE_W = 585
TEMPLATE_H = 559

# NormalId integer values from Client/App/include/util/NormalId.h
FACE_TO_NORMAL_ID: Dict[str, int] = {
    "Right": 0,
    "Top": 1,
    "Back": 2,
    "Left": 3,
    "Bottom": 4,
    "Front": 5,
}

# Exact classic Roblox 585x559 template crop boxes: (left, top, right, bottom)
TORSO_BOXES: Dict[str, Tuple[int, int, int, int]] = {
    "Front":  (231, 74,  231 + 128, 74 + 128),
    "Back":   (427, 74,  427 + 128, 74 + 128),
    "Top":    (231, 8,   231 + 128, 8 + 64),
    "Bottom": (231, 204, 231 + 128, 204 + 64),
    "Right":  (165, 74,  165 + 64,  74 + 128),
    "Left":   (361, 74,  361 + 64,  74 + 128),
}

RIGHT_LIMB_BOXES: Dict[str, Tuple[int, int, int, int]] = {
    "Front":  (217, 355, 217 + 64, 355 + 128),
    "Back":   (85,  355, 85 + 64,  355 + 128),
    "Right":  (151, 355, 151 + 64, 355 + 128),
    "Left":   (19,  355, 19 + 64,  355 + 128),
    "Top":    (217, 289, 217 + 64, 289 + 64),
    "Bottom": (217, 485, 217 + 64, 485 + 64),
}

LEFT_LIMB_BOXES: Dict[str, Tuple[int, int, int, int]] = {
    "Front":  (308, 355, 308 + 64, 355 + 128),
    "Back":   (440, 355, 440 + 64, 355 + 128),
    "Left":   (374, 355, 374 + 64, 355 + 128),
    "Right":  (506, 355, 506 + 64, 355 + 128),
    "Top":    (308, 289, 308 + 64, 289 + 64),
    "Bottom": (308, 485, 308 + 64, 485 + 64),
}

PART_BOXES: Dict[str, Dict[str, Tuple[int, int, int, int]]] = {
    "Torso": TORSO_BOXES,
    "Right Arm": RIGHT_LIMB_BOXES,
    "Left Arm": LEFT_LIMB_BOXES,
    "Right Leg": RIGHT_LIMB_BOXES,
    "Left Leg": LEFT_LIMB_BOXES,
}

PARTS_BY_ITEM_TYPE: Dict[str, List[str]] = {
    "shirt": ["Torso", "Right Arm", "Left Arm"],
    "pants": ["Torso", "Right Leg", "Left Leg"],
}


def _open_template(raw_bytes: bytes) -> Image.Image:
    img = Image.open(io.BytesIO(raw_bytes)).convert("RGBA")
    if img.size != (TEMPLATE_W, TEMPLATE_H):
        img = img.resize((TEMPLATE_W, TEMPLATE_H), Image.Resampling.LANCZOS)
    return img


def slice_clothing_face(raw_bytes: bytes, part_name: str, face_name: str) -> Optional[bytes]:
    """Return RGBA PNG bytes for a single (part_name, face_name), or None if fully transparent."""
    boxes = PART_BOXES.get(part_name)
    if not boxes or face_name not in boxes:
        return None
    img = _open_template(raw_bytes)
    crop = img.crop(boxes[face_name])
    if face_name == "Bottom":
        crop = crop.transpose(Image.Transpose.ROTATE_180)
    # Skip faces that are 100% transparent
    alpha = crop.getchannel("A")
    if alpha.getbbox() is None:
        return None
    buf = io.BytesIO()
    crop.save(buf, format="PNG")
    return buf.getvalue()


def materialize_clothing_faces(
    item_id: int,
    item_type: str,
    raw_bytes: bytes,
    out_dir: Path,
) -> List[Tuple[str, str, Path]]:
    """Slice and save all non-transparent faces for a Shirt or Pants item.

    Returns list of (part_name, face_name, file_path).
    """
    parts = PARTS_BY_ITEM_TYPE.get(item_type, [])
    if not parts or not raw_bytes:
        return []

    out_dir.mkdir(parents=True, exist_ok=True)
    img = _open_template(raw_bytes)
    results: List[Tuple[str, str, Path]] = []

    for part_name in parts:
        slug = part_name.lower().replace(" ", "_")
        for face_name, box in PART_BOXES[part_name].items():
            crop = img.crop(box)
            if face_name == "Bottom":
                crop = crop.transpose(Image.Transpose.ROTATE_180)
            if crop.getchannel("A").getbbox() is None:
                continue
            fpath = (out_dir / f"cloth_{int(item_id)}_{slug}_{face_name.lower()}.png").resolve()
            crop.save(fpath, format="PNG")
            results.append((part_name, face_name, fpath))

    return results
