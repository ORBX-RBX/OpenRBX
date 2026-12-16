"""SQLite database layer with zero external setup (starts completely clean: 0 users, 0 places)."""

import hashlib
import hmac
import secrets
import sqlite3
import time
from contextlib import contextmanager
from pathlib import Path
from typing import Any, Dict, Iterator, List, Optional, Tuple

from config import PortalConfig

# Classic 2007 T-Shirts mapped to local textures in c:\OpenRBX\build\content\textures\
# Asset IDs 100..107 are ShirtGraphic RBXM items; 200..207 are their PNG textures.
CLASSIC_TSHIRTS: List[Dict[str, Any]] = [
    {"id": 100, "texture_id": 200, "name": "ROBLOX Classic Logo", "texture_file": "textures/shirtlogo.png"},
    {"id": 101, "texture_id": 201, "name": "Linked Sword", "texture_file": "textures/Sword128.png"},
    {"id": 102, "texture_id": 202, "name": "Timebomb", "texture_file": "textures/Bomb.png"},
    {"id": 103, "texture_id": 203, "name": "Rocket Launcher", "texture_file": "textures/Rocket.png"},
    {"id": 104, "texture_id": 204, "name": "Superball", "texture_file": "textures/Superball.png"},
    {"id": 105, "texture_id": 205, "name": "Paintball Gun", "texture_file": "textures/PaintballIcon.png"},
    {"id": 106, "texture_id": 206, "name": "Halloween Pumpkin", "texture_file": "textures/HalloweenPumpkin.png"},
    {"id": 107, "texture_id": 207, "name": "Halloween Skull", "texture_file": "textures/HalloweenSkull.png"},
]

TSHIRT_BY_ID: Dict[int, Dict[str, Any]] = {t["id"]: t for t in CLASSIC_TSHIRTS}
TSHIRT_BY_TEXTURE_ID: Dict[int, Dict[str, Any]] = {t["texture_id"]: t for t in CLASSIC_TSHIRTS}


def hash_password(password: str) -> str:
    salt = secrets.token_hex(16)
    dk = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt.encode("utf-8"), 120_000)
    return f"pbkdf2_sha256${salt}${dk.hex()}"


def verify_password(password: str, stored_hash: str) -> bool:
    try:
        scheme, salt, hex_digest = stored_hash.split("$", 2)
        if scheme != "pbkdf2_sha256":
            return False
        dk = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt.encode("utf-8"), 120_000)
        return hmac.compare_digest(dk.hex(), hex_digest)
    except Exception:
        return False


def get_connection(db_path: Optional[Path] = None) -> sqlite3.Connection:
    path = db_path or PortalConfig.DB_PATH
    path.parent.mkdir(parents=True, exist_ok=True)
    conn = sqlite3.connect(str(path), timeout=15.0)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA foreign_keys = ON")
    return conn


@contextmanager
def db_session(db_path: Optional[Path] = None) -> Iterator[sqlite3.Connection]:
    conn = get_connection(db_path)
    try:
        yield conn
        conn.commit()
    except Exception:
        conn.rollback()
        raise
    finally:
        conn.close()


