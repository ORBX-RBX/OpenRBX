"""Ventus 2007 Portal — Flask Application."""

import datetime
import gzip
import hashlib
import hmac
import math
import re
import secrets
import threading
import time
import urllib.parse
from collections import deque
from pathlib import Path
from typing import Any, Dict, Optional, Tuple
from markupsafe import Markup, escape

from flask import (
    Flask,
    Response,
    abort,
    g,
    jsonify,
    make_response,
    redirect,
    render_template,
    request,
    send_file,
    url_for,
)
from itsdangerous import BadSignature, SignatureExpired, URLSafeTimedSerializer
from werkzeug.middleware.proxy_fix import ProxyFix

from brickcolors import CLASSIC_BRICK_COLORS, get_brick_color_hex, is_valid_brick_color
from clothing_slicer import (
    FACE_TO_NORMAL_ID,
    materialize_clothing_faces,
    slice_clothing_face,
)
from config import PortalConfig
from i18n import SUPPORTED_LANG_CODES, SUPPORTED_LANGUAGES, detect_language, translate
from database import (
    AVATAR_CATALOG_TYPES,
    CATALOG_ITEM_TYPES,
    CLASSIC_TSHIRTS,
    DEV_ASSET_TYPES,
    TSHIRT_BY_ID,
    TSHIRT_BY_TEXTURE_ID,
    accept_friend_request,
    acquire_catalog_item,
    add_comment,
    admin_delete_catalog_item,
    admin_delete_model,
    admin_delete_place,
    allocate_game_port,
    authenticate_user,
    clear_job_presence,
    clear_user_in_game,
    clear_user_presence,
    consume_auth_ticket,
    count_incoming_friend_requests,
    count_place_favorites,
    count_unread_messages,
    create_auth_ticket,
    create_catalog_item,
    create_model,
    create_news_post,
    create_place,
    create_session,
    create_user,
    delete_catalog_item,
    delete_comment,
    delete_message_for_user,
    delete_news_post,
    delete_place,
    delete_session,
    equip_catalog_item,
    get_active_ban,
    get_active_job_for_place,
    get_catalog_item,
    get_comment,
    get_friendship_status,
    get_job_by_id,
    get_message_for_user,
    get_model,
    get_place,
    get_places_by_creator,
    get_user_by_id,
    get_user_by_session,
    get_user_by_username,
    get_user_equipped_items,
    get_user_owned_emotes,
    get_user_presence,
    normalize_emote_command,
    increment_place_visits,
    init_db,
    is_place_favorited,
    list_catalog_items,
    list_comments,
    list_friend_activity,
    list_friends,
    list_inbox_messages,
    list_incoming_friend_requests,
    list_models,
    list_news_posts,
    list_outgoing_friend_requests,
    list_places,
    list_sent_messages,
    list_user_favorite_places,
    list_user_inventory,
    list_users,
    record_real_place_visit,
    remove_active_job,
    remove_friendship,
    save_active_job,
    search_places,
    search_users,
    send_friend_request,
    send_message,
    set_user_admin,
    set_user_banned,
    set_user_in_game,
    toggle_place_favorite,
    touch_active_job_record,
    touch_user_last_seen,
    unequip_catalog_item,
    update_catalog_item,
    update_place,
    update_place_rbxl,
    update_user_appearance,
    update_user_blurb,
    update_user_chat_mode,
    update_user_status,
    user_owns_item,
)
from profanity import censor_profanity
from lua_scripts import (
    build_character_appearance_url,
    generate_gameserver_script,
    generate_join_script,
    generate_visit_script,
)
from places_xml import (
    apply_hat_transform_xml,
    generate_baseplate_xml,
    generate_body_colors_xml,
    generate_face_decal_xml,
    generate_hat_xml,
    generate_pants_xml,
    generate_shirt_graphic_xml,
    generate_shirt_xml,
)
from mesh_converter import is_v1_mesh, normalize_mesh_to_v1
from webservice_bridge import WebServiceBridge, WebServiceError, make_no_image_svg


def _ensure_v1_mesh(mesh_blob: Optional[bytes]) -> Optional[bytes]:
    """Ensure legacy 2007 clients/RBXGS always receive a version 1.00 ASCII .mesh."""
    if not mesh_blob or is_v1_mesh(mesh_blob):
        return mesh_blob
    converted, err = normalize_mesh_to_v1(mesh_blob)
    if converted and not err:
        return converted
    return mesh_blob

def _form_float(form: Any, field: str, default: float, lo: float, hi: float) -> float:
    raw = (form.get(field) or "").strip()
    if not raw:
        return default
    try:
        val = float(raw)
    except ValueError:
        return default
    if not math.isfinite(val):
        return default
    return max(lo, min(hi, val))


def _parse_attachment_transform(form: Any, fallback: Optional[Dict[str, Any]] = None) -> Dict[str, float]:
    fb = fallback or {}

    def f(key: str, default: float) -> float:
        val = fb.get(key)
        try:
            return float(val) if val is not None else default
        except (TypeError, ValueError):
            return default

    return {
        "attach_x": _form_float(form, "attach_x", f("attach_x", 0.0), -10.0, 10.0),
        "attach_y": _form_float(form, "attach_y", f("attach_y", 0.0), -10.0, 10.0),
        "attach_z": _form_float(form, "attach_z", f("attach_z", 0.0), -10.0, 10.0),
        "attach_rx": _form_float(form, "attach_rx", f("attach_rx", 0.0), -180.0, 180.0),
        "attach_ry": _form_float(form, "attach_ry", f("attach_ry", 0.0), -180.0, 180.0),
        "attach_rz": _form_float(form, "attach_rz", f("attach_rz", 0.0), -180.0, 180.0),
        "attach_sx": _form_float(form, "attach_sx", f("attach_sx", 1.0), 0.1, 10.0),
        "attach_sy": _form_float(form, "attach_sy", f("attach_sy", 1.0), 0.1, 10.0),
        "attach_sz": _form_float(form, "attach_sz", f("attach_sz", 1.0), 0.1, 10.0),
    }


USERNAME_RE = re.compile(r"^[A-Za-z0-9_]{3,20}$")
MODEL_ASSET_ID_OFFSET = 100000
CATALOG_ASSET_ID_OFFSET = 200000
CATALOG_TEXTURE_ID_OFFSET = 300000
CATALOG_MESH_ID_OFFSET = 400000
AUDIO_ASSET_ID_OFFSET = 500000
# Synthetic numeric IDs for local Studio test players. Kept far above real
# auto-increment account IDs so test clients never collide with a portal user.
STUDIO_TEST_USER_ID_BASE = 1_000_000_000
CATALOG_TYPE_LABELS = {
    "hat": "Hat",
    "tshirt": "T-Shirt",
    "shirt": "Shirt",
    "pants": "Pants",
    "face": "Face",
    "accessory": "Accessory",
    "emote": "Emote",
    "animation": "Animation",
    "audio": "Audio",
    "model": "Model",
}
ALLOWED_IMAGE_MIMES = {
    "image/png",
    "image/jpeg",
    "image/gif",
    "image/webp",
}
THUMB_NO_CACHE_HEADERS = {
    "Cache-Control": "no-store, no-cache, must-revalidate, max-age=0",
    "Pragma": "no-cache",
    "Expires": "0",
}


