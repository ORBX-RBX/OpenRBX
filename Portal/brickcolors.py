"""Classic 2007 Roblox BrickColor palette for character customization."""

from typing import Dict, List, Tuple

# (BrickColor ID, Name, Hex)
CLASSIC_BRICK_COLORS: List[Tuple[int, str, str]] = [
    (1, "White", "#F2F3F3"),
    (208, "Light stone grey", "#E5E4DF"),
    (194, "Medium stone grey", "#A3A2A5"),
    (199, "Dark stone grey", "#635F62"),
    (26, "Black", "#1B2A35"),
    (21, "Bright red", "#C4281C"),
    (154, "Dark red", "#7B2E2F"),
    (22, "Medium red", "#DA867A"),
    (106, "Bright orange", "#DA8541"),
    (105, "Br. yellowish orange", "#E29B40"),
    (24, "Bright yellow", "#F5CD30"),
    (226, "Cool yellow", "#FDEA8D"),
    (5, "Brick yellow", "#D7C59A"),
    (18, "Nougat", "#CC8E69"),
    (192, "Reddish brown", "#694028"),
    (217, "Brown", "#7C5C46"),
    (37, "Bright green", "#4B974B"),
    (119, "Br. yellowish green", "#A4BD47"),
    (28, "Dark green", "#287F47"),
    (141, "Earth green", "#27462D"),
    (102, "Medium blue", "#6E99CA"),
    (23, "Bright blue", "#0D69AC"),
    (11, "Pastel Blue", "#80BBDB"),
    (107, "Bright bluish green", "#008F9C"),
    (45, "Light blue", "#B4D2E4"),
    (140, "Navy blue", "#002060"),
    (104, "Bright violet", "#6B327C"),
    (103, "Light reddish violet", "#E8BAC8"),
    (221, "Bright reddish lilac", "#CD6298"),
    (135, "Sand blue", "#74869D"),
    (151, "Sand green", "#789082"),
    (138, "Sand yellow", "#958A73"),
]

BRICK_COLOR_MAP: Dict[int, Tuple[str, str]] = {
    cid: (name, hex_val) for cid, name, hex_val in CLASSIC_BRICK_COLORS
}


def get_brick_color_hex(color_id: int) -> str:
    entry = BRICK_COLOR_MAP.get(int(color_id))
    return entry[1] if entry else "#A3A2A5"


def is_valid_brick_color(color_id: int) -> bool:
    return int(color_id) in BRICK_COLOR_MAP