def init_db(db_path: Optional[Path] = None) -> None:
    """Create tables if missing. Starts completely clean with 0 users and 0 places."""
    with db_session(db_path) as conn:
        conn.executescript(
            """
            CREATE TABLE IF NOT EXISTS users (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                username TEXT NOT NULL UNIQUE COLLATE NOCASE,
                password_hash TEXT NOT NULL,
                blurb TEXT NOT NULL DEFAULT '',
                created_at INTEGER NOT NULL,
                head_color INTEGER NOT NULL DEFAULT 24,
                torso_color INTEGER NOT NULL DEFAULT 23,
                left_arm_color INTEGER NOT NULL DEFAULT 24,
                right_arm_color INTEGER NOT NULL DEFAULT 24,
                left_leg_color INTEGER NOT NULL DEFAULT 119,
                right_leg_color INTEGER NOT NULL DEFAULT 119,
                tshirt_id INTEGER DEFAULT NULL
            );

            CREATE TABLE IF NOT EXISTS sessions (
                token TEXT PRIMARY KEY,
                user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                created_at INTEGER NOT NULL,
                expires_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS auth_tickets (
                ticket TEXT PRIMARY KEY,
                user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                place_id INTEGER NOT NULL,
                job_id TEXT NOT NULL DEFAULT '',
                created_at INTEGER NOT NULL,
                expires_at INTEGER NOT NULL,
                used INTEGER NOT NULL DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS places (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                description TEXT NOT NULL DEFAULT '',
                creator_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                max_players INTEGER NOT NULL DEFAULT 12,
                visits INTEGER NOT NULL DEFAULT 0,
                rbxl_content TEXT DEFAULT NULL,
                thumbnail_data BLOB DEFAULT NULL,
                thumbnail_mime TEXT DEFAULT NULL,
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS models (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                description TEXT NOT NULL DEFAULT '',
                creator_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                category TEXT NOT NULL DEFAULT 'Models',
                rbxm_content TEXT NOT NULL,
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS active_jobs (
                job_id TEXT PRIMARY KEY,
                place_id INTEGER NOT NULL REFERENCES places(id) ON DELETE CASCADE,
                host TEXT NOT NULL,
                port INTEGER NOT NULL,
                status TEXT NOT NULL DEFAULT 'running',
                created_at INTEGER NOT NULL,
                last_touched_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS catalog_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                creator_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                name TEXT NOT NULL,
                description TEXT NOT NULL DEFAULT '',
                item_type TEXT NOT NULL,
                texture_blob BLOB DEFAULT NULL,
                texture_mime TEXT DEFAULT NULL,
                mesh_blob BLOB DEFAULT NULL,
                rbxm_content TEXT DEFAULT NULL,
                thumbnail_data BLOB DEFAULT NULL,
                thumbnail_mime TEXT DEFAULT NULL,
                primary_color INTEGER NOT NULL DEFAULT 23,
                secondary_color INTEGER NOT NULL DEFAULT 23,
                tertiary_color INTEGER NOT NULL DEFAULT 23,
                attachment_part TEXT NOT NULL DEFAULT 'Head',
                is_public INTEGER NOT NULL DEFAULT 1,
                sales INTEGER NOT NULL DEFAULT 0,
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS user_inventory (
                user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                item_id INTEGER NOT NULL REFERENCES catalog_items(id) ON DELETE CASCADE,
                acquired_at INTEGER NOT NULL,
                PRIMARY KEY (user_id, item_id)
            );

            CREATE TABLE IF NOT EXISTS user_equipped (
                user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                item_id INTEGER NOT NULL REFERENCES catalog_items(id) ON DELETE CASCADE,
                slot TEXT NOT NULL,
                PRIMARY KEY (user_id, slot)
            );

            CREATE TABLE IF NOT EXISTS place_visit_dedup (
                visitor_key TEXT NOT NULL,
                place_id INTEGER NOT NULL REFERENCES places(id) ON DELETE CASCADE,
                visited_at INTEGER NOT NULL,
                PRIMARY KEY (visitor_key, place_id)
            );
            """
        )

        # Safe schema migrations for existing databases (preserves all user/place data)
        cols = {r[1] for r in conn.execute("PRAGMA table_info(places)").fetchall()}
        if "rbxl_content" not in cols:
            conn.execute("ALTER TABLE places ADD COLUMN rbxl_content TEXT DEFAULT NULL")
        if "thumbnail_data" not in cols:
            conn.execute("ALTER TABLE places ADD COLUMN thumbnail_data BLOB DEFAULT NULL")
        if "thumbnail_mime" not in cols:
            conn.execute("ALTER TABLE places ADD COLUMN thumbnail_mime TEXT DEFAULT NULL")

        ucols = {r[1] for r in conn.execute("PRAGMA table_info(users)").fetchall()}
        if "is_admin" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN is_admin INTEGER NOT NULL DEFAULT 0")
        if "is_banned" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN is_banned INTEGER NOT NULL DEFAULT 0")
        if "ban_reason" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN ban_reason TEXT NOT NULL DEFAULT ''")
        if "banned_at" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN banned_at INTEGER DEFAULT NULL")
        if "banned_until" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN banned_until INTEGER DEFAULT NULL")


# --- User & Session Helpers ---

def create_user(username: str, password: str, blurb: str = "") -> Optional[Dict[str, Any]]:
    now = int(time.time())
    try:
        with db_session() as conn:
            cur = conn.execute(
                """
                INSERT INTO users (username, password_hash, blurb, created_at)
                VALUES (?, ?, ?, ?)
                """,
                (username, hash_password(password), blurb, now),
            )
            uid = cur.lastrowid
            row = conn.execute("SELECT * FROM users WHERE id = ?", (uid,)).fetchone()
            return dict(row) if row else None
    except sqlite3.IntegrityError:
        return None