def create_app() -> Flask:
    app = Flask(
        __name__,
        template_folder=str(Path(__file__).resolve().parent / "templates"),
        static_folder=str(Path(__file__).resolve().parent / "static"),
    )
    app.wsgi_app = ProxyFix(app.wsgi_app, x_for=1, x_proto=1, x_host=1, x_prefix=1)
    app.secret_key = PortalConfig.SECRET_KEY
    app.config["MAX_CONTENT_LENGTH"] = 16 * 1024 * 1024

    def thumb_version(obj: Optional[Dict[str, Any]]) -> int:
        if not obj:
            return 0
        try:
            return int(obj.get("updated_at") or obj.get("created_at") or 0)
        except (TypeError, ValueError):
            return 0

    app.jinja_env.globals["thumb_version"] = thumb_version

    init_db()

    def get_place_rbxl_xml(place: Dict[str, Any]) -> str:
        content = place.get("rbxl_content")
        return content if content else generate_baseplate_xml()

    def materialize_place_file(place: Dict[str, Any]) -> str:
        """Write place RBXL to disk and return a file:// ContentId for local WebService."""
        PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
        rbxl_path = (PortalConfig.PLACES_DIR / f"place_{int(place['id'])}.rbxl").resolve()
        rbxl_path.write_text(get_place_rbxl_xml(place), encoding="utf-8")
        return f"file://{rbxl_path}"

    upload_signer = URLSafeTimedSerializer(PortalConfig.SECRET_KEY, salt="studio-upload")

    def make_upload_token(user_id: int) -> str:
        return upload_signer.dumps({"uid": int(user_id)})

    def verify_upload_token(token: str) -> Optional[int]:
        if not token:
            return None
        try:
            data = upload_signer.loads(token, max_age=900)
            uid = data.get("uid")
            return int(uid) if uid else None
        except (BadSignature, SignatureExpired, Exception):
            return None

    def parse_uploaded_thumbnail(file_storage) -> Tuple[Optional[bytes], Optional[str], Optional[str]]:
        """Validate an uploaded thumbnail image. Returns (bytes, mime, error)."""
        if not file_storage or not file_storage.filename:
            return None, None, None
        raw = file_storage.read()
        if not raw:
            return None, None, "Uploaded thumbnail is empty."
        if len(raw) > 4 * 1024 * 1024:
            return None, None, "Thumbnail must be 4 MB or smaller."
        mime = None
        if raw[:8] == b"\x89PNG\r\n\x1a\n":
            mime = "image/png"
        elif raw[:3] == b"\xff\xd8\xff":
            mime = "image/jpeg"
        elif raw[:6] in (b"GIF87a", b"GIF89a"):
            mime = "image/gif"
        elif raw[:4] == b"RIFF" and raw[8:12] == b"WEBP":
            mime = "image/webp"
        if not mime:
            return None, None, "Invalid thumbnail format. Use PNG, JPEG, GIF, or WebP."
        return raw, mime, None

    def parse_uploaded_audio(file_storage) -> Tuple[Optional[bytes], Optional[str], Optional[str], Optional[str]]:
        """Validate an uploaded audio file (WAV, MP3, OGG, FLAC, MIDI, MOD/XM/IT/S3M).
        Returns (data, mime, ext, error_message).
        """
        if not file_storage or not file_storage.filename:
            return None, None, None, None
        data = file_storage.read()
        if not data:
            return None, None, None, "Uploaded audio file is empty."
        if len(data) > 10 * 1024 * 1024:
            return None, None, None, "Audio file must be 10 MB or smaller."
        ext = Path(file_storage.filename).suffix.lower()
        if len(data) >= 12 and data[:4] == b"RIFF" and data[8:12] == b"WAVE":
            return data, "audio/wav", ".wav", None
        if data[:4] == b"OggS":
            return data, "audio/ogg", ".ogg", None
        if data[:4] == b"fLaC":
            return data, "audio/flac", ".flac", None
        if data[:3] == b"ID3" or (len(data) >= 2 and data[0] == 0xFF and (data[1] & 0xE0) == 0xE0):
            return data, "audio/mpeg", ".mp3", None
        if data[:4] == b"MThd":
            return data, "audio/midi", ".mid", None
        if ext in (".xm", ".it", ".mod", ".s3m"):
            return data, "application/octet-stream", ext, None
        return None, None, None, "Audio must be a valid WAV, MP3, OGG, FLAC, MIDI, or tracker (MOD/XM/IT/S3M) file."

    def parse_uploaded_rbxl(file_storage) -> Tuple[Optional[str], Optional[str]]:
        """Validate an uploaded Ventus XML place/asset file. Returns (xml_text, error_message)."""
        if not file_storage or not file_storage.filename:
            return None, None
        raw = file_storage.read()
        if not raw:
            return None, "Uploaded file is empty."
        try:
            text = raw.decode("utf-8-sig")
        except UnicodeDecodeError:
            try:
                text = raw.decode("latin-1")
            except Exception:
                return None, "Could not decode uploaded file. Please upload a Ventus Studio XML file."
        if "<roblox" not in text[:1024].lower():
            return None, "Invalid file format: expected a valid Ventus XML file."
        return text, None

    def get_effective_body_colors(user: Optional[Dict[str, Any]]) -> Tuple[int, int, int, int, int, int]:
        if not user:
            return (24, 23, 24, 24, 119, 119)
        return (
            int(user["head_color"]),
            int(user["torso_color"]),
            int(user["left_arm_color"]),
            int(user["right_arm_color"]),
            int(user["left_leg_color"]),
            int(user["right_leg_color"]),
        )

    def get_catalog_item_rbxm(
        item: Dict[str, Any], base_url: str, local_assets: bool = False
    ) -> Optional[str]:
        item_id = int(item["id"])
        itype = item["item_type"]
        base = base_url.rstrip("/")

        tex_url = ""
        if item.get("texture_blob"):
            if local_assets:
                PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
                ext = "png" if (item.get("texture_mime") or "").endswith("png") else "jpg"
                tpath = (PortalConfig.PLACES_DIR / f"cat_tex_{item_id}.{ext}").resolve()
                tpath.write_bytes(item["texture_blob"])
                tex_url = f"file://{tpath.as_posix()}"
            else:
                tex_url = f"{base}/Asset/?id={CATALOG_TEXTURE_ID_OFFSET + item_id}"

        mesh_url = ""
        if item.get("mesh_blob"):
            if local_assets:
                PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
                mpath = (PortalConfig.PLACES_DIR / f"cat_mesh_{item_id}.mesh").resolve()
                mpath.write_bytes(_ensure_v1_mesh(item["mesh_blob"]) or item["mesh_blob"])
                mesh_url = f"file://{mpath.as_posix()}"
            else:
                mesh_url = f"{base}/Asset/?id={CATALOG_MESH_ID_OFFSET + item_id}"

        if itype == "tshirt":
            if not tex_url:
                return None
            return generate_shirt_graphic_xml(tex_url, item["name"])
        if itype == "shirt":
            return generate_shirt_xml(
                torso_color=item["primary_color"],
                left_sleeve_color=item["secondary_color"],
                right_sleeve_color=item["tertiary_color"],
                graphic_url="",
                name=item["name"],
                shirt_template_url=tex_url,
            )
        if itype == "pants":
            if not tex_url:
                return None
            return generate_pants_xml(tex_url, item["name"])
        if itype == "emote":
            if item.get("rbxm_content"):
                return item["rbxm_content"]
            src_mid = item.get("source_model_id")
            if src_mid:
                m = get_model(int(src_mid))
                if m and m.get("rbxm_content"):
                    return m["rbxm_content"]
            return None
        if itype in ("hat", "accessory", "animation"):
            def _num(key: str, default: float) -> float:
                try:
                    val = item.get(key)
                    return float(val) if val is not None else default
                except (TypeError, ValueError):
                    return default

            ax = _num("attach_x", 0.0)
            ay = _num("attach_y", 0.0)
            az = _num("attach_z", 0.0)
            rx = _num("attach_rx", 0.0)
            ry = _num("attach_ry", 0.0)
            rz = _num("attach_rz", 0.0)
            sx = _num("attach_sx", 1.0)
            sy = _num("attach_sy", 1.0)
            sz = _num("attach_sz", 1.0)
            if item.get("rbxm_content"):
                if itype in ("hat", "accessory"):
                    return apply_hat_transform_xml(
                        item["rbxm_content"], ax, ay, az, rx, ry, rz, sx, sy, sz
                    )
                return item["rbxm_content"]
            return generate_hat_xml(
                name=item["name"],
                brick_color=item["primary_color"],
                mesh_url=mesh_url,
                texture_url=tex_url,
                attach_x=ax,
                attach_y=ay,
                attach_z=az,
                attachment_part=(item.get("attachment_part") or "Head") if itype == "accessory" else "Head",
                attach_rx=rx,
                attach_ry=ry,
                attach_rz=rz,
                scale_x=sx,
                scale_y=sy,
                scale_z=sz,
            )
        if itype == "face":
            if not tex_url:
                return None
            return generate_face_decal_xml(tex_url, "face")
        return None

    def _build_meta_token(equipped: list) -> str:
        kvs = []
        has_tshirt = False
        for eq in equipped:
            itype = eq["item_type"]
            if itype == "tshirt":
                has_tshirt = True
            elif itype in ("shirt", "pants", "face") and eq.get("texture_blob"):
                kvs.append(f"{itype}={int(eq['id'])}")
        kvs.append("tshirt=1" if has_tshirt else "tshirt=0")
        return "@meta:" + ",".join(kvs)

    def build_avatar_thumb_extra_lua(
        user: Optional[Dict[str, Any]], base_url: str, local_assets: bool = False
    ) -> str:
        """Build 2007 Lua snippet applying real 585x559 Shirt/Pants decals, Face & T-Shirt removal."""
        equipped = get_user_equipped_items(int(user["id"])) if user else []
        has_tshirt = any(eq["item_type"] == "tshirt" for eq in equipped)
        lines = ["local _ch = player.Character", "if _ch then"]
        base = base_url.rstrip("/")

        # Apply Pants first, then Shirt, then Face, then keep T-Shirt on top
        for wanted_type in ("pants", "shirt"):
            for eq in equipped:
                if eq["item_type"] != wanted_type or not eq.get("texture_blob"):
                    continue
                iid = int(eq["id"])
                if local_assets:
                    faces = materialize_clothing_faces(iid, wanted_type, eq["texture_blob"], PortalConfig.PLACES_DIR)
                    for part_name, face_name, fpath in faces:
                        fid = FACE_TO_NORMAL_ID[face_name]
                        furl = f"file://{fpath.as_posix()}"
                        lines.append(
                            f'local _p = _ch:findFirstChild("{part_name}") '
                            f'if _p then local _d = Instance.new("Decal") '
                            f'_d.Name = "{wanted_type.title()}_{face_name}" '
                            f'_d.Face = {fid} _d.Texture = "{furl}" _d.Parent = _p end'
                        )
                else:
                    from clothing_slicer import PARTS_BY_ITEM_TYPE
                    for part_name in PARTS_BY_ITEM_TYPE[wanted_type]:
                        pslug = urllib.parse.quote(part_name, safe="")
                        for face_name, fid in FACE_TO_NORMAL_ID.items():
                            furl = f"{base}/Asset/ClothingFace.ashx?itemId={iid}&part={pslug}&face={face_name}"
                            lines.append(
                                f'local _p = _ch:findFirstChild("{part_name}") '
                                f'if _p then local _d = Instance.new("Decal") '
                                f'_d.Name = "{wanted_type.title()}_{face_name}" '
                                f'_d.Face = {fid} _d.Texture = "{furl}" _d.Parent = _p end'
                            )

        for eq in equipped:
            if eq["item_type"] == "face" and eq.get("texture_blob"):
                iid = int(eq["id"])
                if local_assets:
                    PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
                    ext = "png" if (eq.get("texture_mime") or "").endswith("png") else "jpg"
                    fpath = (PortalConfig.PLACES_DIR / f"cat_tex_{iid}.{ext}").resolve()
                    fpath.write_bytes(eq["texture_blob"])
                    furl = f"file://{fpath.as_posix()}"
                else:
                    furl = f"{base}/Asset/?id={CATALOG_TEXTURE_ID_OFFSET + iid}"
                lines.append(
                    'local _hd = _ch:findFirstChild("Head") '
                    'if _hd then local _fc = _hd:findFirstChild("face") '
                    f'if _fc then _fc.Texture = "{furl}" '
                    'else local _d = Instance.new("Decal") _d.Name = "face" _d.Face = 5 '
                    f'_d.Texture = "{furl}" _d.Parent = _hd end end'
                )

        # Keep T-Shirt decal on top when equipped; otherwise remove default ROBLOX logo decal
        if has_tshirt:
            lines.append(
                'local _ts = _ch:findFirstChild("Torso") '
                'if _ts then local _r = _ts:findFirstChild("roblox") '
                'if _r and _r.Texture ~= "" then _r.Parent = nil _r.Parent = _ts end end'
            )
        else:
            lines.append(
                'local _ts = _ch:findFirstChild("Torso") '
                'if _ts then local _r = _ts:findFirstChild("roblox") '
                'if _r then _r.Texture = "" _r:remove() end end'
            )
        lines.append(
            'local _hd2 = _ch:findFirstChild("Head") '
            'if _hd2 then '
            'for _, _acc in ipairs(_ch:getChildren()) do '
            'if _acc.className == "Hat" or _acc.className == "Accoutrement" then '
            'local _ap = _acc:findFirstChild("AttachmentPart") '
            'local _h = _acc:findFirstChild("Handle") '
            'if _ap and _ap.Value ~= "" and _ap.Value ~= "Head" and _h then '
            'local _tgt = _ch:findFirstChild(_ap.Value) '
            'if _tgt then '
            'for _, _w in ipairs(_hd2:getChildren()) do '
            'if _w.className == "Weld" and _w.Part1 == _h then '
            '_w.Part0 = _tgt _w.C0 = CFrame.new(0, 0, 0) _w.Parent = _tgt break '
            'end end end end end end end'
        )
        lines.append("end")
        return "\n".join(lines)

    def _build_emote_payloads(user: Optional[Dict[str, Any]]) -> Tuple[str, str]:
        """Return (menu_str, owned_map_str) for Ventus Emotes.

        menu_str      : '1|wave|Wave Hello;2|dance|Classic Dance' (equipped slots 1..8)
        owned_map_str : 'wave:200021,dance:200022' (all owned emotes for /e matching)
        """
        if not user:
            return "", ""
        owned = get_user_owned_emotes(int(user["id"]))
        menu_parts = []
        owned_parts = []
        for em in owned:
            cmd = normalize_emote_command(em.get("emote_command") or "", em.get("name") or "")
            asset_id = CATALOG_ASSET_ID_OFFSET + int(em["id"])
            owned_parts.append(f"{cmd}:{asset_id}")
            slot = em.get("slot") or ""
            if slot.startswith("emote") and slot[5:].isdigit():
                snum = int(slot[5:])
                safe_name = (em.get("name") or cmd).replace(";", " ").replace("|", " ").strip()[:32]
                menu_parts.append((snum, f"{snum}|{cmd}|{safe_name}"))
        menu_parts.sort(key=lambda x: x[0])
        return ";".join(p for _, p in menu_parts), ",".join(owned_parts)

    def materialize_all_emotes() -> str:
        """Write all emote XML files to PLACES_DIR so local RBXGS loads them via file://."""
        from database import db_session
        PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
        pub_base = get_portal_base_url()
        with db_session() as conn:
            rows = conn.execute("SELECT id FROM catalog_items WHERE item_type = 'emote'").fetchall()
        for r in rows:
            full = get_catalog_item(int(r["id"]))
            if not full:
                continue
            xml = get_catalog_item_rbxm(full, pub_base, local_assets=False)
            if xml:
                epath = (PortalConfig.PLACES_DIR / f"emote_{CATALOG_ASSET_ID_OFFSET + int(full['id'])}.rbxm").resolve()
                epath.write_text(xml, encoding="utf-8")
        return f"file://{PortalConfig.PLACES_DIR.resolve().as_posix()}/"

    def build_full_character_appearance(
        user: Optional[Dict[str, Any]], base_url: str, user_id: Optional[int] = None
    ) -> str:
        uid = int(user_id) if user_id is not None else (int(user["id"]) if user else 0)
        base = base_url.rstrip("/")
        parts = [f"{base}/Asset/BodyColors.ashx?userId={uid}"]
        if user:
            equipped = get_user_equipped_items(uid)
            for eq in equipped:
                if eq["item_type"] in ("tshirt", "hat", "accessory"):
                    parts.append(f"{base}/Asset/?id={CATALOG_ASSET_ID_OFFSET + int(eq['id'])}")
            meta_tok = _build_meta_token(equipped)
            if meta_tok:
                parts.append(meta_tok)
        return ";".join(parts)

    def materialize_avatar_appearance(
        user: Optional[Dict[str, Any]], base_url: Optional[str] = None, for_thumb: bool = False
    ) -> str:
        """Write BodyColors + equipped item RBXMs to disk for local WebService."""
        PortalConfig.PLACES_DIR.mkdir(parents=True, exist_ok=True)
        uid = int(user["id"]) if user else 0
        pub_base = (base_url or get_portal_base_url()).rstrip("/")
        hc, tc, lac, rac, llc, rlc = get_effective_body_colors(user)
        bc_path = (PortalConfig.PLACES_DIR / f"bodycolors_{uid}.rbxm").resolve()
        bc_path.write_text(
            generate_body_colors_xml(hc, tc, lac, rac, llc, rlc),
            encoding="utf-8",
        )
        parts = [f"file://{bc_path.as_posix()}"]

        equipped = get_user_equipped_items(uid) if user else []
        for eq in equipped:
            itype = eq["item_type"]
            if itype not in ("tshirt", "hat", "accessory"):
                continue
            rbxm = get_catalog_item_rbxm(eq, pub_base, local_assets=for_thumb)
            if rbxm:
                suffix = "_thumb" if for_thumb else ""
                cpath = (PortalConfig.PLACES_DIR / f"catalog_{int(eq['id'])}{suffix}.rbxm").resolve()
                cpath.write_text(rbxm, encoding="utf-8")
                parts.append(f"file://{cpath.as_posix()}")

        if not for_thumb:
            meta_tok = _build_meta_token(equipped)
            if meta_tok:
                parts.append(meta_tok)

        return ";".join(parts)

    def get_bridge() -> WebServiceBridge:
        return WebServiceBridge(PortalConfig.WEBSERVICE_URL)

    def get_portal_base_url() -> str:
        if PortalConfig.PUBLIC_BASE_URL:
            return PortalConfig.PUBLIC_BASE_URL.rstrip("/")
        if request and request.host_url:
            url = request.host_url.rstrip("/")
            cf_visitor = request.headers.get("CF-Visitor", "")
            xf_proto = request.headers.get("X-Forwarded-Proto", "").split(",")[0].strip().lower()
            if url.startswith("http://") and ('"https"' in cf_visitor or xf_proto == "https"):
                url = "https://" + url[len("http://"):]
            return url
        return PortalConfig.get_base_url()

    @app.template_filter("fmtdate")
    def fmtdate(ts: int) -> str:
        try:
            return datetime.datetime.fromtimestamp(int(ts)).strftime("%m/%d/%Y")
        except Exception:
            return "01/01/2007"

    @app.template_filter("fmtdatetime")
    def fmtdatetime(ts: int) -> str:
        try:
            return datetime.datetime.fromtimestamp(int(ts), tz=datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC")
        except Exception:
            return ""

    @app.template_filter("brickhex")
    def brickhex(cid: int) -> str:
        return get_brick_color_hex(cid)

    CSRF_COOKIE_NAME = "ventus_csrf"
    CSRF_EXEMPT_ENDPOINTS = {
        "login_negotiate",
        "machine_configuration",
        "error_dmp",
        "abuse_report",
        "studio_data_upload",
        "api_assets_upload",
    }
    _rate_lock = threading.Lock()
    _rate_buckets: Dict[Tuple[str, str], deque] = {}

    def is_https_request() -> bool:
        if request.is_secure:
            return True
        cf_visitor = request.headers.get("CF-Visitor", "")
        xf_proto = request.headers.get("X-Forwarded-Proto", "").split(",")[0].strip().lower()
        return ('"https"' in cf_visitor) or (xf_proto == "https")

    def safe_next_url(target: Optional[str], fallback: str) -> str:
        raw = (target or "").strip()
        if not raw or not raw.startswith("/") or raw.startswith("//") or "\\" in raw:
            return fallback
        parsed = urllib.parse.urlsplit(raw)
        if parsed.scheme or parsed.netloc:
            return fallback
        return raw

    def check_rate_limit(bucket: str, max_hits: int, window_seconds: int) -> bool:
        if not PortalConfig.RATE_LIMIT_ENABLED:
            return True
        ip = request.remote_addr or "unknown"
        now = time.monotonic()
        key = (bucket, ip)
        with _rate_lock:
            q = _rate_buckets.get(key)
            if q is None:
                q = deque()
                _rate_buckets[key] = q
            cutoff = now - window_seconds
            while q and q[0] < cutoff:
                q.popleft()
            if len(q) >= max_hits:
                return False
            q.append(now)
            return True

    @app.before_request
    def load_current_user() -> None:
        csrf_cookie = request.cookies.get(CSRF_COOKIE_NAME) or ""
        if len(csrf_cookie) < 32:
            csrf_cookie = secrets.token_hex(32)
            g.csrf_cookie_needs_set = True
        else:
            g.csrf_cookie_needs_set = False
        g.csrf_token = csrf_cookie

        if request.method in ("POST", "PUT", "DELETE", "PATCH"):
            if request.endpoint not in CSRF_EXEMPT_ENDPOINTS:
                submitted = (
                    request.form.get("csrf_token")
                    or request.headers.get("X-CSRF-Token")
                    or ""
                )
                if not submitted or not hmac.compare_digest(submitted, g.csrf_token):
                    abort(403, description="Invalid or missing CSRF token.")

        token = request.cookies.get(PortalConfig.SESSION_COOKIE_NAME)
        user = get_user_by_session(token)
        if user and get_active_ban(user):
            delete_session(token)
            user = None
        if user:
            touch_user_last_seen(user["id"])
        g.user = user
        g.lang = detect_language(
            request.cookies.get("ventus_lang", ""),
            request.headers.get("Accept-Language", ""),
        )

    @app.after_request
    def apply_security_headers(resp: Response) -> Response:
        if g.get("csrf_cookie_needs_set"):
            resp.set_cookie(
                CSRF_COOKIE_NAME,
                g.csrf_token,
                max_age=PortalConfig.SESSION_TTL_SECONDS,
                path="/",
                httponly=True,
                samesite="Lax",
                secure=is_https_request(),
            )
        if request.path.startswith("/thumbs/"):
            resp.headers["Cache-Control"] = THUMB_NO_CACHE_HEADERS["Cache-Control"]
            resp.headers["Pragma"] = THUMB_NO_CACHE_HEADERS["Pragma"]
            resp.headers["Expires"] = THUMB_NO_CACHE_HEADERS["Expires"]
        resp.headers.setdefault("X-Content-Type-Options", "nosniff")
        resp.headers.setdefault("X-Frame-Options", "SAMEORIGIN")
        resp.headers.setdefault("Referrer-Policy", "strict-origin-when-cross-origin")
        resp.headers.setdefault("Permissions-Policy", "geolocation=(), microphone=(), camera=()")
        if is_https_request():
            resp.headers.setdefault("Strict-Transport-Security", "max-age=31536000; includeSubDomains")
        return resp

    def is_user_online(u: Optional[Dict[str, Any]]) -> bool:
        return get_user_presence(u)["status"] != "offline"

    def render_markdown_html(text: str) -> Markup:
        """Render a safe subset of Markdown (headings, bold, italic, code, bullet lists, paragraphs)."""
        def _fmt_inline(raw: str) -> str:
            esc = str(escape(raw))
            codes: List[str] = []

            def _save_code(m: re.Match) -> str:
                codes.append(f'<code style="background:#F0F4F8;padding:1px 4px;border:1px solid #D5DEE8;">{m.group(1)}</code>')
                return f"\x00CODE{len(codes) - 1}\x00"

            esc = re.sub(r"`([^`]+)`", _save_code, esc)
            esc = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", esc)
            esc = re.sub(r"(?<!\*)\*([^*]+?)\*(?!\*)", r"<em>\1</em>", esc)
            for idx, snippet in enumerate(codes):
                esc = esc.replace(f"\x00CODE{idx}\x00", snippet)
            return esc

        lines = text.replace("\r\n", "\n").split("\n")
        out: List[str] = []
        para: List[str] = []
        in_list = False

        def _flush_para() -> None:
            if para:
                out.append(f'<p style="margin: 0 0 8px 0;">{"<br />".join(para)}</p>')
                para.clear()

        def _close_list() -> None:
            nonlocal in_list
            if in_list:
                out.append("</ul>")
                in_list = False

        for line in lines:
            stripped = line.strip()
            if not stripped:
                _flush_para()
                _close_list()
                continue

            m_bullet = re.match(r"^\s*[-*]\s+(.+)$", line)
            if m_bullet:
                _flush_para()
                if not in_list:
                    out.append('<ul style="margin: 4px 0 10px 20px; padding: 0;">')
                    in_list = True
                out.append(f'<li style="margin-bottom: 4px;">{_fmt_inline(m_bullet.group(1))}</li>')
                continue

            _close_list()
            m_head = re.match(r"^(#{1,3})\s+(.+)$", stripped)
            if m_head:
                _flush_para()
                lvl = len(m_head.group(1))
                tag = f"h{min(lvl + 1, 4)}"
                out.append(f'<{tag} style="margin: 6px 0 6px 0;">{_fmt_inline(m_head.group(2))}</{tag}>')
                continue

            para.append(_fmt_inline(line))

        _flush_para()
        _close_list()
        if out and out[-1].startswith('<p style="margin: 0 0 8px 0;">'):
            out[-1] = out[-1].replace('<p style="margin: 0 0 8px 0;">', '<p style="margin: 0;">', 1)
        return Markup("".join(out))

    @app.template_filter("markdown")
    def markdown_jinja(text: Any) -> Markup:
        return render_markdown_html("" if text is None else str(text))

    @app.template_filter("chatfilter")
    def chatfilter_jinja(text: Any) -> str:
        s = "" if text is None else str(text)
        u = g.get("user")
        mode = (u.get("chat_mode") if u else "safe") or "safe"
        if mode == "none":
            return s
        return censor_profanity(s)

    @app.context_processor
    def inject_globals() -> Dict[str, Any]:
        u = g.get("user")
        unread_msgs = count_unread_messages(u["id"]) if u else 0
        pending_reqs = count_incoming_friend_requests(u["id"]) if u else 0
        chat_mode = (u.get("chat_mode") if u else "safe") or "safe"
        kst = datetime.timezone(datetime.timedelta(hours=9))
        now_kst = datetime.datetime.now(kst)
        is_christmas_season = (now_kst.month == 12 and 11 <= now_kst.day <= 25)
        site_logo = "logo_christmas.png" if is_christmas_season else "logo.png"
        return {
            "current_user": u,
            "chat_mode": chat_mode,
            "site_logo": site_logo,
            "base_url": get_portal_base_url(),
            "webservice_url": PortalConfig.WEBSERVICE_URL,
            "game_server_host": PortalConfig.GAME_SERVER_HOST,
            "unread_messages": unread_msgs,
            "pending_friend_requests": pending_reqs,
            "is_user_online": is_user_online,
            "get_user_presence": get_user_presence,
            "CATALOG_ASSET_ID_OFFSET": CATALOG_ASSET_ID_OFFSET,
            "MODEL_ASSET_ID_OFFSET": MODEL_ASSET_ID_OFFSET,
            "AUDIO_ASSET_ID_OFFSET": AUDIO_ASSET_ID_OFFSET,
            "csrf_token": g.get("csrf_token", ""),
            "lang": g.get("lang", "en"),
            "supported_languages": SUPPORTED_LANGUAGES,
            "t": lambda key: translate(key, g.get("lang", "en")),
        }

    # =========================================================================
    # Helper: Game Server Job Lifecycle
    # =========================================================================

    def make_presence_sig(job_id: str, place_id: int) -> str:
        msg = f"{job_id}:{int(place_id)}".encode("utf-8")
        return hmac.new(PortalConfig.SECRET_KEY.encode("utf-8"), msg, hashlib.sha256).hexdigest()[:24]

    def ensure_server_for_place(place: Dict[str, Any]) -> Tuple[str, int, bool, Optional[str]]:
        """Reuse an active WebService game server job or spin up a new one."""
        bridge = get_bridge()
        base_url = get_portal_base_url()
        existing = get_active_job_for_place(place["id"])

        if existing:
            try:
                running_jobs = bridge.list_jobs()
                if existing["job_id"] in running_jobs:
                    bridge.touch_job(existing["job_id"], timeout=PortalConfig.JOB_LEASE_SECONDS)
                    touch_active_job_record(existing["job_id"])
                    return existing["job_id"], int(existing["port"]), True, None
                else:
                    clear_job_presence(existing["job_id"])
                    remove_active_job(existing["job_id"])
            except WebServiceError as exc:
                return existing["job_id"], int(existing["port"]), False, str(exc)

        port = allocate_game_port()
        job_id = f"place-{place['id']}-{secrets.token_hex(4)}"
        place_load_url = (
            materialize_place_file(place) if PortalConfig.USE_LOCAL_WEBSERVICE_FILES else None
        )
        local_emote_dir = materialize_all_emotes() if PortalConfig.USE_LOCAL_WEBSERVICE_FILES else ""
        sig = make_presence_sig(job_id, int(place["id"]))
        local_portal = f"http://127.0.0.1:{PortalConfig.PORT}"
        presence_url_prefix = (
            f"{local_portal}/Game/Presence.ashx?jobId={urllib.parse.quote(job_id, safe='')}"
            f"&placeId={int(place['id'])}&sig={sig}"
        )
        try:
            bridge.start_game_server(
                job_id=job_id,
                place_id=place["id"],
                port=port,
                portal_base_url=base_url,
                max_players=int(place["max_players"]),
                lease_seconds=PortalConfig.JOB_LEASE_SECONDS,
                place_load_url=place_load_url,
                presence_url_prefix=presence_url_prefix,
                allow_drop_accessories=bool(place.get("allow_drop_accessories", 1)),
                local_emote_dir=local_emote_dir,
            )
            save_active_job(job_id, place["id"], PortalConfig.GAME_SERVER_HOST, port)
            return job_id, port, True, None
        except WebServiceError as exc:
            return job_id, port, False, str(exc)

    def build_launch_uri(ticket: str, launcher_url: str) -> str:
        enc_ticket = urllib.parse.quote(ticket, safe="")
        enc_url = urllib.parse.quote(launcher_url, safe="")
        return f"ventus-player:1+launchmode:play+gameinfo:{enc_ticket}+placelauncherurl:{enc_url}"

    # =========================================================================
    # Authentic 2007 Web Pages
    # =========================================================================

    @app.route("/")
    def index():
        places = list_places()
        bridge = get_bridge()
        ws_status = None
        try:
            ws_status = bridge.get_status()
        except WebServiceError:
            ws_status = None
        friend_activity = list_friend_activity(g.user["id"], limit=6) if g.user else []
        my_friends = list_friends(g.user["id"]) if g.user else []
        my_places = get_places_by_creator(g.user["id"]) if g.user else []
        news_posts = list_news_posts(limit=3)
        return render_template(
            "index.html",
            places=places[:6],
            ws_status=ws_status,
            friend_activity=friend_activity,
            friends_count=len(my_friends),
            my_friends=my_friends,
            my_places=my_places,
            news_posts=news_posts,
        )

    @app.route("/status", methods=["POST"])
    def update_status_action():
        if not g.user:
            return redirect(url_for("login"))
        status_text = (request.form.get("status_text") or "").strip()
        update_user_status(g.user["id"], status_text)
        next_url = safe_next_url(request.form.get("next"), url_for("index"))
        return redirect(next_url)

    @app.route("/games")
    @app.route("/Games.aspx")
    def games_catalog():
        q = (request.args.get("q") or "").strip()
        sort = (request.args.get("sort") or "popular").strip().lower()
        if sort not in ("popular", "newest", "favorites"):
            sort = "popular"
        places = search_places(query=q, sort=sort)
        active_map = {}
        for p in places:
            job = get_active_job_for_place(p["id"])
            if job:
                active_map[p["id"]] = job
        return render_template("games.html", places=places, active_map=active_map, q=q, sort=sort)

    @app.route("/place/<int:place_id>")
    def place_detail(place_id: int):
        place = get_place(place_id)
        if not place:
            abort(404)
        active_job = get_active_job_for_place(place_id)
        ws_online = get_bridge().is_online()
        fav_count = count_place_favorites(place_id)
        is_fav = is_place_favorited(g.user["id"], place_id) if g.user else False
        comments = list_comments("place", place_id)
        return render_template(
            "place.html",
            place=place,
            active_job=active_job,
            ws_online=ws_online,
            fav_count=fav_count,
            is_fav=is_fav,
            comments=comments,
        )

    @app.route("/place/<int:place_id>/favorite", methods=["POST"])
    def toggle_place_favorite_action(place_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("place_detail", place_id=place_id)))
        place = get_place(place_id)
        if not place:
            abort(404)
        toggle_place_favorite(g.user["id"], place_id)
        return redirect(url_for("place_detail", place_id=place_id))

    @app.route("/place/<int:place_id>/comment", methods=["POST"])
    def add_place_comment_action(place_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("place_detail", place_id=place_id)))
        place = get_place(place_id)
        if not place:
            abort(404)
        if not check_rate_limit("comment", 30, 300):
            abort(429)
        body = (request.form.get("body") or "").strip()
        if body:
            add_comment("place", place_id, g.user["id"], body)
        return redirect(url_for("place_detail", place_id=place_id))

    @app.route("/create", methods=["GET", "POST"])
    def create_place_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("create_place_page")))
        error = None
        if request.method == "POST":
            name = (request.form.get("name") or "").strip()
            description = (request.form.get("description") or "").strip()
            max_players_raw = (request.form.get("max_players") or "12").strip()
            max_players = int(max_players_raw) if max_players_raw.isdigit() else 12
            allow_drop_accessories = request.form.get("allow_drop_accessories") == "1"

            rbxl_xml, upload_err = parse_uploaded_rbxl(request.files.get("rbxl_file"))
            thumb_bytes, thumb_mime, thumb_err = parse_uploaded_thumbnail(request.files.get("thumbnail"))
            if not name or len(name) < 2:
                error = "Place title must be at least 2 characters."
            elif upload_err:
                error = upload_err
            elif thumb_err:
                error = thumb_err
            else:
                place = create_place(
                    name=name,
                    description=description,
                    creator_id=g.user["id"],
                    max_players=max_players,
                    rbxl_content=rbxl_xml,
                    thumbnail_data=thumb_bytes,
                    thumbnail_mime=thumb_mime,
                    allow_drop_accessories=allow_drop_accessories,
                )
                return redirect(url_for("place_detail", place_id=place["id"]))
        return render_template("create_place.html", error=error, place=None)

    @app.route("/place/<int:place_id>/edit", methods=["GET", "POST"])
    def edit_place_page(place_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("edit_place_page", place_id=place_id)))
        place = get_place(place_id)
        if not place:
            abort(404)
        if place["creator_id"] != g.user["id"]:
            abort(403)

        error = None
        if request.method == "POST":
            name = (request.form.get("name") or "").strip()
            description = (request.form.get("description") or "").strip()
            max_players_raw = (request.form.get("max_players") or str(place["max_players"])).strip()
            max_players = int(max_players_raw) if max_players_raw.isdigit() else int(place["max_players"])
            allow_drop_accessories = request.form.get("allow_drop_accessories") == "1"
            drop_changed = bool(place.get("allow_drop_accessories", 1)) != allow_drop_accessories

            rbxl_xml, upload_err = parse_uploaded_rbxl(request.files.get("rbxl_file"))
            thumb_bytes, thumb_mime, thumb_err = parse_uploaded_thumbnail(request.files.get("thumbnail"))
            if not name or len(name) < 2:
                error = "Place title must be at least 2 characters."
            elif upload_err:
                error = upload_err
            elif thumb_err:
                error = thumb_err
            else:
                update_place(
                    place_id=place_id,
                    name=name,
                    description=description,
                    max_players=max_players,
                    rbxl_content=rbxl_xml,
                    thumbnail_data=thumb_bytes,
                    thumbnail_mime=thumb_mime,
                    allow_drop_accessories=allow_drop_accessories,
                )
                if rbxl_xml is not None or thumb_bytes is not None:
                    WebServiceBridge.invalidate_place_cache(place_id)
                if rbxl_xml is not None or drop_changed:
                    existing = get_active_job_for_place(place_id)
                    if existing:
                        try:
                            get_bridge().close_job(existing["job_id"])
                        except WebServiceError:
                            pass
                        remove_active_job(existing["job_id"])
                return redirect(url_for("place_detail", place_id=place_id))
        return render_template("create_place.html", error=error, place=place)

    @app.route("/place/<int:place_id>/delete", methods=["POST"])
    def delete_place_action(place_id: int):
        if not g.user:
            return redirect(url_for("login"))
        place = get_place(place_id)
        if not place:
            abort(404)
        if place["creator_id"] != g.user["id"]:
            abort(403)

        existing = get_active_job_for_place(place_id)
        if existing:
            try:
                get_bridge().close_job(existing["job_id"])
            except WebServiceError:
                pass
            remove_active_job(existing["job_id"])

        WebServiceBridge.invalidate_place_cache(place_id)
        rbxl_path = PortalConfig.PLACES_DIR / f"place_{int(place_id)}.rbxl"
        if rbxl_path.exists():
            try:
                rbxl_path.unlink()
            except OSError:
                pass
        delete_place(place_id)
        return redirect(url_for("games_catalog"))

    @app.route("/Item.aspx")
    def item_aspx_redirect():
        pid = request.args.get("ID") or request.args.get("id")
        if pid and pid.isdigit():
            return redirect(url_for("place_detail", place_id=int(pid)))
        return redirect(url_for("games_catalog"))

    @app.route("/login", methods=["GET", "POST"])
    @app.route("/Login/Default.aspx", methods=["GET", "POST"])
    def login():
        error = None
        if request.method == "POST":
            username = (request.form.get("username") or "").strip()
            password = request.form.get("password") or ""
            if not check_rate_limit("login", 20, 300):
                return render_template("login.html", error="Too many login attempts. Please wait a few minutes."), 429
            user = authenticate_user(username, password)
            if not user:
                error = "Invalid username or password."
            else:
                active_ban = get_active_ban(user)
                if active_ban:
                    return render_template("banned.html", ban=active_ban, banned_user=user), 403
                token = create_session(user["id"])
                resp = make_response(redirect(safe_next_url(request.args.get("next"), url_for("index"))))
                resp.set_cookie(
                    PortalConfig.SESSION_COOKIE_NAME,
                    token,
                    max_age=PortalConfig.SESSION_TTL_SECONDS,
                    path="/",
                    httponly=True,
                    samesite="Lax",
                    secure=is_https_request(),
                )
                return resp
        return render_template("login.html", error=error)

    @app.route("/register", methods=["GET", "POST"])
    @app.route("/Login/New.aspx", methods=["GET", "POST"])
    def register():
        error = None
        if request.method == "POST":
            if not check_rate_limit("register", 10, 600):
                return render_template("register.html", error="Too many registration attempts. Please try again later."), 429
            username = (request.form.get("username") or "").strip()
            password = request.form.get("password") or ""
            confirm = request.form.get("confirm") or ""
            if not USERNAME_RE.match(username):
                error = "Username must be 3-20 characters (letters, numbers, underscore)."
            elif len(password) < 8:
                error = "Password must be at least 8 characters."
            elif password != confirm:
                error = "Passwords do not match."
            else:
                user = create_user(username, password, blurb="Hi! I just joined Ventus.")
                if not user:
                    error = "That username is already taken."
                else:
                    token = create_session(user["id"])
                    resp = make_response(redirect(url_for("character_page")))
                    resp.set_cookie(
                        PortalConfig.SESSION_COOKIE_NAME,
                        token,
                        max_age=PortalConfig.SESSION_TTL_SECONDS,
                        path="/",
                        httponly=True,
                        samesite="Lax",
                        secure=is_https_request(),
                    )
                    return resp
        return render_template("register.html", error=error)

    @app.route("/logout", methods=["POST"])
    def logout():
        if g.user:
            clear_user_presence(g.user["id"])
        token = request.cookies.get(PortalConfig.SESSION_COOKIE_NAME)
        delete_session(token)
        resp = make_response(redirect(url_for("index")))
        resp.delete_cookie(PortalConfig.SESSION_COOKIE_NAME, path="/")
        return resp

    @app.route("/character", methods=["GET", "POST"])
    @app.route("/My/Character.aspx", methods=["GET", "POST"])
    def character_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("character_page")))

        saved = False
        if request.method == "POST":
            def pick_color(field: str, fallback: int) -> int:
                raw = request.form.get(field, "")
                try:
                    val = int(raw)
                    return val if is_valid_brick_color(val) else fallback
                except ValueError:
                    return fallback

            hc = pick_color("head_color", g.user["head_color"])
            tc = pick_color("torso_color", g.user["torso_color"])
            lac = pick_color("left_arm_color", g.user["left_arm_color"])
            rac = pick_color("right_arm_color", g.user["right_arm_color"])
            llc = pick_color("left_leg_color", g.user["left_leg_color"])
            rlc = pick_color("right_leg_color", g.user["right_leg_color"])

            tshirt_raw = (request.form.get("tshirt_id") or "").strip()
            tshirt_id: Optional[int] = None
            if tshirt_raw.isdigit() and int(tshirt_raw) in TSHIRT_BY_ID:
                tshirt_id = int(tshirt_raw)

            update_user_appearance(g.user["id"], hc, tc, lac, rac, llc, rlc, tshirt_id)
            WebServiceBridge.invalidate_avatar_cache(g.user["id"])
            g.user = get_user_by_id(g.user["id"])
            if PortalConfig.USE_LOCAL_WEBSERVICE_FILES and g.user:
                materialize_avatar_appearance(g.user)
            saved = True

        equipped_items = get_user_equipped_items(g.user["id"])
        equipped_ids = {int(e["id"]) for e in equipped_items}
        inventory_items = list_user_inventory(g.user["id"])

        return render_template(
            "character.html",
            colors=CLASSIC_BRICK_COLORS,
            saved=saved,
            equipped_items=equipped_items,
            equipped_ids=equipped_ids,
            inventory_items=inventory_items,
            type_labels=CATALOG_TYPE_LABELS,
            thumb_v=int(datetime.datetime.now().timestamp()),
        )

    @app.route("/api/character/toggle/<int:item_id>", methods=["POST"])
    def api_character_toggle(item_id: int):
        if not g.user:
            return jsonify({"ok": False, "error": "Login required"}), 401
        if not user_owns_item(g.user["id"], item_id):
            return jsonify({"ok": False, "error": "You must buy this item in the Catalog first."}), 403

        equipped_before = {int(e["id"]) for e in get_user_equipped_items(g.user["id"])}
        if item_id in equipped_before:
            unequip_catalog_item(g.user["id"], item_id)
            now_equipped = False
        else:
            ok, msg = equip_catalog_item(g.user["id"], item_id)
            if not ok:
                return jsonify({"ok": False, "error": msg}), 400
            now_equipped = True

        WebServiceBridge.invalidate_avatar_cache(g.user["id"])
        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
            materialize_avatar_appearance(g.user)

        eq_list = get_user_equipped_items(g.user["id"])
        return jsonify(
            {
                "ok": True,
                "equipped": now_equipped,
                "equipped_ids": [int(e["id"]) for e in eq_list],
                "equipped_items": [
                    {
                        "id": int(e["id"]),
                        "name": e["name"],
                        "item_type": e["item_type"],
                        "type_label": CATALOG_TYPE_LABELS.get(e["item_type"], e["item_type"]),
                        "thumb_url": url_for("thumb_catalog_item", item_id=e["id"], v=thumb_version(e)),
                        "item_url": url_for("catalog_item_page", item_id=e["id"]),
                    }
                    for e in eq_list
                ],
                "avatar_thumb_url": url_for("thumb_avatar", user_id=g.user["id"], refresh=1),
            }
        )

    @app.route("/api/character/colors", methods=["POST"])
    def api_character_colors():
        if not g.user:
            return jsonify({"ok": False, "error": "Login required"}), 401
        data = request.get_json(silent=True) or request.form

        def pick_color(field: str, fallback: int) -> int:
            raw = str(data.get(field, "")).strip()
            try:
                val = int(raw)
                return val if is_valid_brick_color(val) else fallback
            except ValueError:
                return fallback

        hc = pick_color("head_color", g.user["head_color"])
        tc = pick_color("torso_color", g.user["torso_color"])
        lac = pick_color("left_arm_color", g.user["left_arm_color"])
        rac = pick_color("right_arm_color", g.user["right_arm_color"])
        llc = pick_color("left_leg_color", g.user["left_leg_color"])
        rlc = pick_color("right_leg_color", g.user["right_leg_color"])

        update_user_appearance(g.user["id"], hc, tc, lac, rac, llc, rlc, None)
        WebServiceBridge.invalidate_avatar_cache(g.user["id"])
        g.user = get_user_by_id(g.user["id"])
        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES and g.user:
            materialize_avatar_appearance(g.user)
        return jsonify(
            {
                "ok": True,
                "avatar_thumb_url": url_for("thumb_avatar", user_id=g.user["id"], refresh=1),
            }
        )

    @app.route("/character/equip/<int:item_id>", methods=["POST"])
    def character_equip(item_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("character_page")))
        equip_catalog_item(g.user["id"], item_id)
        WebServiceBridge.invalidate_avatar_cache(g.user["id"])
        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
            materialize_avatar_appearance(g.user)
        next_url = safe_next_url(request.form.get("next"), url_for("character_page"))
        return redirect(next_url)

    @app.route("/character/unequip/<int:item_id>", methods=["POST"])
    def character_unequip(item_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("character_page")))
        unequip_catalog_item(g.user["id"], item_id)
        WebServiceBridge.invalidate_avatar_cache(g.user["id"])
        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
            materialize_avatar_appearance(g.user)
        next_url = safe_next_url(request.form.get("next"), url_for("character_page"))
        return redirect(next_url)

    # =========================================================================
    # Marketplace / Catalog (Public Sharing for Hats, T-Shirts, Shirts, Pants, Faces, Accessories)
    # =========================================================================

    @app.route("/catalog")
    @app.route("/marketplace")
    @app.route("/Catalog.aspx")
    def catalog_page():
        selected_type = (request.args.get("type") or "").strip().lower()
        search_query = (request.args.get("q") or "").strip()
        models = []
        animations = []
        items = []
        if selected_type == "model":
            models = [m for m in list_models() if (m.get("category") or "").lower() != "animations"]
            if search_query:
                ql = search_query.lower()
                models = [
                    m for m in models
                    if ql in m["name"].lower() or ql in m.get("creator_name", "").lower()
                ]
        elif selected_type == "animation":
            ql = search_query.lower()
            studio_anims = list_models(category="Animations")
            for m in studio_anims:
                if ql and ql not in m["name"].lower() and ql not in m.get("creator_name", "").lower():
                    continue
                animations.append(
                    {
                        "source": "model",
                        "id": int(m["id"]),
                        "asset_id": MODEL_ASSET_ID_OFFSET + int(m["id"]),
                        "name": m["name"],
                        "creator_id": m["creator_id"],
                        "creator_name": m["creator_name"],
                        "created_at": m["created_at"],
                        "thumb_url": url_for("static", filename="film.png"),
                        "detail_url": url_for("animation_detail_page", model_id=m["id"]),
                        "owners": None,
                    }
                )
            cat_anims = list_catalog_items(
                item_type="animation",
                query=search_query,
                include_private_for_user=g.user["id"] if g.user else None,
            )
            for item in cat_anims:
                animations.append(
                    {
                        "source": "catalog",
                        "id": int(item["id"]),
                        "asset_id": CATALOG_ASSET_ID_OFFSET + int(item["id"]),
                        "name": item["name"],
                        "creator_id": item["creator_id"],
                        "creator_name": item["creator_name"],
                        "created_at": item["created_at"],
                        "thumb_url": url_for("thumb_catalog_item", item_id=item["id"], v=thumb_version(item)),
                        "detail_url": url_for("catalog_item_page", item_id=item["id"]),
                        "owners": item.get("sales", 1),
                    }
                )
            animations.sort(key=lambda a: int(a.get("created_at") or 0), reverse=True)
        else:
            if selected_type not in CATALOG_ITEM_TYPES:
                selected_type = ""
            items = list_catalog_items(
                item_type=selected_type or None,
                query=search_query,
                include_private_for_user=g.user["id"] if g.user else None,
                exclude_types=DEV_ASSET_TYPES if not selected_type else None,
            )
        return render_template(
            "catalog.html",
            items=items,
            models=models,
            animations=animations,
            selected_type=selected_type,
            search_query=search_query,
            type_labels=CATALOG_TYPE_LABELS,
        )

    @app.route("/catalog/create", methods=["GET", "POST"])
    def catalog_create_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("catalog_create_page")))

        error = None
        item_type = (request.form.get("item_type") or request.args.get("type") or "tshirt").strip().lower()
        if item_type not in CATALOG_ITEM_TYPES:
            item_type = "tshirt"
        name = (request.form.get("name") or "").strip()
        description = (request.form.get("description") or "").strip()
        user_animations = list_models(creator_id=g.user["id"], category="Animations")

        if request.method == "POST":
            is_public = request.form.get("is_public") == "1"
            attachment_part = (request.form.get("attachment_part") or "Head").strip()
            transform = _parse_attachment_transform(request.form)
            emote_command = (request.form.get("emote_command") or "").strip()
            raw_source_anim = (request.form.get("source_animation_id") or "").strip()
            source_model_id: Optional[int] = None
            if raw_source_anim.isdigit():
                cand = get_model(int(raw_source_anim))
                if cand and int(cand["creator_id"]) == int(g.user["id"]) and (cand.get("category") or "").lower() == "animations":
                    source_model_id = int(cand["id"])
                else:
                    error = "Selected source animation was not found or is not owned by you."

            def _pick_color(field: str, default: int = 23) -> int:
                raw = (request.form.get(field) or "").strip()
                try:
                    val = int(raw)
                    return val if is_valid_brick_color(val) else default
                except ValueError:
                    return default

            c1 = _pick_color("primary_color", 23)
            c2 = _pick_color("secondary_color", 23)
            c3 = _pick_color("tertiary_color", 23)

            tex_bytes, tex_mime, tex_err = parse_uploaded_thumbnail(request.files.get("texture_file"))
            thumb_bytes, thumb_mime, thumb_err = parse_uploaded_thumbnail(request.files.get("thumbnail"))
            rbxm_xml, rbxm_err = parse_uploaded_rbxl(request.files.get("rbxm_file"))
            audio_bytes, audio_mime, audio_ext, audio_err = parse_uploaded_audio(request.files.get("audio_file"))

            mesh_bytes = None
            mesh_err = None
            mesh_storage = request.files.get("mesh_file")
            if mesh_storage and mesh_storage.filename:
                raw_mesh = mesh_storage.read()
                if len(raw_mesh) > 4 * 1024 * 1024:
                    error = "Mesh file must be 4 MB or smaller."
                else:
                    mesh_bytes, mesh_err = normalize_mesh_to_v1(raw_mesh)

            if not error and not name:
                error = "Item name is required."
            elif not error and tex_err:
                error = tex_err
            elif not error and thumb_err:
                error = thumb_err
            elif not error and rbxm_err:
                error = rbxm_err
            elif not error and audio_err:
                error = audio_err
            elif not error and mesh_err:
                error = mesh_err
            elif not error and item_type == "audio" and not audio_bytes:
                error = "An audio file (WAV, MP3, OGG, FLAC, or MOD/XM/IT/S3M) is required."
            elif not error and item_type == "animation" and not rbxm_xml:
                error = "An animation file exported from Ventus Studio is required."
            elif not error and item_type == "emote" and not rbxm_xml and not source_model_id:
                error = "Upload an animation XML file or select an existing Animation you created."
            elif not error and item_type in ("tshirt", "face", "shirt", "pants") and not tex_bytes:
                error = f"A PNG/JPG template image is required for a {CATALOG_TYPE_LABELS[item_type]}."
            elif not error and item_type in ("hat", "accessory") and not mesh_bytes and not rbxm_xml:
                error = (
                    f"A .mesh file (or an optional Asset XML file) is required for a "
                    f"{CATALOG_TYPE_LABELS[item_type]}."
                )

            if not error:
                # Default thumbnail to uploaded texture for 2D items if no separate thumbnail provided
                if not thumb_bytes and tex_bytes:
                    thumb_bytes, thumb_mime = tex_bytes, tex_mime
                item = create_catalog_item(
                    creator_id=g.user["id"],
                    name=name,
                    item_type=item_type,
                    description=description,
                    texture_blob=tex_bytes,
                    texture_mime=tex_mime,
                    mesh_blob=mesh_bytes,
                    rbxm_content=rbxm_xml,
                    audio_blob=audio_bytes,
                    audio_mime=audio_mime,
                    audio_ext=audio_ext,
                    thumbnail_data=thumb_bytes,
                    thumbnail_mime=thumb_mime,
                    primary_color=c1,
                    secondary_color=c2,
                    tertiary_color=c3,
                    attachment_part=attachment_part,
                    **transform,
                    emote_command=emote_command,
                    source_model_id=source_model_id,
                    is_public=is_public,
                )
                if item_type == "emote" and PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
                    materialize_all_emotes()
                return redirect(url_for("catalog_item_page", item_id=item["id"]))

        return render_template(
            "catalog_create.html",
            error=error,
            item_type=item_type,
            name=name,
            description=description,
            colors=CLASSIC_BRICK_COLORS,
            user_animations=user_animations,
        )

    @app.route("/item/<int:item_id>")
    def catalog_item_page(item_id: int):
        item = get_catalog_item(item_id)
        if not item:
            abort(404)
        if not item["is_public"] and (not g.user or g.user["id"] != item["creator_id"]):
            abort(404)
        owned = user_owns_item(g.user["id"], item_id) if g.user else False
        equipped = False
        if g.user and owned:
            equipped = any(int(e["id"]) == item_id for e in get_user_equipped_items(g.user["id"]))
        buy_error = request.args.get("error") or ""
        buy_msg = request.args.get("msg") or ""
        comments = list_comments("item", item_id)
        return render_template(
            "catalog_item.html",
            item=item,
            owned=owned,
            equipped=equipped,
            buy_error=buy_error,
            buy_msg=buy_msg,
            type_labels=CATALOG_TYPE_LABELS,
            comments=comments,
        )

    @app.route("/item/<int:item_id>/comment", methods=["POST"])
    def add_item_comment_action(item_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("catalog_item_page", item_id=item_id)))
        item = get_catalog_item(item_id)
        if not item:
            abort(404)
        if not check_rate_limit("comment", 30, 300):
            abort(429)
        body = (request.form.get("body") or "").strip()
        if body:
            add_comment("item", item_id, g.user["id"], body)
        return redirect(url_for("catalog_item_page", item_id=item_id))

    @app.route("/item/<int:item_id>/take", methods=["POST"])
    @app.route("/item/<int:item_id>/buy", methods=["POST"])
    def catalog_take_item(item_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("catalog_item_page", item_id=item_id)))
        ok, msg = acquire_catalog_item(g.user["id"], item_id)
        if not ok:
            return redirect(url_for("catalog_item_page", item_id=item_id, error=msg))
        return redirect(url_for("catalog_item_page", item_id=item_id, msg=msg))

    @app.route("/item/<int:item_id>/edit", methods=["GET", "POST"])
    def catalog_edit_page(item_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("catalog_edit_page", item_id=item_id)))
        item = get_catalog_item(item_id)
        if not item:
            abort(404)
        if item["creator_id"] != g.user["id"]:
            abort(403)
        error = None
        if request.method == "POST":
            name = (request.form.get("name") or "").strip()
            description = (request.form.get("description") or "").strip()
            is_public = request.form.get("is_public") == "1"
            thumb_bytes, thumb_mime, thumb_err = parse_uploaded_thumbnail(request.files.get("thumbnail"))
            attachment_part = None
            emote_command = None
            transform: Dict[str, Optional[float]] = {}
            if item["item_type"] in ("hat", "accessory"):
                if item["item_type"] == "accessory":
                    attachment_part = (request.form.get("attachment_part") or item.get("attachment_part") or "Head").strip()
                transform = _parse_attachment_transform(request.form, item)
            elif item["item_type"] == "emote":
                emote_command = (request.form.get("emote_command") or item.get("emote_command") or "").strip()
            if not name:
                error = "Name is required."
            elif thumb_err:
                error = thumb_err
            else:
                update_catalog_item(
                    item_id=item_id,
                    creator_id=g.user["id"],
                    name=name,
                    description=description,
                    is_public=is_public,
                    thumbnail_data=thumb_bytes,
                    thumbnail_mime=thumb_mime,
                    attachment_part=attachment_part,
                    **transform,
                    emote_command=emote_command,
                )
                if item["item_type"] == "emote" and PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
                    materialize_all_emotes()
                if item["item_type"] in ("hat", "accessory") and PortalConfig.THUMB_CACHE_DIR.exists():
                    for p in PortalConfig.THUMB_CACHE_DIR.glob("avatar_*.png"):
                        try:
                            p.unlink()
                        except OSError:
                            pass
                return redirect(url_for("catalog_item_page", item_id=item_id))
        return render_template("catalog_edit.html", item=item, error=error)

    @app.route("/item/<int:item_id>/delete", methods=["POST"])
    def catalog_delete_item(item_id: int):
        if not g.user:
            return redirect(url_for("login"))
        item = get_catalog_item(item_id)
        delete_catalog_item(item_id, g.user["id"])
        if item and item["item_type"] == "emote" and PortalConfig.USE_LOCAL_WEBSERVICE_FILES and not get_catalog_item(item_id):
            stale = (PortalConfig.PLACES_DIR / f"emote_{CATALOG_ASSET_ID_OFFSET + int(item_id)}.rbxm").resolve()
            try:
                if stale.exists():
                    stale.unlink()
            except OSError:
                pass
            materialize_all_emotes()
        return redirect(url_for("catalog_page"))

    @app.route("/thumbs/item/<int:item_id>.png")
    def thumb_catalog_item(item_id: int):
        item = get_catalog_item(item_id)
        if not item:
            abort(404)
        if item.get("thumbnail_data"):
            return Response(item["thumbnail_data"], mimetype=item.get("thumbnail_mime") or "image/png")
        if item.get("texture_blob"):
            return Response(item["texture_blob"], mimetype=item.get("texture_mime") or "image/png")
        # Clean swatch preview for solid-color Shirts/Pants or static placeholder
        if item["item_type"] in ("shirt", "pants"):
            c1 = get_brick_color_hex(item["primary_color"])
            c2 = get_brick_color_hex(item["secondary_color"])
            c3 = get_brick_color_hex(item["tertiary_color"])
            if item["item_type"] == "shirt":
                svg = (
                    '<svg xmlns="http://www.w3.org/2000/svg" width="140" height="140" viewBox="0 0 140 140">'
                    '<rect width="140" height="140" fill="#F4F7FA"/>'
                    f'<rect x="18" y="34" width="26" height="66" fill="{c2}" stroke="#333" stroke-width="2"/>'
                    f'<rect x="44" y="34" width="52" height="72" fill="{c1}" stroke="#333" stroke-width="2"/>'
                    f'<rect x="96" y="34" width="26" height="66" fill="{c3}" stroke="#333" stroke-width="2"/>'
                    "</svg>"
                )
            else:
                svg = (
                    '<svg xmlns="http://www.w3.org/2000/svg" width="140" height="140" viewBox="0 0 140 140">'
                    '<rect width="140" height="140" fill="#F4F7FA"/>'
                    f'<rect x="38" y="28" width="28" height="84" fill="{c1}" stroke="#333" stroke-width="2"/>'
                    f'<rect x="74" y="28" width="28" height="84" fill="{c2}" stroke="#333" stroke-width="2"/>'
                    "</svg>"
                )
            return Response(svg, mimetype="image/svg+xml")
        if item["item_type"] == "audio":
            return send_file(Path(__file__).resolve().parent / "static" / "sound.png", mimetype="image/png")
        if item["item_type"] in ("animation", "emote"):
            return send_file(Path(__file__).resolve().parent / "static" / "film.png", mimetype="image/png")
        label = CATALOG_TYPE_LABELS.get(item["item_type"], "Item")
        return Response(make_no_image_svg(140, 140, label), mimetype="image/svg+xml")

    @app.route("/thumbs/animation.svg")
    def thumb_animation_svg():
        return send_file(Path(__file__).resolve().parent / "static" / "film.png", mimetype="image/png")

    @app.route("/animation/<int:model_id>")
    def animation_detail_page(model_id: int):
        model = get_model(model_id)
        if not model or (model.get("category") or "").lower() != "animations":
            abort(404)
        asset_id = MODEL_ASSET_ID_OFFSET + int(model["id"])
        return render_template("animation_item.html", model=model, asset_id=asset_id)

    @app.route("/animation/<int:model_id>/delete", methods=["POST"])
    def animation_delete_action(model_id: int):
        if not g.user:
            return redirect(url_for("login", next=request.path))
        model = get_model(model_id)
        if not model:
            abort(404)
        if model["creator_id"] != g.user["id"] and not g.user.get("is_admin"):
            abort(403)
        admin_delete_model(model_id)
        return redirect(url_for("catalog_page", type="animation"))

    @app.route("/user/<int:user_id>", methods=["GET", "POST"])
    def user_profile(user_id: int):
        profile = get_user_by_id(user_id)
        if not profile:
            abort(404)
        if request.method == "POST" and g.user and g.user["id"] == profile["id"]:
            if "blurb" in request.form:
                update_user_blurb(profile["id"], request.form.get("blurb", ""))
            if "status_text" in request.form:
                update_user_status(profile["id"], (request.form.get("status_text") or "").strip())
            profile = get_user_by_id(user_id)
        user_places = get_places_by_creator(profile["id"])
        profile_ban = get_active_ban(profile)
        friends = list_friends(profile["id"])
        friendship = get_friendship_status(g.user["id"], profile["id"]) if g.user and g.user["id"] != profile["id"] else None
        favorite_places = list_user_favorite_places(profile["id"], limit=6)
        comments = list_comments("user", profile["id"])
        return render_template(
            "profile.html",
            profile=profile,
            user_places=user_places,
            profile_ban=profile_ban,
            friends=friends,
            friendship=friendship,
            favorite_places=favorite_places,
            comments=comments,
        )

    @app.route("/user/<int:user_id>/comment", methods=["POST"])
    def add_profile_comment_action(user_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("user_profile", user_id=user_id)))
        profile = get_user_by_id(user_id)
        if not profile:
            abort(404)
        if get_active_ban(profile):
            abort(403)
        if not check_rate_limit("comment", 30, 300):
            abort(429)
        body = (request.form.get("body") or "").strip()
        if body:
            add_comment("user", user_id, g.user["id"], body)
        return redirect(url_for("user_profile", user_id=user_id))

    @app.route("/comments/<int:comment_id>/delete", methods=["POST"])
    def delete_comment_action(comment_id: int):
        if not g.user:
            return redirect(url_for("login"))
        comment = get_comment(comment_id)
        if not comment:
            abort(404)
        can_delete = (comment["author_id"] == g.user["id"]) or bool(g.user.get("is_admin"))
        if not can_delete and comment["target_type"] == "user":
            can_delete = comment["target_id"] == g.user["id"]
        elif not can_delete and comment["target_type"] == "place":
            pl = get_place(comment["target_id"])
            can_delete = bool(pl and pl["creator_id"] == g.user["id"])
        elif not can_delete and comment["target_type"] == "item":
            it = get_catalog_item(comment["target_id"])
            can_delete = bool(it and it["creator_id"] == g.user["id"])
        if not can_delete:
            abort(403)
        delete_comment(comment_id)
        if comment["target_type"] == "place":
            return redirect(url_for("place_detail", place_id=comment["target_id"]))
        if comment["target_type"] == "item":
            return redirect(url_for("catalog_item_page", item_id=comment["target_id"]))
        return redirect(url_for("user_profile", user_id=comment["target_id"]))

    # =========================================================================
    # Social: People Directory, Friends & Private Messages
    # =========================================================================

    @app.route("/people")
    @app.route("/Browse.aspx")
    def people_directory():
        q = (request.args.get("q") or "").strip()
        users = search_users(query=q, limit=60)
        return render_template("people.html", users=users, q=q)

    @app.route("/news")
    @app.route("/News.aspx")
    def news_page():
        posts = list_news_posts(limit=30)
        return render_template("news.html", posts=posts)

    @app.route("/news/create", methods=["POST"])
    def news_create_action():
        guard = require_admin()
        if guard is not None:
            return guard
        title = (request.form.get("title") or "").strip()
        body = (request.form.get("body") or "").strip()
        if title and body:
            create_news_post(title, body, g.user["id"])
        return redirect(url_for("news_page"))

    @app.route("/news/<int:post_id>/delete", methods=["POST"])
    def news_delete_action(post_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        delete_news_post(post_id)
        return redirect(url_for("news_page"))

    @app.route("/help")
    @app.route("/Help.aspx")
    def help_page():
        return render_template("help.html")

    @app.route("/account/chat-mode", methods=["POST"])
    def toggle_chat_mode_action():
        if not g.user:
            return redirect(url_for("login"))
        req_mode = (request.form.get("mode") or "").strip().lower()
        if req_mode not in ("safe", "none"):
            cur = (g.user.get("chat_mode") or "safe").lower()
            req_mode = "none" if cur == "safe" else "safe"
        update_user_chat_mode(g.user["id"], req_mode)
        next_url = safe_next_url(request.form.get("next") or request.referrer, url_for("index"))
        return redirect(next_url)

    @app.route("/lang/<lang_code>")
    def set_language(lang_code: str):
        code = (lang_code or "").strip().lower()
        if code not in SUPPORTED_LANG_CODES:
            code = "en"
        next_url = safe_next_url(request.args.get("next"), url_for("index"))
        resp = make_response(redirect(next_url))
        resp.set_cookie(
            "ventus_lang",
            code,
            max_age=365 * 24 * 3600,
            path="/",
            httponly=True,
            samesite="Lax",
            secure=is_https_request(),
        )
        return resp

    @app.route("/friends")
    def friends_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("friends_page")))
        uid = g.user["id"]
        return render_template(
            "friends.html",
            friends=list_friends(uid),
            incoming=list_incoming_friend_requests(uid),
            outgoing=list_outgoing_friend_requests(uid),
        )

    @app.route("/friends/add/<int:user_id>", methods=["POST"])
    def friend_add_action(user_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("user_profile", user_id=user_id)))
        target = get_user_by_id(user_id)
        if not target:
            abort(404)
        if get_active_ban(target):
            abort(403)
        if not check_rate_limit("friend_add", 30, 300):
            abort(429)
        send_friend_request(g.user["id"], user_id)
        next_url = safe_next_url(request.form.get("next"), url_for("user_profile", user_id=user_id))
        return redirect(next_url)

    @app.route("/friends/accept/<int:user_id>", methods=["POST"])
    def friend_accept_action(user_id: int):
        if not g.user:
            return redirect(url_for("login"))
        target = get_user_by_id(user_id)
        if not target:
            abort(404)
        if get_active_ban(target):
            abort(403)
        accept_friend_request(g.user["id"], user_id)
        next_url = safe_next_url(request.form.get("next"), url_for("friends_page"))
        return redirect(next_url)

    @app.route("/friends/remove/<int:user_id>", methods=["POST"])
    def friend_remove_action(user_id: int):
        if not g.user:
            return redirect(url_for("login"))
        remove_friendship(g.user["id"], user_id)
        next_url = safe_next_url(request.form.get("next"), url_for("friends_page"))
        return redirect(next_url)

    @app.route("/messages")
    def messages_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("messages_page")))
        tab = (request.args.get("tab") or "inbox").strip().lower()
        if tab not in ("inbox", "sent"):
            tab = "inbox"
        msgs = list_sent_messages(g.user["id"]) if tab == "sent" else list_inbox_messages(g.user["id"])
        return render_template("messages.html", tab=tab, messages_list=msgs)

    @app.route("/messages/compose", methods=["GET", "POST"])
    def message_compose_page():
        if not g.user:
            return redirect(url_for("login", next=url_for("message_compose_page")))
        error = None
        to_username = (request.args.get("to") or request.form.get("to") or "").strip()
        subject = (request.args.get("subject") or request.form.get("subject") or "").strip()
        body = (request.form.get("body") or "").strip()
        if request.method == "POST":
            if not check_rate_limit("message", 20, 300):
                return render_template(
                    "message_compose.html",
                    error="Too many messages sent. Please wait a few minutes.",
                    to_username=to_username,
                    subject=subject,
                    body=body,
                ), 429
            recipient = get_user_by_username(to_username)
            if not to_username or not recipient:
                error = "Recipient username not found."
            elif recipient["id"] == g.user["id"]:
                error = "You cannot send a message to yourself."
            elif get_active_ban(recipient):
                return render_template(
                    "message_compose.html",
                    error="You cannot send a message to a banned user.",
                    to_username=to_username,
                    subject=subject,
                    body=body,
                ), 403
            elif not subject:
                error = "Subject is required."
            elif not body:
                error = "Message body is required."
            else:
                send_message(g.user["id"], recipient["id"], subject, body)
                return redirect(url_for("messages_page", tab="sent"))
        return render_template(
            "message_compose.html",
            error=error,
            to_username=to_username,
            subject=subject,
            body=body,
        )

    @app.route("/messages/<int:message_id>")
    def message_detail_page(message_id: int):
        if not g.user:
            return redirect(url_for("login", next=url_for("message_detail_page", message_id=message_id)))
        msg = get_message_for_user(message_id, g.user["id"])
        if not msg:
            abort(404)
        return render_template("message_detail.html", msg=msg)

    @app.route("/messages/<int:message_id>/delete", methods=["POST"])
    def message_delete_action(message_id: int):
        if not g.user:
            return redirect(url_for("login"))
        delete_message_for_user(message_id, g.user["id"])
        return redirect(url_for("messages_page"))

    @app.route("/User.aspx")
    def user_aspx_redirect():
        uid = request.args.get("ID") or request.args.get("id")
        if uid and uid.isdigit():
            return redirect(url_for("user_profile", user_id=int(uid)))
        if g.user:
            return redirect(url_for("user_profile", user_id=g.user["id"]))
        return redirect(url_for("login"))

    DOWNLOADS_DIR = Path(__file__).resolve().parent / "downloads"

    @app.route("/install")
    def install_page():
        manifest = None
        mpath = DOWNLOADS_DIR / "manifest.json"
        if mpath.is_file():
            try:
                manifest = json.loads(mpath.read_text(encoding="utf-8"))
            except Exception:
                manifest = None
        return render_template(
            "install.html",
            player_exe=str(PortalConfig.PLAYER_EXE_PATH),
            manifest=manifest,
        )

    @app.route("/api/client/manifest.json")
    def client_manifest_json():
        mpath = DOWNLOADS_DIR / "manifest.json"
        if not mpath.is_file():
            return jsonify({"error": "No release published yet"}), 404
        return Response(
            mpath.read_text(encoding="utf-8"),
            status=200,
            mimetype="application/json",
            headers={"Cache-Control": "no-cache, max-age=0"},
        )

    @app.route("/downloads/<path:filename>")
    def download_release_file(filename: str):
        if filename == "VentusInstaller.exe":
            filename = "VentusManager.exe"
        allowed = {"VentusManager.exe", "ventus-client.zip", "manifest.json"}
        if filename not in allowed:
            abort(404)
        fpath = (DOWNLOADS_DIR / filename).resolve()
        if not fpath.is_file():
            abort(404)
        return send_file(fpath, as_attachment=(filename != "manifest.json"), download_name=filename)

    # =========================================================================
    # Admin Panel (requires users.is_admin = 1; promote first admin via admin_cli.py)
    # =========================================================================

    def require_admin():
        if not g.user:
            return redirect(url_for("login", next=request.path))
        if not g.user.get("is_admin"):
            abort(403)
        return None

    @app.route("/admin")
    def admin_panel():
        guard = require_admin()
        if guard is not None:
            return guard
        try:
            active_jobs = get_bridge().list_jobs()
        except WebServiceError:
            active_jobs = []
        all_users = list_users()
        for u in all_users:
            u["ban_info"] = get_active_ban(u)
        return render_template(
            "admin.html",
            users=all_users,
            places=list_places(),
            items=list_catalog_items(include_private_for_user=g.user["id"]),
            active_jobs=active_jobs,
            type_labels=CATALOG_TYPE_LABELS,
        )

    @app.route("/admin/users/<int:user_id>/ban", methods=["POST"])
    def admin_toggle_ban(user_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        if user_id != g.user["id"]:
            target = get_user_by_id(user_id)
            if target:
                if get_active_ban(target):
                    set_user_banned(user_id, False)
                else:
                    reason = (request.form.get("reason") or "").strip()
                    dur_raw = (request.form.get("duration_hours") or "0").strip()
                    dur_hours = int(dur_raw) if dur_raw.isdigit() and int(dur_raw) > 0 else None
                    set_user_banned(user_id, True, reason=reason, duration_hours=dur_hours)
        return redirect(url_for("admin_panel"))

    @app.route("/admin/users/<int:user_id>/admin", methods=["POST"])
    def admin_toggle_admin(user_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        if user_id != g.user["id"]:
            target = get_user_by_id(user_id)
            if target:
                set_user_admin(user_id, not bool(target.get("is_admin")))
        return redirect(url_for("admin_panel"))

    @app.route("/admin/places/<int:place_id>/delete", methods=["POST"])
    def admin_delete_place_route(place_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        existing = get_active_job_for_place(place_id)
        if existing:
            try:
                get_bridge().close_job(existing["job_id"])
            except WebServiceError:
                pass
            remove_active_job(existing["job_id"])
        WebServiceBridge.invalidate_place_cache(place_id)
        admin_delete_place(place_id)
        return redirect(url_for("admin_panel"))

    @app.route("/admin/items/<int:item_id>/delete", methods=["POST"])
    def admin_delete_item_route(item_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        admin_delete_catalog_item(item_id)
        return redirect(url_for("admin_panel"))

    @app.route("/admin/models/<int:model_id>/delete", methods=["POST"])
    def admin_delete_model_route(model_id: int):
        guard = require_admin()
        if guard is not None:
            return guard
        admin_delete_model(model_id)
        return redirect(url_for("admin_panel"))

    @app.route("/admin/jobs/<job_id>/close", methods=["POST"])
    def admin_close_job(job_id: str):
        guard = require_admin()
        if guard is not None:
            return guard
        try:
            get_bridge().close_job(job_id)
        except WebServiceError:
            pass
        clear_job_presence(job_id)
        remove_active_job(job_id)
        return redirect(url_for("admin_panel"))

    # =========================================================================
    # Play, Visit & Follow (Join Friend's Server) Launch Endpoints
    # =========================================================================

    @app.route("/api/presence/ping", methods=["POST"])
    def api_presence_ping():
        if not g.user:
            return jsonify({"ok": False}), 401
        touch_user_last_seen(g.user["id"])
        return jsonify({"ok": True})

    @app.route("/api/presence")
    def api_presence():
        raw_ids = (request.args.get("ids") or "").strip()
        ids: List[int] = []
        for part in raw_ids.split(","):
            part = part.strip()
            if part.isdigit():
                uid = int(part)
                if uid not in ids:
                    ids.append(uid)
            if len(ids) >= 60:
                break
        result: Dict[str, Any] = {}
        for uid in ids:
            u = get_user_by_id(uid)
            if not u:
                continue
            banned = bool(get_active_ban(u))
            pres = get_user_presence(u)
            result[str(uid)] = {
                "status": "offline" if banned else pres["status"],
                "place_id": None if banned else pres["place_id"],
                "place_name": "" if banned else pres["place_name"],
                "can_join": False if banned else bool(pres["can_join"]),
                "is_banned": banned,
            }
        return jsonify({"ok": True, "presence": result})

    @app.route("/api/follow/<int:target_user_id>", methods=["POST"])
    def api_follow_user(target_user_id: int):
        target = get_user_by_id(target_user_id)
        if not target:
            return jsonify({"ok": False, "error": "Player not found."}), 404
        if get_active_ban(target):
            return jsonify({"ok": False, "error": "Cannot follow a banned user."}), 403
        presence = get_user_presence(target)
        if presence["status"] != "in_game" or not presence["can_join"]:
            return jsonify({"ok": False, "error": "Player is not in a joinable multiplayer game."}), 400
        job = get_job_by_id(presence["job_id"])
        if not job:
            return jsonify({"ok": False, "error": "Game server is no longer active."}), 400

        place_id = int(presence["place_id"])
        job_id = presence["job_id"]
        port = int(job["port"])
        base_url = get_portal_base_url()

        try:
            get_bridge().touch_job(job_id, timeout=PortalConfig.JOB_LEASE_SECONDS)
            touch_active_job_record(job_id)
        except WebServiceError:
            pass

        if g.user:
            ticket = create_auth_ticket(g.user["id"], place_id, job_id)
            join_url = (
                f"{base_url}/Game/Join.ashx?placeId={place_id}"
                f"&jobId={urllib.parse.quote(job_id, safe='')}&port={port}"
            )
        else:
            ticket = "guest"
            join_url = (
                f"{base_url}/Game/Join.ashx?placeId={place_id}"
                f"&jobId={urllib.parse.quote(job_id, safe='')}&port={port}&userId=0"
            )
        return jsonify(
            {
                "ok": True,
                "place_id": place_id,
                "place_name": presence["place_name"],
                "job_id": job_id,
                "port": port,
                "ticket": ticket,
                "launch_url": build_launch_uri(ticket, join_url),
            }
        )

    @app.route("/api/play/<int:place_id>", methods=["POST"])
    def api_play(place_id: int):
        place = get_place(place_id)
        if not place:
            return jsonify({"ok": False, "error": "Place not found"}), 404

        base_url = get_portal_base_url()
        job_id, port, server_online, ws_err = ensure_server_for_place(place)

        if g.user:
            ticket = create_auth_ticket(g.user["id"], place_id, job_id)
            join_url = f"{base_url}/Game/Join.ashx?placeId={place_id}&jobId={urllib.parse.quote(job_id, safe='')}&port={port}"
        else:
            ticket = "guest"
            join_url = f"{base_url}/Game/Join.ashx?placeId={place_id}&jobId={urllib.parse.quote(job_id, safe='')}&port={port}&userId=0"

        launch_url = build_launch_uri(ticket, join_url)
        return jsonify(
            {
                "ok": True,
                "launch_url": launch_url,
                "join_url": join_url,
                "ticket": ticket,
                "job_id": job_id,
                "port": port,
                "host": PortalConfig.GAME_SERVER_HOST,
                "server_online": server_online,
                "webservice_error": ws_err,
                "username": g.user["username"] if g.user else "Guest",
            }
        )

    @app.route("/api/visit/<int:place_id>", methods=["POST"])
    def api_visit(place_id: int):
        place = get_place(place_id)
        if not place:
            return jsonify({"ok": False, "error": "Place not found"}), 404

        base_url = get_portal_base_url()
        if g.user:
            ticket = create_auth_ticket(g.user["id"], place_id, "visit")
            visit_url = f"{base_url}/Game/Visit.ashx?placeId={place_id}"
        else:
            ticket = "guest"
            visit_url = f"{base_url}/Game/Visit.ashx?placeId={place_id}&userId=0"

        launch_url = build_launch_uri(ticket, visit_url)
        return jsonify(
            {
                "ok": True,
                "launch_url": launch_url,
                "visit_url": visit_url,
                "ticket": ticket,
            }
        )

    @app.route("/api/status")
    def api_status():
        bridge = get_bridge()
        try:
            ws = bridge.get_status()
            jobs = bridge.list_jobs()
            return jsonify(
                {
                    "portal": "ok",
                    "base_url": get_portal_base_url(),
                    "webservice_online": True,
                    "webservice": ws,
                    "active_jobs": jobs,
                }
            )
        except WebServiceError as exc:
            return jsonify(
                {
                    "portal": "ok",
                    "base_url": get_portal_base_url(),
                    "webservice_online": False,
                    "webservice_error": str(exc),
                }
            )

    # =========================================================================
    # Thumbnails (Cached via WebService ThumbnailGenerator, graceful fallback)
    # =========================================================================

    @app.route("/thumbs/place/<int:place_id>.png")
    def thumb_place(place_id: int):
        place = get_place(place_id)
        if not place:
            abort(404)
        # 1. Serve user's real uploaded thumbnail if present
        if place.get("thumbnail_data"):
            return Response(
                place["thumbnail_data"],
                mimetype=place.get("thumbnail_mime") or "image/png",
            )
        # 2. Otherwise use WebService 3D capture if online
        refresh = request.args.get("refresh") == "1"
        place_load_url = (
            materialize_place_file(place) if PortalConfig.USE_LOCAL_WEBSERVICE_FILES else None
        )
        png_bytes, _ = get_bridge().render_place_thumbnail(
            place_id=place_id,
            portal_base_url=get_portal_base_url(),
            width=420,
            height=230,
            force_refresh=refresh,
            place_load_url=place_load_url,
            cache_version=place.get("updated_at"),
        )
        if png_bytes:
            return Response(png_bytes, mimetype="image/png")
        # 3. Clean minimal static placeholder (no random procedural art)
        return Response(make_no_image_svg(420, 230, "No Image"), mimetype="image/svg+xml")

    @app.route("/thumbs/avatar/<int:user_id>.png")
    def thumb_avatar(user_id: int):
        user = get_user_by_id(user_id)
        if not user:
            abort(404)
        refresh = request.args.get("refresh") == "1"
        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES:
            appearance_url = materialize_avatar_appearance(user, get_portal_base_url(), for_thumb=True)
            extra_lua = build_avatar_thumb_extra_lua(user, get_portal_base_url(), local_assets=True)
        else:
            appearance_url = build_full_character_appearance(user, get_portal_base_url()).split("@meta:")[0].rstrip(";")
            extra_lua = build_avatar_thumb_extra_lua(user, get_portal_base_url(), local_assets=False)
        png_bytes, _ = get_bridge().render_avatar_thumbnail(
            user_id=user["id"],
            appearance_url=appearance_url,
            width=200,
            height=200,
            force_refresh=refresh,
            extra_lua=extra_lua,
        )
        if png_bytes:
            return Response(png_bytes, mimetype="image/png", headers=THUMB_NO_CACHE_HEADERS)
        return Response(make_no_image_svg(200, 200, "No Avatar"), mimetype="image/svg+xml", headers=THUMB_NO_CACHE_HEADERS)

    # =========================================================================
    # Engine / Client Protocol Endpoints (PROTOCOL_SPEC.md)
    # =========================================================================

    @app.route("/Login/Negotiate.ashx", methods=["GET", "POST"])
    @app.route("/login/negotiate.ashx", methods=["GET", "POST"])
    def login_negotiate():
        """Exchange one-time `gameinfo` ticket for a `.ROBLOSECURITY` session cookie.

        Contract aligned with @client-uri:
        - GET /Login/Negotiate.ashx?suggest=<ticket>
        - Header: RBXAuthenticationNegotiation: <host>
        - 200 OK with Set-Cookie: .ROBLOSECURITY=<session_token>; Path=/; HttpOnly
        - 401 on invalid/expired/already-used ticket
        """
        ticket = (
            request.args.get("suggest")
            or request.args.get("ticket")
            or request.form.get("suggest")
            or ""
        ).strip()
        if not ticket:
            return Response("Missing ticket", status=401, mimetype="text/plain")

        ticket_row = consume_auth_ticket(ticket)
        if not ticket_row:
            return Response("Invalid or expired ticket", status=401, mimetype="text/plain")

        session_token = create_session(ticket_row["user_id"])
        resp = make_response(Response("OK", status=200, mimetype="text/plain"))
        resp.set_cookie(
            PortalConfig.SESSION_COOKIE_NAME,
            session_token,
            max_age=PortalConfig.SESSION_TTL_SECONDS,
            path="/",
            httponly=True,
            samesite="Lax",
            secure=is_https_request(),
        )
        return resp

    @app.route("/Asset/")
    @app.route("/asset/")
    def asset_endpoint():
        """Serve RBXL places, ShirtGraphic RBXM items, and local content files."""
        rel_file = request.args.get("file")
        if rel_file:
            content_root = PortalConfig.CONTENT_DIR.resolve()
            target = (content_root / rel_file.lstrip("/\\")).resolve()
            if not target.is_relative_to(content_root) or not target.is_file():
                abort(404)
            return send_file(target)

        raw_id = request.args.get("id") or request.args.get("ID")
        if not raw_id or not raw_id.isdigit():
            abort(400)
        asset_id = int(raw_id)
        asset_type = (request.args.get("type") or "").lower()

        # Audio / Sound Assets (500001+)
        if asset_id > AUDIO_ASSET_ID_OFFSET:
            cid = asset_id - AUDIO_ASSET_ID_OFFSET
            item = get_catalog_item(cid)
            if item and item.get("audio_blob"):
                return Response(
                    item["audio_blob"],
                    status=200,
                    mimetype=item.get("audio_mime") or "audio/mpeg",
                    headers={
                        "Accept-Ranges": "bytes",
                        "Cache-Control": "public, max-age=31536000, immutable",
                    },
                )
            abort(404)

        # Catalog Item Meshes (400001+)
        if asset_id > CATALOG_MESH_ID_OFFSET:
            cid = asset_id - CATALOG_MESH_ID_OFFSET
            item = get_catalog_item(cid)
            if item and item.get("mesh_blob"):
                return Response(
                    _ensure_v1_mesh(item["mesh_blob"]),
                    status=200,
                    mimetype="application/octet-stream",
                    headers={"Cache-Control": "public, max-age=3600"},
                )
            abort(404)

        # Catalog Item Textures (300001+)
        if asset_id > CATALOG_TEXTURE_ID_OFFSET:
            cid = asset_id - CATALOG_TEXTURE_ID_OFFSET
            item = get_catalog_item(cid)
            if item and item.get("texture_blob"):
                return Response(
                    item["texture_blob"],
                    status=200,
                    mimetype=item.get("texture_mime") or "image/png",
                    headers={"Cache-Control": "public, max-age=31536000, immutable"},
                )
            abort(404)

        # Catalog Item RBXMs (200001+)
        if asset_id > CATALOG_ASSET_ID_OFFSET:
            cid = asset_id - CATALOG_ASSET_ID_OFFSET
            item = get_catalog_item(cid)
            if item:
                rbxm = get_catalog_item_rbxm(item, get_portal_base_url(), local_assets=False)
                if rbxm:
                    return Response(rbxm, status=200, mimetype="application/xml")
            abort(404)

        # Studio Toolbox Models (100001+ or ?type=model&id=<model_id>)
        if asset_type == "model" or asset_id > MODEL_ASSET_ID_OFFSET:
            mid = asset_id if asset_type == "model" else (asset_id - MODEL_ASSET_ID_OFFSET)
            model = get_model(mid)
            if model:
                return Response(model["rbxm_content"], status=200, mimetype="application/xml")

        # User-created places (.rbxl XML)
        place = get_place(asset_id)
        if place:
            xml = get_place_rbxl_xml(place)
            return Response(xml, status=200, mimetype="application/xml")

        # 100..199: Classic 2007 T-Shirts (ShirtGraphic RBXM XML)
        if asset_id in TSHIRT_BY_ID:
            tshirt = TSHIRT_BY_ID[asset_id]
            tex_url = f"{get_portal_base_url()}/Asset/?id={tshirt['texture_id']}"
            xml = generate_shirt_graphic_xml(tex_url, tshirt["name"])
            return Response(xml, status=200, mimetype="application/xml")

        # 200..299: T-Shirt textures from c:\OpenRBX\build\content\textures\
        if asset_id in TSHIRT_BY_TEXTURE_ID:
            tshirt = TSHIRT_BY_TEXTURE_ID[asset_id]
            tex_path = (PortalConfig.CONTENT_DIR / tshirt["texture_file"]).resolve()
            if tex_path.is_file():
                return send_file(tex_path, mimetype="image/png")

        abort(404)

    TRANSPARENT_1X1_PNG = (
        b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01"
        b"\x08\x06\x00\x00\x00\x1f\x15\xc4\x89\x00\x00\x00\nIDATx\x9cc\x00\x01"
        b"\x00\x00\x05\x00\x01\r\n-\xb4\x00\x00\x00\x00IEND\xaeB`\x82"
    )

    _CLOTH_FACE_CACHE: Dict[Tuple[int, str, str], bytes] = {}

    @app.route("/Asset/ClothingFace.ashx")
    @app.route("/asset/clothingface.ashx")
    def clothing_face_ashx():
        """Serve a single sliced face PNG from a 585x559 Shirt or Pants template."""
        raw_id = (request.args.get("itemId") or request.args.get("id") or "").strip()
        part = (request.args.get("part") or "").strip()
        face = (request.args.get("face") or "").strip()
        if not raw_id.isdigit() or face not in FACE_TO_NORMAL_ID:
            abort(400)
        cid = int(raw_id)
        cache_key = (cid, part, face)
        cached = _CLOTH_FACE_CACHE.get(cache_key)
        if cached is not None:
            return Response(
                cached,
                status=200,
                mimetype="image/png",
                headers={"Cache-Control": "public, max-age=31536000, immutable"},
            )
        item = get_catalog_item(cid)
        if not item or not item.get("texture_blob"):
            return Response(TRANSPARENT_1X1_PNG, status=200, mimetype="image/png")
        sliced = slice_clothing_face(item["texture_blob"], part, face)
        payload = sliced if sliced else TRANSPARENT_1X1_PNG
        if len(_CLOTH_FACE_CACHE) > 2048:
            _CLOTH_FACE_CACHE.clear()
        _CLOTH_FACE_CACHE[cache_key] = payload
        return Response(
            payload,
            status=200,
            mimetype="image/png",
            headers={"Cache-Control": "public, max-age=31536000, immutable"},
        )

    @app.route("/Asset/BodyColors.ashx")
    @app.route("/asset/bodycolors.ashx")
    def body_colors_ashx():
        raw_uid = request.args.get("userId") or request.args.get("userID") or "0"
        user = get_user_by_id(int(raw_uid)) if raw_uid.isdigit() and int(raw_uid) > 0 else None
        hc, tc, lac, rac, llc, rlc = get_effective_body_colors(user)
        xml = generate_body_colors_xml(hc, tc, lac, rac, llc, rlc)
        return Response(xml, status=200, mimetype="application/xml")

    @app.route("/Asset/CharacterFetch.ashx")
    @app.route("/asset/characterfetch.ashx")
    @app.route("/Game/CharacterFetch.ashx")
    @app.route("/game/characterfetch.ashx")
    def character_fetch_ashx():
        raw_uid = request.args.get("userId") or request.args.get("userID") or "0"
        user = get_user_by_id(int(raw_uid)) if raw_uid.isdigit() and int(raw_uid) > 0 else None
        appearance = build_full_character_appearance(user, get_portal_base_url())
        return Response(appearance, status=200, mimetype="text/plain")

    @app.route("/Game/Join.ashx")
    @app.route("/game/join.ashx")
    def game_join_ashx():
        base_url = get_portal_base_url()
        job_id = (request.args.get("jobId") or "").strip()
        place_id_raw = (request.args.get("placeId") or request.args.get("placeid") or "").strip()
        place_id = int(place_id_raw) if place_id_raw.isdigit() else None

        # Studio Test 1 Player / 2 Players launches the local Server.rbxl and then
        # opens Join.ashx without a placeId. Those clients must connect to the
        # local test server, not to a production job on GAME_SERVER_HOST.
        studio_test = place_id is None and not job_id

        # Identify player: .ROBLOSECURITY session cookie first, then query fallback, then Guest.
        # Local Studio tests always use synthetic test identities instead of a session
        # account so Player1 and Player2 can never collide with each other or a real user.
        user = None if studio_test else g.user
        if not user and not studio_test:
            raw_uid = request.args.get("userId") or request.args.get("UserID") or ""
            if raw_uid.isdigit() and int(raw_uid) > 0:
                user = get_user_by_id(int(raw_uid))

        active_ban = get_active_ban(user) if user else None
        if active_ban:
            safe_reason = active_ban["reason"].replace("\\", "\\\\").replace('"', '\\"').replace("\n", " ")
            msg = f'{active_ban["title"]}: {safe_reason} ({active_ban["remaining_text"]})'
            return Response(f'game:SetMessage("{msg}")\n', status=200, mimetype="text/plain; charset=utf-8")

        user_id = user["id"] if user else 0
        username = user["username"] if user else "Guest"
        tshirt_id = user["tshirt_id"] if user else None

        if studio_test:
            raw_test_player = (
                request.args.get("studioPlayer") or request.args.get("studioTestPlayer") or ""
            ).strip()
            if raw_test_player in ("1", "2"):
                test_player = int(raw_test_player)
            else:
                # Older Studio builds send no marker for player 1 and UserID=0
                # for player 2 in the 2-player test.
                legacy_uid = (
                    request.args.get("UserID") or request.args.get("userId") or ""
                ).strip()
                test_player = 2 if legacy_uid == "0" else 1
            tshirt_id = None
            user_id = STUDIO_TEST_USER_ID_BASE + test_player
            username = f"Player{test_player}"

        # Determine game server host & port
        host = PortalConfig.GAME_SERVER_HOST
        port = PortalConfig.GAME_SERVER_PORT_MIN

        # Count real visits only when an actual OpenRBXPlayer client joins (User-Agent: Roblox)
        ua = (request.headers.get("User-Agent") or "").lower()
        if place_id is not None and ua.startswith("roblox"):
            visitor_key = f"u:{user_id}" if user_id > 0 else f"ip:{request.remote_addr}"
            record_real_place_visit(place_id, visitor_key)

        port_raw = request.args.get("port") or ""
        if studio_test:
            # Older Studio builds pass port=4344 for the second test player even
            # though the local test server listens on the portal's default port.
            host = "127.0.0.1"
            port = PortalConfig.GAME_SERVER_PORT_MIN
        elif port_raw.isdigit():
            port = int(port_raw)
        elif job_id:
            job = get_job_by_id(job_id)
            if job:
                host = job["host"]
                port = int(job["port"])
        elif place_id is not None:
            job = get_active_job_for_place(place_id)
            if job:
                host = job["host"]
                port = int(job["port"])

        if user_id > 0 and place_id is not None:
            set_user_in_game(user_id, place_id, job_id)

        if PortalConfig.USE_LOCAL_WEBSERVICE_FILES and not studio_test:
            appearance = materialize_avatar_appearance(user, base_url, for_thumb=False)
        else:
            # Studio test clients run on the user's machine, so remote file://
            # appearance URLs from the portal host would be unreadable.
            appearance = build_full_character_appearance(user, base_url, user_id=user_id)
        place_obj = get_place(place_id) if place_id is not None else None
        allow_drop = bool(place_obj.get("allow_drop_accessories", 1)) if place_obj else True
        emotes_menu, emotes_owned = _build_emote_payloads(user if not studio_test else None)
        if emotes_owned:
            if "@meta:" in appearance:
                appearance += f",emotes={emotes_owned}"
            else:
                appearance += f";@meta:emotes={emotes_owned}"
        lua = generate_join_script(
            server_host=host,
            server_port=port,
            user_id=user_id,
            username=username,
            character_appearance=appearance,
            base_url=base_url,
            chat_mode=(user.get("chat_mode") if user else "safe") or "safe",
            allow_drop_accessories=allow_drop,
            emotes_menu=emotes_menu,
            emotes_owned=emotes_owned,
        )
        return Response(lua, status=200, mimetype="text/plain; charset=utf-8")

    @app.route("/Game/Presence.ashx")
    @app.route("/game/presence.ashx")
    def game_presence_ashx():
        if request.remote_addr not in ("127.0.0.1", "::1"):
            abort(403)
        job_id = (request.args.get("jobId") or "").strip()
        place_raw = request.args.get("placeId") or ""
        sig = (request.args.get("sig") or "").strip()
        action = (request.args.get("action") or "").strip().lower()
        uid_raw = request.args.get("userId") or ""
        if not job_id or not place_raw.isdigit() or not uid_raw.isdigit():
            abort(400)
        place_id = int(place_raw)
        uid = int(uid_raw)
        expected = make_presence_sig(job_id, place_id)
        if not hmac.compare_digest(sig, expected):
            abort(403)
        if uid > 0:
            if action in ("join", "ping"):
                set_user_in_game(uid, place_id, job_id)
                touch_active_job_record(job_id)
            elif action == "leave":
                clear_user_in_game(uid)
        return Response("OK", status=200, mimetype="text/plain")

    @app.route("/Game/GameServer.ashx")
    @app.route("/game/gameserver.ashx")
    def game_server_ashx():
        # Studio Test Server requests this route without placeId after opening
        # the local Server.rbxl copy; only web-launched servers load a remote place.
        place_raw = (request.args.get("placeId") or request.args.get("placeid") or "").strip()
        port_raw = request.args.get("port") or str(PortalConfig.GAME_SERVER_PORT_MIN)
        place_id = int(place_raw) if place_raw.isdigit() else None
        port = int(port_raw) if port_raw.isdigit() else PortalConfig.GAME_SERVER_PORT_MIN
        place = get_place(place_id) if place_id is not None else None
        max_players = int(place["max_players"]) if place else 12
        lua = generate_gameserver_script(
            place_id=place_id,
            port=port,
            base_url=get_portal_base_url(),
            max_players=max_players,
            allow_drop_accessories=bool(place.get("allow_drop_accessories", 1)) if place else True,
        )
        return Response(lua, status=200, mimetype="text/plain; charset=utf-8")

    @app.route("/Game/Visit.ashx")
    @app.route("/game/visit.ashx")
    def game_visit_ashx():
        base_url = get_portal_base_url()
        # Studio Test Solo requests this route without placeId after opening the
        # local Visit.rbxl copy; only web solo play specifies a placeId to load.
        place_raw = (request.args.get("placeId") or request.args.get("placeid") or "").strip()
        place_id = int(place_raw) if place_raw.isdigit() else None

        user = g.user
        if not user:
            raw_uid = request.args.get("userId") or request.args.get("UserID") or ""
            if raw_uid.isdigit() and int(raw_uid) > 0:
                user = get_user_by_id(int(raw_uid))

        user_id = user["id"] if user else 0
        username = user["username"] if user else "Guest"
        ua = (request.headers.get("User-Agent") or "").lower()
        if place_id is not None and ua.startswith("roblox"):
            visitor_key = f"u:{user_id}" if user_id > 0 else f"ip:{request.remote_addr}"
            record_real_place_visit(place_id, visitor_key)
        if user_id > 0 and place_id is not None:
            set_user_in_game(user_id, place_id, "")
        appearance = build_full_character_appearance(user, base_url)
        place_obj = get_place(place_id) if place_id is not None else None
        allow_drop = bool(place_obj.get("allow_drop_accessories", 1)) if place_obj else True
        emotes_menu, emotes_owned = _build_emote_payloads(user)
        if emotes_owned:
            if "@meta:" in appearance:
                appearance += f",emotes={emotes_owned}"
            else:
                appearance += f";@meta:emotes={emotes_owned}"

        lua = generate_visit_script(
            place_id=place_id,
            user_id=user_id,
            username=username,
            character_appearance=appearance,
            base_url=base_url,
            chat_mode=(user.get("chat_mode") if user else "safe") or "safe",
            allow_drop_accessories=allow_drop,
            emotes_menu=emotes_menu,
            emotes_owned=emotes_owned,
        )
        return Response(lua, status=200, mimetype="text/plain; charset=utf-8")

    # Engine telemetry / auxiliary endpoints (strict 200 OK required by RBX::Http)
    @app.route("/Game/MachineConfiguration.ashx", methods=["GET", "POST"])
    @app.route("/game/machineconfiguration.ashx", methods=["GET", "POST"])
    def machine_configuration():
        return Response("OK", status=200, mimetype="text/plain")

    @app.route("/Error/Dmp.ashx", methods=["GET", "POST"])
    @app.route("/error/dmp.ashx", methods=["GET", "POST"])
    def error_dmp():
        return Response("OK", status=200, mimetype="text/plain")

    @app.route("/Error/ReportDialog.aspx")
    @app.route("/error/reportdialog.aspx")
    def error_report_dialog():
        dmp_url = f"{get_portal_base_url()}/Error/Dmp.ashx"
        html = (
            "<!DOCTYPE html><html><head><title>Crash Report</title>"
            "<style>body{font-family:Verdana,Arial,sans-serif;font-size:11px;margin:12px;background:#F4F7FA;}"
            ".btn{font-family:Verdana,Arial,sans-serif;font-size:11px;font-weight:bold;padding:4px 10px;"
            "border:1px solid #6E99C9;background:#E3ECF6;cursor:pointer;margin-right:6px;}</style></head><body>"
            "<input type='hidden' id='DialogResult' value='0' />"
            "<p style='margin:0 0 10px 0;'><strong>A previous crash log was found.</strong></p>"
            "<button class='btn' onclick='sendReport()'>Send</button>"
            "<button class='btn' onclick='dismissReport()'>Don&#39;t Send</button>"
            "<script>"
            f"var dmpUrl='{dmp_url}';"
            "function sendReport(){"
            "try{if(window.external&&window.external.UploadCrashLogs)window.external.UploadCrashLogs(dmpUrl);}catch(e){}"
            "document.getElementById('DialogResult').value='1';window.close();}"
            "function dismissReport(){"
            "try{if(window.external&&window.external.DeleteCrashLogs)window.external.DeleteCrashLogs();}catch(e){}"
            "window.close();}"
            "</script></body></html>"
        )
        return Response(html, status=200, mimetype="text/html")

    @app.route("/AbuseReport/InGameChat.aspx")
    @app.route("/abusereport/ingamechat.aspx")
    def abuse_report_dialog():
        html = (
            "<!DOCTYPE html><html><head><title>Report Abuse</title>"
            "<style>body{font-family:Verdana,Arial,sans-serif;font-size:11px;margin:12px;background:#F4F7FA;}"
            ".btn{font-family:Verdana,Arial,sans-serif;font-size:11px;font-weight:bold;padding:4px 10px;"
            "border:1px solid #6E99C9;background:#E3ECF6;cursor:pointer;}</style></head><body>"
            "<p style='margin:0 0 8px 0;'><strong>Report Abuse</strong></p>"
            "<button class='btn' onclick='window.close()'>Close</button>"
            "</body></html>"
        )
        return Response(html, status=200, mimetype="text/html")

    @app.route("/AbuseReport/InGameChatHandler.ashx", methods=["GET", "POST"])
    def abuse_report():
        return Response("OK", status=200, mimetype="text/plain")

    @app.route("/Game/Help.aspx")
    @app.route("/game/help.aspx")
    def game_help():
        return Response(
            "<html><head><title>Help</title></head>"
            "<body style='font-family:Verdana,Arial,sans-serif;font-size:12px;'>"
            "<h3>Controls</h3>"
            "<ul><li><b>W/A/S/D</b>: Move</li>"
            "<li><b>Space</b>: Jump</li>"
            "<li><b>Right Mouse Drag</b>: Rotate Camera</li>"
            "<li><b>I / O</b>: Zoom</li>"
            "<li><b>/</b>: Chat</li></ul></body></html>",
            status=200,
            mimetype="text/html",
        )

    # =========================================================================
    # OpenRBX Studio: Toolbox, Publish/Upload & Start Page (PROTOCOL_SPEC §7)
    # =========================================================================

    @app.route("/IDE/ClientToolbox.aspx", methods=["GET", "POST"])
    @app.route("/ide/clienttoolbox.aspx", methods=["GET", "POST"])
    def studio_toolbox():
        upload_error = None
        if request.method == "POST":
            if not g.user:
                return redirect(url_for("login", next=request.full_path))
            name = (request.form.get("name") or "").strip()
            cat = (request.form.get("category") or "Models").strip()
            rbxm_xml, err = parse_uploaded_rbxl(request.files.get("rbxm_file"))
            if not name:
                upload_error = "Model name required."
            elif err or not rbxm_xml:
                upload_error = err or "Valid .rbxm XML file required."
            else:
                create_model(name=name, description="", creator_id=g.user["id"], rbxm_content=rbxm_xml, category=cat)
                return redirect(url_for("studio_toolbox"))

        category = (request.args.get("Category") or request.args.get("category") or "").strip()
        if category == "MyModels" and g.user:
            models = list_models(creator_id=g.user["id"])
        elif category and not category.isdigit():
            models = list_models(category=category)
        else:
            models = list_models()

        return render_template(
            "studio_toolbox.html",
            models=models,
            category=category,
            upload_error=upload_error,
        )

    @app.route("/IDE/Upload.aspx")
    @app.route("/ide/upload.aspx")
    @app.route("/Game/Upload.aspx")
    @app.route("/game/upload.aspx")
    def studio_upload_dialog():
        user_places = get_places_by_creator(g.user["id"]) if g.user else []
        target_place = None
        raw_pid = (request.args.get("placeId") or request.args.get("placeid") or "").strip()
        if g.user and raw_pid.isdigit():
            cand = get_place(int(raw_pid))
            if cand and int(cand["creator_id"]) == int(g.user["id"]):
                target_place = cand
        upload_token = make_upload_token(g.user["id"]) if g.user else ""
        return render_template(
            "studio_upload.html",
            user_places=user_places,
            target_place=target_place,
            upload_token=upload_token,
        )

    @app.route("/UI/Save.aspx")
    @app.route("/ui/save.aspx")
    def studio_save_dialog():
        upload_token = make_upload_token(g.user["id"]) if g.user else ""
        return render_template("studio_save_model.html", upload_token=upload_token)

    @app.route("/api/assets/upload", methods=["POST"])
    def api_assets_upload():
        """Upload a compiled .rbxm asset (e.g. Ventus Studio Animation) and return its reusable Asset ID."""
        if not check_rate_limit("asset_upload", 20, 300):
            return jsonify({"ok": False, "error": "Too many uploads. Please wait a few minutes."}), 429

        data = request.get_json(silent=True) or {}
        name = (data.get("name") or request.args.get("name") or "Untitled Animation").strip()[:80]
        desc = (data.get("description") or request.args.get("description") or "").strip()[:500]
        category = (data.get("category") or request.args.get("category") or "Animations").strip()[:40]
        rbxm = data.get("rbxm") or ""
        if not rbxm and request.data and not data:
            rbxm = request.data.decode("utf-8", errors="replace")

        user_id = verify_upload_token(request.args.get("token") or data.get("token") or "")
        if not user_id and g.user:
            user_id = g.user["id"]
        if not user_id:
            username = (data.get("username") or "").strip()
            password = data.get("password") or ""
            if username and password:
                u = authenticate_user(username, password)
                if not u:
                    return jsonify({"ok": False, "error": "Invalid Ventus username or password."}), 401
                if get_active_ban(u):
                    return jsonify({"ok": False, "error": "Account is banned."}), 403
                user_id = u["id"]
        if not user_id:
            return jsonify({"ok": False, "error": "Authentication required."}), 401

        if not rbxm or "<roblox" not in rbxm[:1024].lower():
            return jsonify({"ok": False, "error": "Invalid .rbxm XML payload."}), 400
        if len(rbxm.encode("utf-8")) > 2 * 1024 * 1024:
            return jsonify({"ok": False, "error": "Asset exceeds 2 MB limit."}), 400

        model = create_model(
            name=name or "Untitled Animation",
            description=desc,
            creator_id=user_id,
            rbxm_content=rbxm,
            category=category or "Animations",
        )
        asset_id = MODEL_ASSET_ID_OFFSET + int(model["id"])
        base_url = get_portal_base_url()
        asset_url = f"{base_url}/Asset/?id={asset_id}"
        ven_uri = f"venassetid://{asset_id}"
        lua_snippet = (
            f'local anim = game:GetObjects("{ven_uri}")[1]\n'
            f"anim.Parent = character"
        )
        return jsonify(
            {
                "ok": True,
                "model_id": int(model["id"]),
                "asset_id": asset_id,
                "venasset_uri": ven_uri,
                "asset_url": asset_url,
                "lua_snippet": lua_snippet,
            }
        )

    @app.route("/Data/Upload.ashx", methods=["POST"])
    @app.route("/data/upload.ashx", methods=["POST"])
    def studio_data_upload():
        """Handle gzip or raw RBXL/RBXM POST from Studio window.external.Write().Upload(url)."""
        # Auth via signed query token (WebView2 <-> libcurl bridge) or session cookie
        user_id = verify_upload_token(request.args.get("token") or "")
        if not user_id and g.user:
            user_id = g.user["id"]
        if not user_id:
            return Response("Unauthorized", status=401, mimetype="text/plain")

        raw = request.get_data()
        if not raw:
            return Response("Empty body", status=400, mimetype="text/plain")

        encoding = (request.headers.get("Content-Encoding") or "").lower()
        if "gzip" in encoding or raw[:2] == b"\x1f\x8b":
            try:
                raw = gzip.decompress(raw)
            except Exception:
                return Response("Invalid gzip payload", status=400, mimetype="text/plain")

        try:
            xml_text = raw.decode("utf-8-sig")
        except UnicodeDecodeError:
            xml_text = raw.decode("latin-1", errors="replace")

        if "<roblox" not in xml_text[:1024].lower():
            return Response("Invalid RBX XML", status=400, mimetype="text/plain")

        upload_type = (request.args.get("type") or "Place").strip().lower()
        if upload_type in ("hat", "accessory"):
            name = (request.args.get("name") or f"Untitled {upload_type.title()}").strip()
            desc = (request.args.get("description") or "").strip()
            item = create_catalog_item(
                creator_id=user_id,
                name=name,
                item_type=upload_type,
                description=desc,
                rbxm_content=xml_text,
                is_public=True,
            )
            return Response(str(item["id"]), status=200, mimetype="text/plain")

        if upload_type == "model":
            name = (request.args.get("name") or "Untitled Model").strip()
            desc = (request.args.get("description") or "").strip()
            cat = (request.args.get("category") or "Models").strip()
            model = create_model(name=name, description=desc, creator_id=user_id, rbxm_content=xml_text, category=cat)
            return Response(str(model["id"]), status=200, mimetype="text/plain")

        place_id_raw = (request.args.get("placeId") or request.args.get("assetid") or "").strip()
        if upload_type == "place" and place_id_raw.isdigit():
            pid = int(place_id_raw)
            place = get_place(pid)
            if not place:
                return Response("Place not found", status=404, mimetype="text/plain")
            if place["creator_id"] != user_id:
                return Response("Forbidden", status=403, mimetype="text/plain")
            update_place_rbxl(pid, xml_text)
            WebServiceBridge.invalidate_place_cache(pid)
            existing = get_active_job_for_place(pid)
            if existing:
                try:
                    get_bridge().close_job(existing["job_id"])
                except WebServiceError:
                    pass
                remove_active_job(existing["job_id"])
            return Response("OK", status=200, mimetype="text/plain")

        # NewPlace
        name = (request.args.get("name") or "Untitled Place").strip()
        desc = (request.args.get("description") or "").strip()
        place = create_place(name=name, description=desc, creator_id=user_id, max_players=12, rbxl_content=xml_text)
        return Response(str(place["id"]), status=200, mimetype="text/plain")

    @app.route("/Game/Edit.ashx")
    @app.route("/game/edit.ashx")
    def game_edit_ashx():
        place_raw = request.args.get("placeId") or request.args.get("placeid") or ""
        if not place_raw.isdigit():
            abort(400)
        place_id = int(place_raw)
        place = get_place(place_id)
        if not place:
            abort(404)
        base_url = get_portal_base_url()
        place_url = f"{base_url}/Asset/?id={place_id}"
        lua = f'game:Load("{place_url}")\n'
        return Response(lua, status=200, mimetype="text/plain; charset=utf-8")

    @app.route("/IDE/Start.aspx")
    @app.route("/ide/start.aspx")
    @app.route("/Start.aspx")
    @app.route("/start.aspx")
    def studio_start_page():
        my_places = get_places_by_creator(g.user["id"]) if g.user else []
        return render_template(
            "studio_start.html",
            my_places=my_places,
            places=list_places()[:6],
            base_url=get_portal_base_url(),
        )

    # =========================================================================
    # Windows Native Launch Helpers (.reg & AppSettings.xml)
    # =========================================================================

    @app.route("/install/ventus-player.reg")
    @app.route("/install/openrbx-player.reg")
    def download_registry_script():
        exe_path = (request.args.get("exe") or str(PortalConfig.PLAYER_EXE_PATH)).strip()
        if exe_path.startswith("/"):
            exe_path = r"C:\OpenRBX\build\Ventus.exe"
        escaped_exe = exe_path.replace("\\", "\\\\").replace('"', '\\"')
        base_url = get_portal_base_url().replace("\\", "\\\\").replace('"', '\\"')

        reg_content = (
            "Windows Registry Editor Version 5.00\r\n"
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player]\r\n"
            '@="URL:Ventus Protocol"\r\n'
            '"URL Protocol"=""\r\n'
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player\\DefaultIcon]\r\n"
            f'@="\\"{escaped_exe}\\",0"\r\n'
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player\\shell]\r\n"
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player\\shell\\open]\r\n"
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player\\shell\\open\\command]\r\n"
            f'@="\\"{escaped_exe}\\" \\"%1\\""\r\n'
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\Ventus]\r\n"
            '"SkipTrustCheck"=dword:00000001\r\n'
            f'"BaseUrl"="{base_url}"\r\n'
            "\r\n"
            "[HKEY_CURRENT_USER\\Software\\OpenRBX]\r\n"
            '"SkipTrustCheck"=dword:00000001\r\n'
            f'"BaseUrl"="{base_url}"\r\n'
        )
        return Response(
            reg_content,
            status=200,
            mimetype="application/octet-stream",
            headers={"Content-Disposition": 'attachment; filename="ventus-player.reg"'},
        )

    @app.route("/install/roblox-player.reg")
    def legacy_registry_redirect():
        return redirect(url_for("download_registry_script", **request.args), code=302)

    @app.route("/install/AppSettings.xml")
    def download_app_settings():
        base_url = get_portal_base_url()
        xml_content = (
            "<Settings>\r\n"
            f"\t<BaseUrl>{base_url}</BaseUrl>\r\n"
            "\t<ContentFolder>content</ContentFolder>\r\n"
            "\t<SilentCrashReport>false</SilentCrashReport>\r\n"
            "</Settings>\r\n"
        )
        return Response(
            xml_content,
            status=200,
            mimetype="application/xml",
            headers={"Content-Disposition": 'attachment; filename="AppSettings.xml"'},
        )

    return app
