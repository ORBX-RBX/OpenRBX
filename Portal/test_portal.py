"""Self-test suite for OpenRBX 2007 Revival Portal and WebService bridge."""

import base64
import gzip
import io
import re
import subprocess
import sys
import time
import urllib.parse
from pathlib import Path

PORTAL_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(PORTAL_DIR))

from config import PortalConfig
from database import count_users, list_places
from places_xml import generate_baseplate_xml
from webservice_bridge import WebServiceBridge

# Minimal valid 1x1 PNG for thumbnail upload tests
TINY_PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
)


def run_flask_tests() -> None:
    test_db = PORTAL_DIR / "test_portal.db"
    if test_db.exists():
        test_db.unlink()
    PortalConfig.DB_PATH = test_db
    # Point to an unused port during offline Flask unit test so fallback paths are exercised
    PortalConfig.WEBSERVICE_URL = "http://127.0.0.1:64998"

    from app import create_app

    app = create_app()
    c = app.test_client()

    # 1. Clean start: 0 users, 0 places, custom logo served
    assert count_users() == 0, f"Expected 0 users, got {count_users()}"
    assert len(list_places()) == 0, f"Expected 0 places, got {len(list_places())}"

    logo_resp = c.get("/static/logo.png")
    assert logo_resp.status_code == 200 and logo_resp.data[:8] == b"\x89PNG\r\n\x1a\n"

    for path in [
        "/",
        "/games",
        "/login",
        "/register",
        "/install",
        "/api/status",
        "/IDE/ClientToolbox.aspx",
        "/IDE/Start.aspx",
        "/Error/ReportDialog.aspx",
        "/AbuseReport/InGameChat.aspx",
        "/Game/Help.aspx",
    ]:
        r = c.get(path)
        assert r.status_code == 200, f"{path} -> {r.status_code}"

    home_html = c.get("/").data.decode("utf-8")
    assert 'id="NavBar"' in home_html and "/static/logo.png" in home_html
    for fake in ("Crossroads", "Builderman", "Telamon", "roblox2007"):
        assert fake not in home_html, f"Found stale fake seed text on /: {fake}"

    # 2. Registration & session cookie
    r = c.post(
        "/register",
        data={"username": "TestBloxxer", "password": "secret123", "confirm": "secret123"},
        follow_redirects=False,
    )
    assert r.status_code == 302
    assert ".ROBLOSECURITY=" in r.headers.get("Set-Cookie", "")

    # 3. Character customization
    r = c.post(
        "/character",
        data={
            "head_color": "21",
            "torso_color": "26",
            "left_arm_color": "21",
            "right_arm_color": "21",
            "left_leg_color": "23",
            "right_leg_color": "23",
            "tshirt_id": "101",
        },
    )
    assert r.status_code == 200 and b"Saved." in r.data

    # 4. Create Place without thumbnail -> offline serves clean static SVG (no procedural PNG)
    r = c.post(
        "/create",
        data={"name": "Blank Baseplate", "description": "Test", "max_players": "10"},
        follow_redirects=False,
    )
    assert r.status_code == 302 and "/place/1" in r.headers.get("Location", "")
    no_img_resp = c.get("/thumbs/place/1.png")
    assert no_img_resp.status_code == 200 and no_img_resp.mimetype == "image/svg+xml"
    assert b"No Image" in no_img_resp.data

    # 5. Create Place WITH real uploaded PNG thumbnail & custom .rbxl
    custom_rbxl = generate_baseplate_xml().replace("Baseplate", "UploadedCustomPart")
    r = c.post(
        "/create",
        data={
            "name": "Uploaded Map",
            "description": "With real thumb",
            "max_players": "12",
            "rbxl_file": (io.BytesIO(custom_rbxl.encode("utf-8")), "custom.rbxl"),
            "thumbnail": (io.BytesIO(TINY_PNG), "thumb.png"),
        },
        content_type="multipart/form-data",
        follow_redirects=False,
    )
    assert r.status_code == 302 and "/place/2" in r.headers.get("Location", "")
    assert b"UploadedCustomPart" in c.get("/Asset/?id=2").data
    real_thumb = c.get("/thumbs/place/2.png")
    assert real_thumb.status_code == 200 and real_thumb.data == TINY_PNG

    # 6. Studio Upload Dialog + gzip POST /Data/Upload.ashx (Place overwrite, NewPlace, Model)
    up_html = c.get("/IDE/Upload.aspx").data.decode("utf-8")
    assert "window.external.Write()" in up_html
    m = re.search(r'var uploadToken = "([^"]+)"', up_html)
    assert m, "Missing uploadToken in /IDE/Upload.aspx"
    upload_token = m.group(1)

    # Fresh unauthenticated client simulating libcurl (no WebView2 cookie) using query token + gzip
    c_studio = app.test_client()
    studio_rbxl = custom_rbxl.replace("UploadedCustomPart", "StudioPublishedPart")
    gz_rbxl = gzip.compress(studio_rbxl.encode("utf-8"))
    r_pub = c_studio.post(
        f"/Data/Upload.ashx?type=Place&placeId=2&token={urllib.parse.quote(upload_token)}",
        data=gz_rbxl,
        headers={"Content-Encoding": "gzip", "User-Agent": "Roblox"},
    )
    assert r_pub.status_code == 200, f"Studio Place upload -> {r_pub.status_code} {r_pub.data}"
    assert b"StudioPublishedPart" in c.get("/Asset/?id=2").data

    # Studio Save Model dialog + gzip POST model -> appears in Toolbox & served at /Asset/?id=100001
    save_html = c.get("/UI/Save.aspx?type=Model").data.decode("utf-8")
    assert "window.external.WriteSelection()" in save_html
    model_xml = '<roblox version="4"><External>null</External><Item class="Model"><Properties><string name="Name">BrickHouse</string></Properties></Item></roblox>'
    r_mod = c_studio.post(
        f"/Data/Upload.ashx?type=Model&name=BrickHouse&category=Buildings&token={urllib.parse.quote(upload_token)}",
        data=gzip.compress(model_xml.encode("utf-8")),
        headers={"Content-Encoding": "gzip", "User-Agent": "Roblox"},
    )
    assert r_mod.status_code == 200 and r_mod.data == b"1", f"Model upload -> {r_mod.status_code} {r_mod.data}"
    tb_html = c.get("/IDE/ClientToolbox.aspx").data.decode("utf-8")
    assert "BrickHouse" in tb_html and "window.external.Insert" in tb_html
    assert b"BrickHouse" in c.get("/Asset/?id=100001").data

    # Delete place #2
    assert c.post("/place/2/delete", follow_redirects=False).status_code == 302
    assert c.get("/place/2").status_code == 404

    # 7. Play -> openrbx-player: URI -> Negotiate.ashx -> authenticated Join.ashx
    r = c.post("/api/play/1")
    assert r.status_code == 200
    data = r.get_json()
    assert data["ok"] and data["launch_url"].startswith("openrbx-player:1+launchmode:play+gameinfo:")
    ticket = data["ticket"]

    c2 = app.test_client()
    r_neg = c2.get(
        f"/Login/Negotiate.ashx?suggest={urllib.parse.quote(ticket)}",
        headers={"RBXAuthenticationNegotiation": "127.0.0.1"},
    )
    assert r_neg.status_code == 200 and r_neg.data == b"OK"
    assert ".ROBLOSECURITY=" in r_neg.headers.get("Set-Cookie", "")
    assert c2.get(f"/Login/Negotiate.ashx?suggest={urllib.parse.quote(ticket)}").status_code == 401

    join_lua = c2.get("/Game/Join.ashx?placeId=1&port=53640").data.decode("utf-8")
    assert 'player.Name = "TestBloxxer"' in join_lua
    assert 'game:service("NetworkClient")' in join_lua and ":connect(" in join_lua
    # When USE_LOCAL_WEBSERVICE_FILES=True (default), Join.ashx uses local file:// RBXM paths
    assert "file://" in join_lua and "bodycolors_1.rbxm" in join_lua and "tshirt_101.rbxm" in join_lua
    assert (PortalConfig.PLACES_DIR / "bodycolors_1.rbxm").is_file()
    assert (PortalConfig.PLACES_DIR / "tshirt_101.rbxm").is_file()
    for forbidden in ("GetService", "task.wait", "WaitForChild", ":Connect(function"):
        assert forbidden not in join_lua

    # Visit.ashx runs on the client and keeps HTTP appearance URLs
    visit_lua = c2.get("/Game/Visit.ashx?placeId=1").data.decode("utf-8")
    assert "/Asset/BodyColors.ashx?userId=1" in visit_lua and "file://" not in visit_lua

    # GameServer.ashx wraps player:LoadCharacter() in pcall with fallback
    gs_lua = c2.get("/Game/GameServer.ashx?placeId=1&port=53640").data.decode("utf-8")
    assert "pcall(function() player:LoadCharacter() end)" in gs_lua
    assert 'player.CharacterAppearance = ""' in gs_lua

    # 8. Valid CRLF openrbx-player.reg (always Windows path, never Linux /opt/ path)
    reg_resp = c.get("/install/openrbx-player.reg")
    assert reg_resp.status_code == 200
    assert reg_resp.data.startswith(b"Windows Registry Editor Version 5.00\r\n\r\n")
    assert b"[HKEY_CURRENT_USER\\Software\\Classes\\openrbx-player]\r\n" in reg_resp.data
    assert b'"URL Protocol"=""\r\n' in reg_resp.data
    assert b"C:\\\\OpenRBX\\\\build\\\\OpenRBXPlayer.exe" in reg_resp.data
    assert b"/opt/" not in reg_resp.data
    assert b"roblox-player" not in reg_resp.data
    assert c.get("/install/roblox-player.reg", follow_redirects=False).status_code == 302

    if test_db.exists():
        test_db.unlink()
    print("[PASS] All Flask, logo, real thumbnail, Studio Toolbox/Upload (gzip), openrbx-player: URI & 2007 Lua tests passed.")