def authenticate_user(username: str, password: str) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            "SELECT * FROM users WHERE username = ? COLLATE NOCASE", (username,)
        ).fetchone()
        if row and verify_password(password, row["password_hash"]):
            return dict(row)
        return None


def get_user_by_id(user_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute("SELECT * FROM users WHERE id = ?", (int(user_id),)).fetchone()
        return dict(row) if row else None


def get_user_by_username(username: str) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            "SELECT * FROM users WHERE username = ? COLLATE NOCASE", (username,)
        ).fetchone()
        return dict(row) if row else None


def count_users() -> int:
    with db_session() as conn:
        return int(conn.execute("SELECT COUNT(*) FROM users").fetchone()[0])


def update_user_appearance(
    user_id: int,
    head_color: int,
    torso_color: int,
    left_arm_color: int,
    right_arm_color: int,
    left_leg_color: int,
    right_leg_color: int,
    tshirt_id: Optional[int],
) -> None:
    with db_session() as conn:
        conn.execute(
            """
            UPDATE users
            SET head_color = ?, torso_color = ?, left_arm_color = ?,
                right_arm_color = ?, left_leg_color = ?, right_leg_color = ?,
                tshirt_id = ?
            WHERE id = ?
            """,
            (
                int(head_color),
                int(torso_color),
                int(left_arm_color),
                int(right_arm_color),
                int(left_leg_color),
                int(right_leg_color),
                int(tshirt_id) if tshirt_id is not None else None,
                int(user_id),
            ),
        )


def update_user_blurb(user_id: int, blurb: str) -> None:
    with db_session() as conn:
        conn.execute("UPDATE users SET blurb = ? WHERE id = ?", (blurb[:400], int(user_id)))


def create_session(user_id: int) -> str:
    token = secrets.token_urlsafe(32)
    now = int(time.time())
    expires = now + PortalConfig.SESSION_TTL_SECONDS
    with db_session() as conn:
        conn.execute(
            "INSERT INTO sessions (token, user_id, created_at, expires_at) VALUES (?, ?, ?, ?)",
            (token, int(user_id), now, expires),
        )
    return token


def get_user_by_session(token: Optional[str]) -> Optional[Dict[str, Any]]:
    if not token:
        return None
    now = int(time.time())
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT u.* FROM sessions s
            JOIN users u ON u.id = s.user_id
            WHERE s.token = ? AND s.expires_at > ?
            """,
            (token, now),
        ).fetchone()
        return dict(row) if row else None


def delete_session(token: Optional[str]) -> None:
    if not token:
        return
    with db_session() as conn:
        conn.execute("DELETE FROM sessions WHERE token = ?", (token,))


# --- One-time Auth Tickets (/Login/Negotiate.ashx) ---

def create_auth_ticket(user_id: int, place_id: int, job_id: str = "") -> str:
    ticket = secrets.token_urlsafe(24)
    now = int(time.time())
    expires = now + PortalConfig.TICKET_TTL_SECONDS
    with db_session() as conn:
        conn.execute(
            """
            INSERT INTO auth_tickets (ticket, user_id, place_id, job_id, created_at, expires_at, used)
            VALUES (?, ?, ?, ?, ?, ?, 0)
            """,
            (ticket, int(user_id), int(place_id), job_id, now, expires),
        )
    return ticket


def consume_auth_ticket(ticket: str) -> Optional[Dict[str, Any]]:
    """Atomically validate and mark a one-time auth ticket as used."""
    if not ticket:
        return None
    now = int(time.time())
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT * FROM auth_tickets
            WHERE ticket = ? AND used = 0 AND expires_at > ?
            """,
            (ticket, now),
        ).fetchone()
        if not row:
            return None
        cur = conn.execute(
            "UPDATE auth_tickets SET used = 1 WHERE ticket = ? AND used = 0",
            (ticket,),
        )
        if cur.rowcount != 1:
            return None
        return dict(row)


# --- Places & Active Jobs ---

