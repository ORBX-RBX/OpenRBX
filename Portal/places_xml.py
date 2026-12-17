"""2007-compatible Roblox XML (<roblox version="4">) generators.

Generates a clean minimal blank Baseplate RBXL for newly created empty places,
plus BodyColors RBXM and ShirtGraphic RBXM matching OpenRBX's XML format.
"""

from html import escape as xml_escape
from typing import Tuple

RBX_HEADER = (
    '<roblox xmlns:xmime="http://www.w3.org/2005/05/xmlmime" '
    'xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" '
    'xsi:noNamespaceSchemaLocation="http://www.roblox.com/roblox.xsd" version="4">\n'
    "\t<External>null</External>\n"
    "\t<External>nil</External>\n"
)
RBX_FOOTER = "</roblox>\n"


def _part_xml(
    ref_id: str,
    name: str,
    pos: Tuple[float, float, float],
    size: Tuple[float, float, float],
    brick_color: int,
    anchored: bool = True,
    top_surface: int = 3,
    bottom_surface: int = 4,
    cls: str = "Part",
    extra_props: str = "",
) -> str:
    x, y, z = pos
    sx, sy, sz = size
    return (
        f'\t\t<Item class="{cls}" referent="{ref_id}">\n'
        "\t\t\t<Properties>\n"
        f'\t\t\t\t<bool name="Anchored">{"true" if anchored else "false"}</bool>\n'
        '\t\t\t\t<token name="BackSurface">0</token>\n'
        f'\t\t\t\t<token name="BottomSurface">{bottom_surface}</token>\n'
        f'\t\t\t\t<int name="BrickColor">{brick_color}</int>\n'
        '\t\t\t\t<CoordinateFrame name="CFrame">\n'
        f"\t\t\t\t\t<X>{x}</X><Y>{y}</Y><Z>{z}</Z>\n"
        "\t\t\t\t\t<R00>1</R00><R01>0</R01><R02>0</R02>\n"
        "\t\t\t\t\t<R10>0</R10><R11>1</R11><R12>0</R12>\n"
        "\t\t\t\t\t<R20>0</R20><R21>0</R21><R22>1</R22>\n"
        "\t\t\t\t</CoordinateFrame>\n"
        '\t\t\t\t<bool name="CanCollide">true</bool>\n'
        '\t\t\t\t<float name="Elasticity">0.5</float>\n'
        '\t\t\t\t<token name="FormFactor">0</token>\n'
        '\t\t\t\t<float name="Friction">0.300000012</float>\n'
        '\t\t\t\t<token name="FrontSurface">0</token>\n'
        '\t\t\t\t<token name="LeftSurface">0</token>\n'
        '\t\t\t\t<bool name="Locked">false</bool>\n'
        f'\t\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        '\t\t\t\t<float name="Reflectance">0</float>\n'
        '\t\t\t\t<token name="RightSurface">0</token>\n'
        f'\t\t\t\t<token name="TopSurface">{top_surface}</token>\n'
        '\t\t\t\t<float name="Transparency">0</float>\n'
        '\t\t\t\t<bool name="archivable">true</bool>\n'
        '\t\t\t\t<token name="shape">1</token>\n'
        '\t\t\t\t<Vector3 name="size">\n'
        f"\t\t\t\t\t<X>{sx}</X><Y>{sy}</Y><Z>{sz}</Z>\n"
        "\t\t\t\t</Vector3>\n"
        f"{extra_props}"
        "\t\t\t</Properties>\n"
        "\t\t</Item>\n"
    )


def generate_baseplate_xml() -> str:
    """Generate a clean minimal blank Baseplate RBXL with a central SpawnLocation."""
    baseplate = _part_xml(
        ref_id="RBX1",
        name="Baseplate",
        pos=(0, -1, 0),
        size=(160, 2, 160),
        brick_color=199,
        anchored=True,
    )
    spawn = _part_xml(
        ref_id="RBX2",
        name="SpawnLocation",
        pos=(0, 1.0, 0),
        size=(6, 1.2, 6),
        brick_color=194,
        anchored=True,
        top_surface=0,
        cls="SpawnLocation",
        extra_props=(
            '\t\t\t\t<bool name="AllowTeamChangeOnTouch">false</bool>\n'
            '\t\t\t\t<int name="Duration">10</int>\n'
            '\t\t\t\t<bool name="Enabled">true</bool>\n'
            '\t\t\t\t<bool name="Neutral">true</bool>\n'
        ),
    )
    return (
        RBX_HEADER
        + '\t<Item class="Workspace" referent="RBX0">\n'
        + "\t\t<Properties>\n"
        + '\t\t\t<string name="Name">Workspace</string>\n'
        + "\t\t</Properties>\n"
        + baseplate
        + spawn
        + "\t</Item>\n"
        + '\t<Item class="Lighting" referent="RBXLIGHT">\n'
        + "\t\t<Properties>\n"
        + '\t\t\t<string name="Name">Lighting</string>\n'
        + '\t\t\t<string name="TimeOfDay">14:00:00</string>\n'
        + "\t\t</Properties>\n"
        + "\t</Item>\n"
        + '\t<Item class="Players" referent="RBXPLR">\n'
        + "\t\t<Properties>\n"
        + '\t\t\t<string name="Name">Players</string>\n'
        + "\t\t</Properties>\n"
        + "\t</Item>\n"
        + '\t<Item class="StarterPack" referent="RBXSP">\n'
        + "\t\t<Properties>\n"
        + '\t\t\t<string name="Name">StarterPack</string>\n'
        + "\t\t</Properties>\n"
        + "\t</Item>\n"
        + RBX_FOOTER
    )


