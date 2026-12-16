"""SQLite database layer with zero external setup (starts completely clean: 0 users, 0 places)."""

import hashlib
import hmac
import secrets
import sqlite3
import time
from contextlib import contextmanager
from pathlib import Path
from typing import Any, Dict, Iterator, List, Optional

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