def create_place(
    name: str,
    description: str,
    creator_id: int,
    max_players: int = 12,
    rbxl_content: Optional[str] = None,
    thumbnail_data: Optional[bytes] = None,
    thumbnail_mime: Optional[str] = None,
) -> Dict[str, Any]:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO places (
                name, description, creator_id, max_players, visits,
                rbxl_content, thumbnail_data, thumbnail_mime, created_at, updated_at
            )
            VALUES (?, ?, ?, ?, 0, ?, ?, ?, ?, ?)
            """,
            (
                name[:60],
                description[:500],
                int(creator_id),
                max(1, min(32, int(max_players))),
                rbxl_content,
                thumbnail_data,
                thumbnail_mime,
                now,
                now,
            ),
        )
        pid = cur.lastrowid
        row = conn.execute(
            """
            SELECT p.*, u.username AS creator_name
            FROM places p
            JOIN users u ON u.id = p.creator_id
            WHERE p.id = ?
            """,
            (pid,),
        ).fetchone()
        return dict(row)


def update_place(
    place_id: int,
    name: str,
    description: str,
    max_players: int = 12,
    rbxl_content: Optional[str] = None,
    thumbnail_data: Optional[bytes] = None,
    thumbnail_mime: Optional[str] = None,
) -> None:
    now = int(time.time())
    with db_session() as conn:
        fields = ["name = ?", "description = ?", "max_players = ?", "updated_at = ?"]
        params: List[Any] = [name[:60], description[:500], max(1, min(32, int(max_players))), now]
        if rbxl_content is not None:
            fields.append("rbxl_content = ?")
            params.append(rbxl_content)
        if thumbnail_data is not None:
            fields.append("thumbnail_data = ?")
            fields.append("thumbnail_mime = ?")
            params.append(thumbnail_data)
            params.append(thumbnail_mime or "image/png")
        params.append(int(place_id))
        conn.execute(f"UPDATE places SET {', '.join(fields)} WHERE id = ?", params)


def update_place_rbxl(place_id: int, rbxl_content: str) -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            "UPDATE places SET rbxl_content = ?, updated_at = ? WHERE id = ?",
            (rbxl_content, now, int(place_id)),
        )


def delete_place(place_id: int) -> None:
    with db_session() as conn:
        conn.execute("DELETE FROM places WHERE id = ?", (int(place_id),))


# --- Studio Models (Toolbox / Upload) ---

def create_model(
    name: str,
    description: str,
    creator_id: int,
    rbxm_content: str,
    category: str = "Models",
) -> Dict[str, Any]:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO models (name, description, creator_id, category, rbxm_content, created_at, updated_at)
            VALUES (?, ?, ?, ?, ?, ?, ?)
            """,
            (name[:60], description[:500], int(creator_id), category[:40], rbxm_content, now, now),
        )
        mid = cur.lastrowid
        row = conn.execute(
            """
            SELECT m.*, u.username AS creator_name
            FROM models m
            JOIN users u ON u.id = m.creator_id
            WHERE m.id = ?
            """,
            (mid,),
        ).fetchone()
        return dict(row)


def list_models(category: Optional[str] = None, creator_id: Optional[int] = None) -> List[Dict[str, Any]]:
    with db_session() as conn:
        clauses = []
        params: List[Any] = []
        if category:
            clauses.append("m.category = ? COLLATE NOCASE")
            params.append(category)
        if creator_id is not None:
            clauses.append("m.creator_id = ?")
            params.append(int(creator_id))
        where = f"WHERE {' AND '.join(clauses)}" if clauses else ""
        rows = conn.execute(
            f"""
            SELECT m.*, u.username AS creator_name
            FROM models m
            JOIN users u ON u.id = m.creator_id
            {where}
            ORDER BY m.id DESC
            """,
            params,
        ).fetchall()
        return [dict(r) for r in rows]


def get_model(model_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT m.*, u.username AS creator_name
            FROM models m
            JOIN users u ON u.id = m.creator_id
            WHERE m.id = ?
            """,
            (int(model_id),),
        ).fetchone()
        return dict(row) if row else None


def delete_model(model_id: int) -> None:
    with db_session() as conn:
        conn.execute("DELETE FROM models WHERE id = ?", (int(model_id),))


def list_places() -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT p.*, u.username AS creator_name
            FROM places p
            JOIN users u ON u.id = p.creator_id
            ORDER BY p.visits DESC, p.id DESC
            """
        ).fetchall()
        return [dict(r) for r in rows]