def run_webservice_tests() -> None:
    ws_exe = Path(r"c:\OpenRBX\build\WebService.exe")
    if not ws_exe.is_file():
        print("[SKIP] WebService.exe not found.")
        return

    ws_proc = subprocess.Popen(
        [str(ws_exe), "--host", "127.0.0.1", "--port", "64989", "--content", r"c:\OpenRBX\build\content"],
        cwd=str(ws_exe.parent),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    try:
        bridge = WebServiceBridge("http://127.0.0.1:64989")
        for _ in range(30):
            if bridge.is_online():
                break
            time.sleep(0.2)

        st = bridge.get_status()
        assert st["version"] == "0.3.676.0", st

        res = bridge.open_job("selftest-1", "return 2 + 2", name="TestOpen", timeout=60.0)
        assert res in ([4], [4.0]), res

        thumb_res = bridge.batch_job(
            "selftest-thumb",
            'return game:service("ThumbnailGenerator"):Click("PNG", 160, 120, false)',
            name="TestThumb",
            timeout=30.0,
        )
        png = base64.b64decode(thumb_res[0])
        assert png[:8] == b"\x89PNG\r\n\x1a\n"

        bridge.close_job("selftest-1")
        assert "selftest-1" not in bridge.list_jobs()
        print(f"[PASS] Live WebService.exe integration tests passed (v{st['version']}, thumb={len(png)} bytes PNG).")
    finally:
        ws_proc.terminate()
        try:
            ws_proc.wait(timeout=5)
        except Exception:
            ws_proc.kill()


if __name__ == "__main__":
    run_flask_tests()
    run_webservice_tests()
