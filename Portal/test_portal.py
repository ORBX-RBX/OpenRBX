"""Self-test suite for Ventus 2007 Portal and WebService bridge."""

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
ALT_PNG = TINY_PNG + b"ALT"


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

    def get_csrf_headers(client) -> dict:
        resp = client.get("/")
        m = re.search(r'<meta name="csrf-token" content="([^"]+)"', resp.data.decode("utf-8"))
        assert m, "Missing csrf-token meta tag"
        return {"X-CSRF-Token": m.group(1)}

    # 1. Clean start: 0 users, 0 places, custom logo served
    assert count_users() == 0, f"Expected 0 users, got {count_users()}"
    assert len(list_places()) == 0, f"Expected 0 places, got {len(list_places())}"

    logo_resp = c.get("/static/logo.png")
    assert logo_resp.status_code == 200 and logo_resp.data[:8] == b"\x89PNG\r\n\x1a\n"

    for path in [
        "/",
        "/games",
        "/people",
        "/news",
        "/help",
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

    home_resp = c.get("/")
    assert home_resp.headers.get("X-Content-Type-Options") == "nosniff"
    assert home_resp.headers.get("X-Frame-Options") == "SAMEORIGIN"
    assert home_resp.headers.get("Referrer-Policy") == "strict-origin-when-cross-origin"
    home_html = home_resp.data.decode("utf-8")
    assert 'id="Navigation"' in home_html and "/static/logo.png" in home_html
    assert "Ventus - Home" in home_html
    for fake in ("Crossroads", "Builderman", "Telamon", "roblox2007"):
        assert fake not in home_html, f"Found stale fake seed text on /: {fake}"

    # Security checks: CSRF required on POST, GET /logout rejected, short password rejected
    assert c.post("/register", data={"username": "NoCsrf", "password": "secret123", "confirm": "secret123"}).status_code == 403
    assert c.get("/logout").status_code == 405
    h1 = get_csrf_headers(c)
    short_pw = c.post("/register", data={"username": "ShortPw", "password": "1234", "confirm": "1234"}, headers=h1)
    assert short_pw.status_code == 200 and b"at least 8 characters" in short_pw.data

    # 2. Registration & session cookie
    r = c.post(
        "/register",
        data={"username": "TestBloxxer", "password": "secret123", "confirm": "secret123"},
        headers=h1,
        follow_redirects=False,
    )
    assert r.status_code == 302
    assert ".ROBLOSECURITY=" in r.headers.get("Set-Cookie", "")

    # Open Redirect check on /login and /status
    c_redir = app.test_client()
    h_redir = get_csrf_headers(c_redir)
    r_redir = c_redir.post(
        "/login?next=https://evil.example/phish",
        data={"username": "TestBloxxer", "password": "secret123"},
        headers=h_redir,
        follow_redirects=False,
    )
    assert r_redir.status_code == 302 and r_redir.headers.get("Location") == "/"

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
        headers=h1,
    )
    assert r.status_code == 200

    # 4. Create Place without thumbnail -> offline serves clean static SVG (no procedural PNG)
    r = c.post(
        "/create",
        data={"name": "Blank Baseplate", "description": "Test", "max_players": "10"},
        headers=h1,
        follow_redirects=False,
    )
    assert r.status_code == 302 and "/place/1" in r.headers.get("Location", "")
    no_img_resp = c.get("/thumbs/place/1.png")
    assert no_img_resp.status_code == 200 and no_img_resp.mimetype == "image/svg+xml"
    assert b"No Image" in no_img_resp.data

    # Spoofed non-image thumbnail with image/png MIME must be rejected
    r_bad_thumb = c.post(
        "/create",
        data={
            "name": "Bad Thumb",
            "description": "Test",
            "max_players": "10",
            "thumbnail": (io.BytesIO(b"<html>not a png</html>"), "fake.png", "image/png"),
        },
        content_type="multipart/form-data",
        headers=h1,
    )
    assert r_bad_thumb.status_code == 200 and b"Invalid thumbnail format" in r_bad_thumb.data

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
        headers=h1,
        follow_redirects=False,
    )
    assert r.status_code == 302 and "/place/2" in r.headers.get("Location", "")
    assert b"UploadedCustomPart" in c.get("/Asset/?id=2").data
    real_thumb = c.get("/thumbs/place/2.png")
    assert real_thumb.status_code == 200 and real_thumb.data == TINY_PNG
    assert "no-store" in real_thumb.headers.get("Cache-Control", "")
    old_place_html = c.get("/place/2").data.decode("utf-8")
    m_old_pv = re.search(r"/thumbs/place/2\.png\?v=(\d+)", old_place_html)
    assert m_old_pv, "Missing versioned place thumbnail URL"
    r_edit_place = c.post(
        "/place/2/edit",
        data={
            "name": "Uploaded Map",
            "description": "Updated thumbnail",
            "max_players": "12",
            "allow_drop_accessories": "1",
            "thumbnail": (io.BytesIO(ALT_PNG), "thumb2.png"),
        },
        content_type="multipart/form-data",
        headers=h1,
        follow_redirects=False,
    )
    assert r_edit_place.status_code == 302 and "/place/2" in r_edit_place.headers.get("Location", "")
    edited_thumb = c.get("/thumbs/place/2.png")
    assert edited_thumb.status_code == 200 and edited_thumb.data == ALT_PNG
    assert "no-store" in edited_thumb.headers.get("Cache-Control", "")
    new_place_html = c.get("/place/2").data.decode("utf-8")
    m_new_pv = re.search(r"/thumbs/place/2\.png\?v=(\d+)", new_place_html)
    assert m_new_pv and m_new_pv.group(1) != m_old_pv.group(1), "Place thumbnail URL did not change after edit"

    # Catalog item thumbnail changes are served immediately with a fresh versioned URL
    r_item = c.post(
        "/catalog/create",
        data={
            "item_type": "tshirt",
            "name": "Thumb Test Shirt",
            "description": "Initial",
            "is_public": "1",
            "texture_file": (io.BytesIO(TINY_PNG), "texture.png"),
            "thumbnail": (io.BytesIO(ALT_PNG), "item_thumb.png"),
        },
        content_type="multipart/form-data",
        headers=h1,
        follow_redirects=False,
    )
    assert r_item.status_code == 302, f"Catalog create -> {r_item.status_code}"
    item_id = int(r_item.headers["Location"].rstrip("/").split("/")[-1])
    item_thumb = c.get(f"/thumbs/item/{item_id}.png")
    assert item_thumb.status_code == 200 and item_thumb.data == ALT_PNG
    assert "no-store" in item_thumb.headers.get("Cache-Control", "")
    old_item_html = c.get(f"/item/{item_id}").data.decode("utf-8")
    m_old_iv = re.search(rf"/thumbs/item/{item_id}\.png\?v=(\d+)", old_item_html)
    assert m_old_iv, "Missing versioned item thumbnail URL"
    r_edit_item = c.post(
        f"/item/{item_id}/edit",
        data={
            "name": "Thumb Test Shirt",
            "description": "Updated",
            "is_public": "1",
            "thumbnail": (io.BytesIO(TINY_PNG), "item_thumb2.png"),
        },
        content_type="multipart/form-data",
        headers=h1,
        follow_redirects=False,
    )
    assert r_edit_item.status_code == 302 and f"/item/{item_id}" in r_edit_item.headers.get("Location", "")
    edited_item_thumb = c.get(f"/thumbs/item/{item_id}.png")
    assert edited_item_thumb.status_code == 200 and edited_item_thumb.data == TINY_PNG
    assert "no-store" in edited_item_thumb.headers.get("Cache-Control", "")
    new_item_html = c.get(f"/item/{item_id}").data.decode("utf-8")
    m_new_iv = re.search(rf"/thumbs/item/{item_id}\.png\?v=(\d+)", new_item_html)
    assert m_new_iv and m_new_iv.group(1) != m_old_iv.group(1), "Item thumbnail URL did not change after edit"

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
    assert c.post("/place/2/delete", headers=h1, follow_redirects=False).status_code == 302
    assert c.get("/place/2").status_code == 404

    # 7. Play -> ventus-player: URI -> Negotiate.ashx -> authenticated Join.ashx
    r = c.post("/api/play/1", headers=h1)
    assert r.status_code == 200
    data = r.get_json()
    assert data["ok"] and data["launch_url"].startswith("ventus-player:1+launchmode:play+gameinfo:")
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
    assert "file://" in join_lua and "bodycolors_1.rbxm" in join_lua
    for forbidden in ("GetService", "task.wait", "WaitForChild", ":Connect(function"):
        assert forbidden not in join_lua

    # Visit.ashx runs on the client and keeps HTTP appearance URLs
    visit_lua = c2.get("/Game/Visit.ashx?placeId=1").data.decode("utf-8")
    assert "/Asset/BodyColors.ashx?userId=1" in visit_lua and "file://" not in visit_lua
    assert 'game:Load("' in visit_lua and "/Asset/?id=1" in visit_lua

    # Studio Test Solo/Server omit placeId after loading the local test copy;
    # the generated scripts must not overwrite that document via game:Load.
    studio_visit_lua = c2.get("/Game/Visit.ashx").data.decode("utf-8")
    assert "game:Load(" not in studio_visit_lua
    assert "/Asset/BodyColors.ashx?userId=1" in studio_visit_lua

    # GameServer.ashx wraps player:LoadCharacter() in pcall with fallback
    gs_lua = c2.get("/Game/GameServer.ashx?placeId=1&port=53640").data.decode("utf-8")
    assert 'game:Load("' in gs_lua and "/Asset/?id=1" in gs_lua
    assert "pcall(function() player:LoadCharacter() end)" in gs_lua
    assert 'player.CharacterAppearance = ""' in gs_lua
    studio_gs_lua = c2.get("/Game/GameServer.ashx").data.decode("utf-8")
    assert "game:Load(" not in studio_gs_lua
    assert "ns:Start(53640, 20)" in studio_gs_lua

    # Studio 1/2-player tests join the local test server, not a production job,
    # with distinct synthetic identities that never collide with Guest/session users.
    # The second player's legacy port=4344 must also resolve to the local default.
    old_game_host = PortalConfig.GAME_SERVER_HOST
    PortalConfig.GAME_SERVER_HOST = "203.0.113.9"
    try:
        studio_cases = (
            ("/Game/Join.ashx?studioPlayer=1", "Player1", 1000000001),
            ("/Game/Join.ashx?studioPlayer=2", "Player2", 1000000002),
            ("/Game/Join.ashx", "Player1", 1000000001),
            ("/Game/Join.ashx?UserID=0&port=4344", "Player2", 1000000002),
        )
        seen_ids = set()
        for url, expected_name, expected_id in studio_cases:
            studio_join_lua = c2.get(url).data.decode("utf-8")
            assert f'player.Name = "{expected_name}"' in studio_join_lua
            assert f"players:CreateLocalPlayer({expected_id})" in studio_join_lua
            assert 'nc:Connect("127.0.0.1", 53640, 0, 20)' in studio_join_lua
            assert "file://" not in studio_join_lua
            assert f"/Asset/BodyColors.ashx?userId={expected_id}" in studio_join_lua
            assert "TestBloxxer" not in studio_join_lua and 'player.Name = "Guest"' not in studio_join_lua
            seen_ids.add(expected_id)
        assert seen_ids == {1000000001, 1000000002}
    finally:
        PortalConfig.GAME_SERVER_HOST = old_game_host

    # 8. Valid CRLF ventus-player.reg (always Windows path, never Linux /opt/ path)
    reg_resp = c.get("/install/ventus-player.reg")
    assert reg_resp.status_code == 200
    assert reg_resp.data.startswith(b"Windows Registry Editor Version 5.00\r\n\r\n")
    assert b"[HKEY_CURRENT_USER\\Software\\Classes\\ventus-player]\r\n" in reg_resp.data
    assert b"[HKEY_CURRENT_USER\\Software\\Ventus]\r\n" in reg_resp.data
    assert b'"URL Protocol"=""\r\n' in reg_resp.data
    assert b"C:\\\\OpenRBX\\\\build\\\\Ventus.exe" in reg_resp.data
    assert b"/opt/" not in reg_resp.data
    assert b"roblox-player" not in reg_resp.data
    assert c.get("/install/roblox-player.reg", follow_redirects=False).status_code == 302

    # 9. Social features: People, Friends, Messages, Comments, Favorites, Status, Games Search
    c_u2 = app.test_client()
    h2 = get_csrf_headers(c_u2)
    r = c_u2.post(
        "/register",
        data={"username": "SecondPlayer", "password": "secret123", "confirm": "secret123"},
        headers=h2,
        follow_redirects=False,
    )
    assert r.status_code == 302

    # People directory & search
    people_html = c_u2.get("/people?q=TestBloxxer").data.decode("utf-8")
    people_body = people_html.split('<div id="Body">', 1)[1]
    assert "TestBloxxer" in people_body and "SecondPlayer" not in people_body

    # Status update & Profile wall comment (also check Open Redirect rejection on /status)
    r_st_redir = c.post("/status", data={"status_text": "Building a castle!", "next": "//evil.example"}, headers=h1, follow_redirects=False)
    assert r_st_redir.status_code == 302 and r_st_redir.headers.get("Location") == "/"
    assert b"Building a castle!" in c.get("/").data

    # Friend request -> accept -> list -> remove
    assert c_u2.post("/friends/add/1", headers=h2, follow_redirects=True).status_code == 200
    friends_u1 = c.get("/friends").data.decode("utf-8")
    assert "SecondPlayer" in friends_u1
    assert c.post("/friends/accept/2", headers=h1, follow_redirects=True).status_code == 200
    assert "SecondPlayer" in c.get("/user/1").data.decode("utf-8")
    assert "Building a castle!" in c_u2.get("/").data.decode("utf-8")

    # Private message: SecondPlayer -> TestBloxxer
    r = c_u2.post(
        "/messages/compose",
        data={"to": "TestBloxxer", "subject": "Hello Ventus", "body": "Wanna play?"},
        headers=h2,
        follow_redirects=False,
    )
    assert r.status_code == 302
    inbox_html = c.get("/messages").data.decode("utf-8")
    assert "Hello Ventus" in inbox_html
    msg_detail = c.get("/messages/1").data.decode("utf-8")
    assert "Wanna play?" in msg_detail
    assert c.post("/messages/1/delete", headers=h1, follow_redirects=False).status_code == 302
    assert "Hello Ventus" not in c.get("/messages").data.decode("utf-8")

    # Place favorite + comments + games search/sort
    assert c_u2.post("/place/1/favorite", headers=h2, follow_redirects=True).status_code == 200
    assert c_u2.post("/place/1/comment", data={"body": "Awesome place!"}, headers=h2, follow_redirects=True).status_code == 200
    place_html = c_u2.get("/place/1").data.decode("utf-8")
    assert "Awesome place!" in place_html and "Favorites:</strong> 1" in place_html
    assert "Blank Baseplate" in c_u2.get("/games?q=Blank&sort=favorites").data.decode("utf-8")
    assert c_u2.post("/user/1/comment", data={"body": "Cool avatar!"}, headers=h2, follow_redirects=True).status_code == 200
    assert "Cool avatar!" in c.get("/user/1").data.decode("utf-8")

    # 10. In-Game presence & Follow / Join Game API
    from database import save_active_job, set_user_in_game
    save_active_job("job-follow-test", 1, "127.0.0.1", 53645)
    set_user_in_game(1, 1, "job-follow-test")
    prof_ig = c_u2.get("/user/1").data.decode("utf-8")
    assert "Online: Playing" in prof_ig and "Blank Baseplate" in prof_ig and "Join Game" in prof_ig
    r_fol = c_u2.post("/api/follow/1", headers=h2)
    assert r_fol.status_code == 200
    fol_data = r_fol.get_json()
    assert fol_data["ok"] and "job-follow-test" in fol_data["launch_url"] and "53645" in fol_data["launch_url"]

    # 11. Multi-language (i18n) support: Korean auto-detect & /lang/ko switch
    c_ko = app.test_client()
    ko_html = c_ko.get("/", headers={"Accept-Language": "ko-KR,ko;q=0.9"}).data.decode("utf-8")
    assert "마이 Ventus" in ko_html and "게임" in ko_html and "새소식" in ko_html
    r_ja = c_ko.get("/lang/ja?next=/games", follow_redirects=False)
    assert r_ja.status_code == 302 and r_ja.headers.get("Location") == "/games"
    ja_html = c_ko.get("/games").data.decode("utf-8")
    assert "ゲーム" in ja_html

    # Remove friend
    assert c.post("/friends/remove/2", headers=h1, follow_redirects=True).status_code == 200
    assert "Building a castle!" not in c_u2.get("/").data.decode("utf-8")

    if test_db.exists():
        test_db.unlink()
    print("[PASS] All Ventus Flask, social, Studio Toolbox/Upload, ventus-player: URI & 2007 Lua tests passed.")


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