def get_place(place_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT p.*, u.username AS creator_name
            FROM places p
            JOIN users u ON u.id = p.creator_id
            WHERE p.id = ?
            """,
            (int(place_id),),
        ).fetchone()
        return dict(row) if row else None


def get_places_by_creator(creator_id: int) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT p.*, u.username AS creator_name
            FROM places p
            JOIN users u ON u.id = p.creator_id
            WHERE p.creator_id = ?
            ORDER BY p.id DESC
            """,
            (int(creator_id),),
        ).fetchall()
        return [dict(r) for r in rows]


def increment_place_visits(place_id: int) -> None:
    with db_session() as conn:
        conn.execute("UPDATE places SET visits = visits + 1 WHERE id = ?", (int(place_id),))


def record_real_place_visit(place_id: int, visitor_key: str, cooldown_seconds: int = 60) -> bool:
    """Count a real client join once per (visitor_key, place_id) within cooldown_seconds."""
    now = int(time.time())
    with db_session() as conn:
        exists = conn.execute("SELECT 1 FROM places WHERE id = ?", (int(place_id),)).fetchone()
        if not exists:
            return False
        row = conn.execute(
            "SELECT visited_at FROM place_visit_dedup WHERE visitor_key = ? AND place_id = ?",
            (visitor_key, int(place_id)),
        ).fetchone()
        if row and (now - int(row["visited_at"])) < cooldown_seconds:
            return False
        conn.execute(
            "INSERT OR REPLACE INTO place_visit_dedup (visitor_key, place_id, visited_at) VALUES (?, ?, ?)",
            (visitor_key, int(place_id), now),
        )
        conn.execute("UPDATE places SET visits = visits + 1 WHERE id = ?", (int(place_id),))
        return True


# --- Admin Helpers ---

def list_users() -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT id, username, blurb, created_at, is_admin, is_banned,
                   ban_reason, banned_at, banned_until
            FROM users
            ORDER BY id ASC
            """
        ).fetchall()
        return [dict(r) for r in rows]


def set_user_admin(user_id: int, is_admin: bool) -> bool:
    with db_session() as conn:
        cur = conn.execute(
            "UPDATE users SET is_admin = ? WHERE id = ?",
            (1 if is_admin else 0, int(user_id)),
        )
        return cur.rowcount == 1


def set_user_banned(
    user_id: int,
    is_banned: bool,
    reason: str = "",
    duration_hours: Optional[int] = None,
) -> bool:
    now = int(time.time())
    with db_session() as conn:
        if is_banned:
            clean_reason = (reason or "").strip()[:300] or "Violation of rules."
            banned_until = (
                now + int(duration_hours) * 3600
                if duration_hours is not None and int(duration_hours) > 0
                else None
            )
            cur = conn.execute(
                """
                UPDATE users
                SET is_banned = 1, ban_reason = ?, banned_at = ?, banned_until = ?
                WHERE id = ?
                """,
                (clean_reason, now, banned_until, int(user_id)),
            )
            conn.execute("DELETE FROM sessions WHERE user_id = ?", (int(user_id),))
            return cur.rowcount == 1
        else:
            cur = conn.execute(
                """
                UPDATE users
                SET is_banned = 0, ban_reason = '', banned_at = NULL, banned_until = NULL
                WHERE id = ?
                """,
                (int(user_id),),
            )
            return cur.rowcount == 1


def get_active_ban(user: Optional[Dict[str, Any]]) -> Optional[Dict[str, Any]]:
    """Return active ban info dict for user, auto-unbanning if temporary ban expired."""
    if not user or not user.get("is_banned"):
        return None
    now = int(time.time())
    banned_until = user.get("banned_until")
    if banned_until is not None and now >= int(banned_until):
        set_user_banned(int(user["id"]), False)
        return None

    reason = (user.get("ban_reason") or "").strip() or "Violation of rules."
    banned_at = user.get("banned_at")
    is_permanent = banned_until is None
    if is_permanent:
        remaining_text = "Permanent"
        title = "Account Deleted"
    else:
        rem = max(0, int(banned_until) - now)
        days, rem = divmod(rem, 86400)
        hours, rem = divmod(rem, 3600)
        mins = max(1, rem // 60)
        if days > 0:
            remaining_text = f"{days}d {hours}h remaining"
            title = f"Banned for {days} Day{'s' if days != 1 else ''}" if hours == 0 else "Account Suspended"
        elif hours > 0:
            remaining_text = f"{hours}h {mins}m remaining"
            title = "Account Suspended"
        else:
            remaining_text = f"{mins}m remaining"
            title = "Account Suspended"

    return {
        "title": title,
        "reason": reason,
        "banned_at": banned_at,
        "banned_until": banned_until,
        "is_permanent": is_permanent,
        "remaining_text": remaining_text,
    }


def admin_delete_place(place_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute("DELETE FROM places WHERE id = ?", (int(place_id),))
        return cur.rowcount == 1


def admin_delete_catalog_item(item_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute("DELETE FROM catalog_items WHERE id = ?", (int(item_id),))
        return cur.rowcount == 1


def admin_delete_model(model_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute("DELETE FROM models WHERE id = ?", (int(model_id),))
        return cur.rowcount == 1


def get_active_job_for_place(place_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT * FROM active_jobs
            WHERE place_id = ? AND status = 'running'
            ORDER BY last_touched_at DESC
            LIMIT 1
            """,
            (int(place_id),),
        ).fetchone()
        return dict(row) if row else None