def generate_body_colors_xml(
    head_color: int,
    torso_color: int,
    left_arm_color: int,
    right_arm_color: int,
    left_leg_color: int,
    right_leg_color: int,
) -> str:
    """Exact BodyColors RBXM schema from PROTOCOL_SPEC.md Section 5.2."""
    return (
        RBX_HEADER
        + '\t<Item class="BodyColors">\n'
        + "\t\t<Properties>\n"
        + f'\t\t\t<int name="HeadColor">{int(head_color)}</int>\n'
        + f'\t\t\t<int name="LeftArmColor">{int(left_arm_color)}</int>\n'
        + f'\t\t\t<int name="LeftLegColor">{int(left_leg_color)}</int>\n'
        + '\t\t\t<string name="Name">Body Colors</string>\n'
        + f'\t\t\t<int name="RightArmColor">{int(right_arm_color)}</int>\n'
        + f'\t\t\t<int name="RightLegColor">{int(right_leg_color)}</int>\n'
        + f'\t\t\t<int name="TorsoColor">{int(torso_color)}</int>\n'
        + '\t\t\t<bool name="archivable">true</bool>\n'
        + "\t\t</Properties>\n"
        + "\t</Item>\n"
        + RBX_FOOTER
    )


def generate_shirt_graphic_xml(texture_url: str, name: str = "Shirt Graphic") -> str:
    """Exact 2007 ShirtGraphic (T-Shirt) RBXM schema from PROTOCOL_SPEC.md Section 5.2."""
    return (
        '<roblox version="4">\n'
        "\t<External>null</External>\n"
        "\t<External>nil</External>\n"
        '\t<Item class="ShirtGraphic">\n'
        "\t\t<Properties>\n"
        f'\t\t\t<Content name="Graphic"><url>{xml_escape(texture_url)}</url></Content>\n'
        f'\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        "\t\t</Properties>\n"
        "\t</Item>\n"
        "</roblox>\n"
    )


def generate_shirt_xml(
    torso_color: int,
    left_sleeve_color: int,
    right_sleeve_color: int,
    graphic_url: str = "",
    name: str = "Shirt",
    shirt_template_url: str = "",
) -> str:
    """Shirt RBXM supporting native ShirtTemplate (585x559) and legacy solid-color fallback."""
    template_prop = (
        f'\t\t\t<Content name="ShirtTemplate"><url>{xml_escape(shirt_template_url)}</url></Content>\n'
        if shirt_template_url
        else ""
    )
    graphic_prop = (
        f'\t\t\t<Content name="Graphic"><url>{xml_escape(graphic_url)}</url></Content>\n'
        if graphic_url
        else '\t\t\t<Content name="Graphic"><null></null></Content>\n'
    )
    return (
        '<roblox version="4">\n'
        "\t<External>null</External>\n"
        "\t<External>nil</External>\n"
        '\t<Item class="Shirt">\n'
        "\t\t<Properties>\n"
        f"{template_prop}"
        f"{graphic_prop}"
        f'\t\t\t<int name="LeftSleeveColor">{int(left_sleeve_color)}</int>\n'
        f'\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        f'\t\t\t<int name="RightSleeveColor">{int(right_sleeve_color)}</int>\n'
        f'\t\t\t<int name="TorsoColor">{int(torso_color)}</int>\n'
        "\t\t</Properties>\n"
        "\t</Item>\n"
        "</roblox>\n"
    )


def generate_pants_xml(pants_template_url: str, name: str = "Pants") -> str:
    """Native Pants RBXM (PantsTemplate 585x559)."""
    return (
        '<roblox version="4">\n'
        "\t<External>null</External>\n"
        "\t<External>nil</External>\n"
        '\t<Item class="Pants">\n'
        "\t\t<Properties>\n"
        f'\t\t\t<Content name="PantsTemplate"><url>{xml_escape(pants_template_url)}</url></Content>\n'
        f'\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        "\t\t</Properties>\n"
        "\t</Item>\n"
        "</roblox>\n"
    )