def get_job_by_id(job_id: str) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute("SELECT * FROM active_jobs WHERE job_id = ?", (job_id,)).fetchone()
        return dict(row) if row else None


def save_active_job(job_id: str, place_id: int, host: str, port: int) -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            """
            INSERT OR REPLACE INTO active_jobs (job_id, place_id, host, port, status, created_at, last_touched_at)
            VALUES (?, ?, ?, ?, 'running', ?, ?)
            """,
            (job_id, int(place_id), host, int(port), now, now),
        )


def touch_active_job_record(job_id: str) -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            "UPDATE active_jobs SET last_touched_at = ? WHERE job_id = ?",
            (now, job_id),
        )


def remove_active_job(job_id: str) -> None:
    with db_session() as conn:
        conn.execute("DELETE FROM active_jobs WHERE job_id = ?", (job_id,))


def allocate_game_port() -> int:
    with db_session() as conn:
        used = {
            r[0]
            for r in conn.execute("SELECT port FROM active_jobs WHERE status = 'running'").fetchall()
        }
    for port in range(PortalConfig.GAME_SERVER_PORT_MIN, PortalConfig.GAME_SERVER_PORT_MAX + 1):
        if port not in used:
            return port
    return PortalConfig.GAME_SERVER_PORT_MIN


# --- Marketplace / Catalog & Avatar Equipment ---

CATALOG_ITEM_TYPES = ("hat", "tshirt", "shirt", "pants", "face", "accessory")
HAT_SLOTS = ("hat1", "hat2", "hat3")
SINGLE_SLOT_BY_TYPE = {
    "tshirt": "tshirt",
    "shirt": "shirt",
    "pants": "pants",
    "face": "face",
    "accessory": "accessory",
}


def create_catalog_item(
    creator_id: int,
    name: str,
    item_type: str,
    description: str = "",
    texture_blob: Optional[bytes] = None,
    texture_mime: Optional[str] = None,
    mesh_blob: Optional[bytes] = None,
    rbxm_content: Optional[str] = None,
    thumbnail_data: Optional[bytes] = None,
    thumbnail_mime: Optional[str] = None,
    primary_color: int = 23,
    secondary_color: int = 23,
    tertiary_color: int = 23,
    attachment_part: str = "Head",
    is_public: bool = True,
) -> Dict[str, Any]:
    now = int(time.time())
    itype = item_type if item_type in CATALOG_ITEM_TYPES else "tshirt"
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO catalog_items (
                creator_id, name, description, item_type,
                texture_blob, texture_mime, mesh_blob, rbxm_content,
                thumbnail_data, thumbnail_mime,
                primary_color, secondary_color, tertiary_color,
                attachment_part, is_public, sales, created_at, updated_at
            )
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?)
            """,
            (
                int(creator_id),
                name.strip()[:60],
                description.strip()[:500],
                itype,
                texture_blob,
                texture_mime,
                mesh_blob,
                rbxm_content,
                thumbnail_data,
                thumbnail_mime,
                int(primary_color),
                int(secondary_color),
                int(tertiary_color),
                attachment_part[:32] or "Head",
                1 if is_public else 0,
                now,
                now,
            ),
        )
        item_id = cur.lastrowid
        # Creator automatically owns their created item
        conn.execute(
            "INSERT OR IGNORE INTO user_inventory (user_id, item_id, acquired_at) VALUES (?, ?, ?)",
            (int(creator_id), int(item_id), now),
        )
        row = conn.execute(
            """
            SELECT c.*, u.username AS creator_name
            FROM catalog_items c
            JOIN users u ON u.id = c.creator_id
            WHERE c.id = ?
            """,
            (item_id,),
        ).fetchone()
        return dict(row)


def list_catalog_items(
    item_type: Optional[str] = None,
    query: str = "",
    creator_id: Optional[int] = None,
    include_private_for_user: Optional[int] = None,
) -> List[Dict[str, Any]]:
    sql = """
        SELECT c.id, c.creator_id, c.name, c.description, c.item_type,
               c.primary_color, c.secondary_color, c.tertiary_color,
               c.attachment_part, c.is_public, c.sales, c.created_at, c.updated_at,
               (c.thumbnail_data IS NOT NULL) AS has_thumbnail,
               (c.texture_blob IS NOT NULL) AS has_texture,
               u.username AS creator_name
        FROM catalog_items c
        JOIN users u ON u.id = c.creator_id
        WHERE 1=1
    """
    params: List[Any] = []
    if include_private_for_user is not None:
        sql += " AND (c.is_public = 1 OR c.creator_id = ?)"
        params.append(int(include_private_for_user))
    else:
        sql += " AND c.is_public = 1"
    if item_type and item_type in CATALOG_ITEM_TYPES:
        sql += " AND c.item_type = ?"
        params.append(item_type)
    if creator_id is not None:
        sql += " AND c.creator_id = ?"
        params.append(int(creator_id))
    if query and query.strip():
        like = f"%{query.strip()}%"
        sql += " AND (c.name LIKE ? OR c.description LIKE ? OR u.username LIKE ?)"
        params.extend([like, like, like])
    sql += " ORDER BY c.id DESC"
    with db_session() as conn:
        rows = conn.execute(sql, params).fetchall()
        return [dict(r) for r in rows]


def get_catalog_item(item_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT c.*, u.username AS creator_name
            FROM catalog_items c
            JOIN users u ON u.id = c.creator_id
            WHERE c.id = ?
            """,
            (int(item_id),),
        ).fetchone()
        return dict(row) if row else None


def update_catalog_item(
    item_id: int,
    creator_id: int,
    name: str,
    description: str,
    is_public: bool = True,
    thumbnail_data: Optional[bytes] = None,
    thumbnail_mime: Optional[str] = None,
) -> bool:
    now = int(time.time())
    with db_session() as conn:
        if thumbnail_data is not None:
            cur = conn.execute(
                """
                UPDATE catalog_items
                SET name = ?, description = ?, is_public = ?,
                    thumbnail_data = ?, thumbnail_mime = ?, updated_at = ?
                WHERE id = ? AND creator_id = ?
                """,
                (
                    name.strip()[:60],
                    description.strip()[:500],
                    1 if is_public else 0,
                    thumbnail_data,
                    thumbnail_mime,
                    now,
                    int(item_id),
                    int(creator_id),
                ),
            )
        else:
            cur = conn.execute(
                """
                UPDATE catalog_items
                SET name = ?, description = ?, is_public = ?, updated_at = ?
                WHERE id = ? AND creator_id = ?
                """,
                (
                    name.strip()[:60],
                    description.strip()[:500],
                    1 if is_public else 0,
                    now,
                    int(item_id),
                    int(creator_id),
                ),
            )
        return cur.rowcount == 1