def generate_hat_xml(
    name: str,
    brick_color: int = 24,
    mesh_url: str = "",
    texture_url: str = "",
    attach_x: float = 0.0,
    attach_y: float = 0.0,
    attach_z: float = 0.0,
    attachment_part: str = "Head",
) -> str:
    """2007 Hat RBXM (Hat -> Part[Handle] -> optional SpecialMesh + optional AttachmentPart)."""
    mesh_block = ""
    if mesh_url:
        tex_xml = (
            f'\t\t\t\t\t<Content name="TextureId"><url>{xml_escape(texture_url)}</url></Content>\n'
            if texture_url
            else '\t\t\t\t\t<Content name="TextureId"><null></null></Content>\n'
        )
        mesh_block = (
            '\t\t\t<Item class="SpecialMesh">\n'
            "\t\t\t\t<Properties>\n"
            '\t\t\t\t\t<token name="MeshType">5</token>\n'
            f'\t\t\t\t\t<Content name="MeshId"><url>{xml_escape(mesh_url)}</url></Content>\n'
            f"{tex_xml}"
            '\t\t\t\t\t<Vector3 name="Scale"><X>1</X><Y>1</Y><Z>1</Z></Vector3>\n'
            '\t\t\t\t\t<Vector3 name="VertexColor"><X>1</X><Y>1</Y><Z>1</Z></Vector3>\n'
            "\t\t\t\t</Properties>\n"
            "\t\t\t</Item>\n"
        )
    elif texture_url:
        mesh_block = (
            '\t\t\t<Item class="Decal">\n'
            "\t\t\t\t<Properties>\n"
            '\t\t\t\t\t<token name="Face">5</token>\n'
            '\t\t\t\t\t<string name="Name">Decal</string>\n'
            f'\t\t\t\t\t<Content name="Texture"><url>{xml_escape(texture_url)}</url></Content>\n'
            "\t\t\t\t</Properties>\n"
            "\t\t\t</Item>\n"
        )
    clean_part = (attachment_part or "Head").strip()
    attach_tag_xml = ""
    if clean_part and clean_part != "Head":
        attach_tag_xml = (
            '\t\t<Item class="StringValue">\n'
            "\t\t\t<Properties>\n"
            '\t\t\t\t<string name="Name">AttachmentPart</string>\n'
            f'\t\t\t\t<string name="Value">{xml_escape(clean_part)}</string>\n'
            "\t\t\t</Properties>\n"
            "\t\t</Item>\n"
        )
    return (
        '<roblox version="4">\n'
        "\t<External>null</External>\n"
        "\t<External>nil</External>\n"
        '\t<Item class="Hat">\n'
        "\t\t<Properties>\n"
        '\t\t\t<CoordinateFrame name="AttachmentPoint">\n'
        f"\t\t\t\t<X>{float(attach_x):g}</X><Y>{float(attach_y):g}</Y><Z>{float(attach_z):g}</Z>\n"
        "\t\t\t\t<R00>-1</R00><R01>0</R01><R02>0</R02>\n"
        "\t\t\t\t<R10>0</R10><R11>1</R11><R12>0</R12>\n"
        "\t\t\t\t<R20>0</R20><R21>0</R21><R22>-1</R22>\n"
        "\t\t\t</CoordinateFrame>\n"
        f'\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        "\t\t</Properties>\n"
        f"{attach_tag_xml}"
        '\t\t<Item class="Part">\n'
        "\t\t\t<Properties>\n"
        '\t\t\t\t<string name="Name">Handle</string>\n'
        f'\t\t\t\t<int name="BrickColor">{int(brick_color)}</int>\n'
        '\t\t\t\t<bool name="CanCollide">false</bool>\n'
        '\t\t\t\t<token name="FormFactor">0</token>\n'
        '\t\t\t\t<Vector3 name="size"><X>2</X><Y>1</Y><Z>2</Z></Vector3>\n'
        "\t\t\t</Properties>\n"
        f"{mesh_block}"
        "\t\t</Item>\n"
        "\t</Item>\n"
        "</roblox>\n"
    )


def generate_face_decal_xml(texture_url: str, name: str = "face") -> str:
    """Face Decal RBXM (supported natively by patched Player.cpp + server Lua fallback)."""
    return (
        '<roblox version="4">\n'
        "\t<External>null</External>\n"
        "\t<External>nil</External>\n"
        '\t<Item class="Decal">\n'
        "\t\t<Properties>\n"
        '\t\t\t<token name="Face">5</token>\n'
        f'\t\t\t<string name="Name">{xml_escape(name)}</string>\n'
        f'\t\t\t<Content name="Texture"><url>{xml_escape(texture_url)}</url></Content>\n'
        "\t\t</Properties>\n"
        "\t</Item>\n"
        "</roblox>\n"
    )