def delete_catalog_item(item_id: int, creator_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute(
            "DELETE FROM catalog_items WHERE id = ? AND creator_id = ?",
            (int(item_id), int(creator_id)),
        )
        return cur.rowcount == 1


def user_owns_item(user_id: int, item_id: int) -> bool:
    with db_session() as conn:
        row = conn.execute(
            "SELECT 1 FROM user_inventory WHERE user_id = ? AND item_id = ?",
            (int(user_id), int(item_id)),
        ).fetchone()
        return row is not None


def acquire_catalog_item(user_id: int, item_id: int) -> Tuple[bool, str]:
    """Add a public catalog item to user_inventory (free ownership)."""
    now = int(time.time())
    with db_session() as conn:
        item = conn.execute(
            "SELECT id, creator_id, is_public FROM catalog_items WHERE id = ?",
            (int(item_id),),
        ).fetchone()
        if not item:
            return False, "Item not found."
        if not item["is_public"] and int(item["creator_id"]) != int(user_id):
            return False, "This item is private."
        already = conn.execute(
            "SELECT 1 FROM user_inventory WHERE user_id = ? AND item_id = ?",
            (int(user_id), int(item_id)),
        ).fetchone()
        if already:
            return True, "Already owned."

        conn.execute(
            "INSERT INTO user_inventory (user_id, item_id, acquired_at) VALUES (?, ?, ?)",
            (int(user_id), int(item_id), now),
        )
        conn.execute(
            "UPDATE catalog_items SET sales = sales + 1 WHERE id = ?",
            (int(item_id),),
        )
        return True, "Added to your inventory!"


def list_user_inventory(user_id: int, item_type: Optional[str] = None) -> List[Dict[str, Any]]:
    sql = """
        SELECT c.id, c.creator_id, c.name, c.description, c.item_type,
               c.primary_color, c.secondary_color, c.tertiary_color,
               c.attachment_part, c.is_public, c.sales, c.created_at,
               (c.thumbnail_data IS NOT NULL) AS has_thumbnail,
               (c.texture_blob IS NOT NULL) AS has_texture,
               u.username AS creator_name,
               inv.acquired_at
        FROM user_inventory inv
        JOIN catalog_items c ON c.id = inv.item_id
        JOIN users u ON u.id = c.creator_id
        WHERE inv.user_id = ?
    """
    params: List[Any] = [int(user_id)]
    if item_type and item_type in CATALOG_ITEM_TYPES:
        sql += " AND c.item_type = ?"
        params.append(item_type)
    sql += " ORDER BY inv.acquired_at DESC, c.id DESC"
    with db_session() as conn:
        rows = conn.execute(sql, params).fetchall()
        return [dict(r) for r in rows]


def get_user_equipped_items(user_id: int) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT e.slot, c.*, u.username AS creator_name
            FROM user_equipped e
            JOIN catalog_items c ON c.id = e.item_id
            JOIN users u ON u.id = c.creator_id
            WHERE e.user_id = ?
            ORDER BY CASE e.slot
                WHEN 'shirt' THEN 1
                WHEN 'pants' THEN 2
                WHEN 'tshirt' THEN 3
                WHEN 'face' THEN 4
                WHEN 'hat1' THEN 5
                WHEN 'hat2' THEN 6
                WHEN 'hat3' THEN 7
                WHEN 'accessory' THEN 8
                ELSE 9
            END
            """,
            (int(user_id),),
        ).fetchall()
        return [dict(r) for r in rows]


def equip_catalog_item(user_id: int, item_id: int) -> Tuple[bool, str]:
    with db_session() as conn:
        item = conn.execute(
            "SELECT id, item_type FROM catalog_items WHERE id = ?",
            (int(item_id),),
        ).fetchone()
        if not item:
            return False, "Item not found."
        owned = conn.execute(
            "SELECT 1 FROM user_inventory WHERE user_id = ? AND item_id = ?",
            (int(user_id), int(item_id)),
        ).fetchone()
        if not owned:
            return False, "You do not own this item."

        already = conn.execute(
            "SELECT slot FROM user_equipped WHERE user_id = ? AND item_id = ?",
            (int(user_id), int(item_id)),
        ).fetchone()
        if already:
            return True, already["slot"]

        itype = item["item_type"]
        if itype == "hat":
            used_slots = {
                r["slot"]
                for r in conn.execute(
                    "SELECT slot FROM user_equipped WHERE user_id = ? AND slot IN ('hat1', 'hat2', 'hat3')",
                    (int(user_id),),
                ).fetchall()
            }
            target_slot = next((s for s in HAT_SLOTS if s not in used_slots), "hat3")
        else:
            target_slot = SINGLE_SLOT_BY_TYPE.get(itype, "accessory")

        conn.execute(
            "INSERT OR REPLACE INTO user_equipped (user_id, item_id, slot) VALUES (?, ?, ?)",
            (int(user_id), int(item_id), target_slot),
        )
        return True, target_slot


def unequip_catalog_item(user_id: int, item_id: int) -> None:
    with db_session() as conn:
        conn.execute(
            "DELETE FROM user_equipped WHERE user_id = ? AND item_id = ?",
            (int(user_id), int(item_id)),
        )
