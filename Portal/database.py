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

# Classic 2007 T-Shirts mapped to local textures in build/content/textures/
# Asset IDs 100..107 are ShirtGraphic RBXM items; 200..207 are their PNG textures.
CLASSIC_TSHIRTS: List[Dict[str, Any]] = [
    {"id": 100, "texture_id": 200, "name": "Ventus Classic Logo", "texture_file": "textures/shirtlogo.png"},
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
                allow_drop_accessories INTEGER NOT NULL DEFAULT 1,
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
                attach_x REAL NOT NULL DEFAULT 0.0,
                attach_y REAL NOT NULL DEFAULT 0.0,
                attach_z REAL NOT NULL DEFAULT 0.0,
                attach_rx REAL NOT NULL DEFAULT 0.0,
                attach_ry REAL NOT NULL DEFAULT 0.0,
                attach_rz REAL NOT NULL DEFAULT 0.0,
                attach_sx REAL NOT NULL DEFAULT 1.0,
                attach_sy REAL NOT NULL DEFAULT 1.0,
                attach_sz REAL NOT NULL DEFAULT 1.0,
                emote_command TEXT NOT NULL DEFAULT '',
                source_model_id INTEGER DEFAULT NULL,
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

            CREATE TABLE IF NOT EXISTS friendships (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                requester_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                addressee_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                status TEXT NOT NULL DEFAULT 'pending',
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL,
                UNIQUE(requester_id, addressee_id)
            );

            CREATE TABLE IF NOT EXISTS messages (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                sender_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                recipient_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                subject TEXT NOT NULL,
                body TEXT NOT NULL,
                is_read INTEGER NOT NULL DEFAULT 0,
                deleted_by_sender INTEGER NOT NULL DEFAULT 0,
                deleted_by_recipient INTEGER NOT NULL DEFAULT 0,
                created_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS comments (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                target_type TEXT NOT NULL,
                target_id INTEGER NOT NULL,
                author_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                body TEXT NOT NULL,
                created_at INTEGER NOT NULL
            );

            CREATE INDEX IF NOT EXISTS idx_comments_target
                ON comments(target_type, target_id, created_at DESC);

            CREATE TABLE IF NOT EXISTS place_favorites (
                user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                place_id INTEGER NOT NULL REFERENCES places(id) ON DELETE CASCADE,
                created_at INTEGER NOT NULL,
                PRIMARY KEY (user_id, place_id)
            );

            CREATE TABLE IF NOT EXISTS news_posts (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                title TEXT NOT NULL,
                body TEXT NOT NULL,
                author_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                created_at INTEGER NOT NULL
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
        if "allow_drop_accessories" not in cols:
            conn.execute("ALTER TABLE places ADD COLUMN allow_drop_accessories INTEGER NOT NULL DEFAULT 1")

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
        if "status_text" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN status_text TEXT NOT NULL DEFAULT ''")
        if "status_updated_at" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN status_updated_at INTEGER DEFAULT NULL")
        if "last_seen_at" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN last_seen_at INTEGER DEFAULT NULL")
        if "current_place_id" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN current_place_id INTEGER DEFAULT NULL")
        if "current_job_id" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN current_job_id TEXT DEFAULT NULL")
        if "in_game_updated_at" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN in_game_updated_at INTEGER DEFAULT NULL")
        if "chat_mode" not in ucols:
            conn.execute("ALTER TABLE users ADD COLUMN chat_mode TEXT NOT NULL DEFAULT 'safe'")

        ccols = {r["name"] for r in conn.execute("PRAGMA table_info(catalog_items)").fetchall()}
        if "audio_blob" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN audio_blob BLOB DEFAULT NULL")
        if "audio_mime" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN audio_mime TEXT DEFAULT NULL")
        if "audio_ext" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN audio_ext TEXT DEFAULT NULL")
        if "attach_x" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN attach_x REAL NOT NULL DEFAULT 0.0")
        if "attach_y" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN attach_y REAL NOT NULL DEFAULT 0.0")
        if "attach_z" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN attach_z REAL NOT NULL DEFAULT 0.0")
        for rcol in ("attach_rx", "attach_ry", "attach_rz"):
            if rcol not in ccols:
                conn.execute(f"ALTER TABLE catalog_items ADD COLUMN {rcol} REAL NOT NULL DEFAULT 0.0")
        for scol in ("attach_sx", "attach_sy", "attach_sz"):
            if scol not in ccols:
                conn.execute(f"ALTER TABLE catalog_items ADD COLUMN {scol} REAL NOT NULL DEFAULT 1.0")
        if "emote_command" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN emote_command TEXT NOT NULL DEFAULT ''")
        if "source_model_id" not in ccols:
            conn.execute("ALTER TABLE catalog_items ADD COLUMN source_model_id INTEGER DEFAULT NULL")


# --- User & Session Helpers ---

DEFAULT_FRIEND_USERNAME = "Aeolus"
_FALLBACK_WELCOME_TEMPLATE = """Hey, {Username}! Welcome to Ventus!

It's great to have you here. And hey, I've already sent you a friend request, so you won't have to start your journey alone!

Ventus is a little corner of the internet where things took a slightly different turn after 2007. No fancy paywalls, no premium currencies, just games, creativity, and a community to enjoy.

**Here's a little something to get you started:**

- **Explore & Create:** Head over to Games to discover worlds made by other players, or open Ventus Studio and build something of your own.
- **Daily Rewards:** Log in every day to collect free points. Spend them on Shirts, Pants, and Emotes in the Catalog. Play more, earn badges, and level up along the way!
- **Your Own Style:** Customize your avatar and express yourself. Everything is free — no real-money shops, no pay-to-win.
- **Stay Comfortable:** If someone is bothering you, just use the local block option. Their chat will disappear, and their avatar will be reset to a classic Noob. Problem solved!

One small favor: respect other players. No hacking, doxxing, or anything that crosses the line.

If you run into bugs or need a hand, check out the Help page.

That's about it! Have fun exploring, make some friends, and enjoy your stay.

See you around!
— Aeolus"""


def _load_welcome_template(username: str) -> Tuple[str, str]:
    tpl_path = Path(__file__).resolve().parent / "welcome_template.txt"
    try:
        raw = tpl_path.read_text(encoding="utf-8") if tpl_path.is_file() else _FALLBACK_WELCOME_TEMPLATE
    except OSError:
        raw = _FALLBACK_WELCOME_TEMPLATE
    lines = raw.replace("\r\n", "\n").split("\n")
    subject_tpl = lines[0].strip() if lines else "Hey, {Username}! Welcome to Ventus!"
    body_lines = lines[1:]
    while body_lines and not body_lines[0].strip():
        body_lines.pop(0)
    body_tpl = "\n".join(body_lines).strip()
    subject = subject_tpl.replace("{Username}", username)
    body = body_tpl.replace("{Username}", username)
    return subject, body


def _apply_new_user_defaults(conn: sqlite3.Connection, new_user_id: int, username: str, now: int) -> None:
    aeolus = conn.execute(
        "SELECT id FROM users WHERE username = ? COLLATE NOCASE LIMIT 1",
        (DEFAULT_FRIEND_USERNAME,),
    ).fetchone()
    if not aeolus or int(aeolus["id"]) == int(new_user_id):
        return
    aeolus_id = int(aeolus["id"])
    existing = conn.execute(
        """
        SELECT id FROM friendships
        WHERE (requester_id = ? AND addressee_id = ?)
           OR (requester_id = ? AND addressee_id = ?)
        LIMIT 1
        """,
        (aeolus_id, int(new_user_id), int(new_user_id), aeolus_id),
    ).fetchone()
    if not existing:
        conn.execute(
            """
            INSERT INTO friendships (requester_id, addressee_id, status, created_at, updated_at)
            VALUES (?, ?, 'accepted', ?, ?)
            """,
            (aeolus_id, int(new_user_id), now, now),
        )
    subject, body = _load_welcome_template(username)
    if subject and body:
        conn.execute(
            """
            INSERT INTO messages (sender_id, recipient_id, subject, body, created_at)
            VALUES (?, ?, ?, ?, ?)
            """,
            (aeolus_id, int(new_user_id), subject[:120], body[:4000], now),
        )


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
            _apply_new_user_defaults(conn, uid, username, now)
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
    allow_drop_accessories: bool = True,
) -> Dict[str, Any]:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO places (
                name, description, creator_id, max_players, visits,
                rbxl_content, thumbnail_data, thumbnail_mime, allow_drop_accessories,
                created_at, updated_at
            )
            VALUES (?, ?, ?, ?, 0, ?, ?, ?, ?, ?, ?)
            """,
            (
                name[:60],
                description[:500],
                int(creator_id),
                max(1, min(32, int(max_players))),
                rbxl_content,
                thumbnail_data,
                thumbnail_mime,
                1 if allow_drop_accessories else 0,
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
    allow_drop_accessories: Optional[bool] = None,
) -> None:
    now = int(time.time())
    with db_session() as conn:
        fields = ["name = ?", "description = ?", "max_players = ?", "updated_at = MAX(?, updated_at + 1)"]
        params: List[Any] = [name[:60], description[:500], max(1, min(32, int(max_players))), now]
        if allow_drop_accessories is not None:
            fields.append("allow_drop_accessories = ?")
            params.append(1 if allow_drop_accessories else 0)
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
            "UPDATE places SET rbxl_content = ?, updated_at = MAX(?, updated_at + 1) WHERE id = ?",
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
                SET is_banned = 1, ban_reason = ?, banned_at = ?, banned_until = ?,
                    last_seen_at = 0, current_place_id = NULL, current_job_id = NULL, in_game_updated_at = NULL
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

AVATAR_CATALOG_TYPES = ("hat", "tshirt", "shirt", "pants", "face", "accessory", "emote")
DEV_ASSET_TYPES = ("animation", "audio")
CATALOG_ITEM_TYPES = AVATAR_CATALOG_TYPES + DEV_ASSET_TYPES
HAT_SLOTS = ("hat1", "hat2", "hat3")
EMOTE_SLOTS = tuple(f"emote{i}" for i in range(1, 9))
SINGLE_SLOT_BY_TYPE = {
    "tshirt": "tshirt",
    "shirt": "shirt",
    "pants": "pants",
    "face": "face",
}


def normalize_emote_command(raw: str, fallback_name: str = "") -> str:
    """Normalize an emote chat keyword to lowercase [a-z0-9_], max 24 chars."""
    import re
    cleaned = re.sub(r"[^a-z0-9_]", "", (raw or "").strip().lower().replace(" ", "_").replace("-", "_"))
    cleaned = re.sub(r"_+", "_", cleaned).strip("_")[:24]
    if cleaned:
        return cleaned
    slug = re.sub(r"[^a-z0-9_]", "", (fallback_name or "").strip().lower().replace(" ", "_").replace("-", "_"))
    slug = re.sub(r"_+", "_", slug).strip("_")[:24]
    return slug or "emote"


def create_catalog_item(
    creator_id: int,
    name: str,
    item_type: str,
    description: str = "",
    texture_blob: Optional[bytes] = None,
    texture_mime: Optional[str] = None,
    mesh_blob: Optional[bytes] = None,
    rbxm_content: Optional[str] = None,
    audio_blob: Optional[bytes] = None,
    audio_mime: Optional[str] = None,
    audio_ext: Optional[str] = None,
    thumbnail_data: Optional[bytes] = None,
    thumbnail_mime: Optional[str] = None,
    primary_color: int = 23,
    secondary_color: int = 23,
    tertiary_color: int = 23,
    attachment_part: str = "Head",
    attach_x: float = 0.0,
    attach_y: float = 0.0,
    attach_z: float = 0.0,
    attach_rx: float = 0.0,
    attach_ry: float = 0.0,
    attach_rz: float = 0.0,
    attach_sx: float = 1.0,
    attach_sy: float = 1.0,
    attach_sz: float = 1.0,
    emote_command: str = "",
    source_model_id: Optional[int] = None,
    is_public: bool = True,
) -> Dict[str, Any]:
    now = int(time.time())
    itype = item_type if item_type in CATALOG_ITEM_TYPES else "tshirt"
    clean_emote_cmd = normalize_emote_command(emote_command, name) if itype == "emote" else ""
    src_mid = int(source_model_id) if (itype == "emote" and source_model_id) else None
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO catalog_items (
                creator_id, name, description, item_type,
                texture_blob, texture_mime, mesh_blob, rbxm_content,
                audio_blob, audio_mime, audio_ext,
                thumbnail_data, thumbnail_mime,
                primary_color, secondary_color, tertiary_color,
                attachment_part, attach_x, attach_y, attach_z,
                attach_rx, attach_ry, attach_rz,
                attach_sx, attach_sy, attach_sz,
                emote_command, source_model_id,
                is_public, sales, created_at, updated_at
            )
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1, ?, ?)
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
                audio_blob,
                audio_mime,
                audio_ext,
                thumbnail_data,
                thumbnail_mime,
                int(primary_color),
                int(secondary_color),
                int(tertiary_color),
                attachment_part[:32] or "Head",
                float(attach_x),
                float(attach_y),
                float(attach_z),
                float(attach_rx),
                float(attach_ry),
                float(attach_rz),
                float(attach_sx),
                float(attach_sy),
                float(attach_sz),
                clean_emote_cmd,
                src_mid,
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
    exclude_types: Optional[Tuple[str, ...]] = None,
) -> List[Dict[str, Any]]:
    sql = """
        SELECT c.id, c.creator_id, c.name, c.description, c.item_type,
               c.primary_color, c.secondary_color, c.tertiary_color,
               c.attachment_part, c.attach_x, c.attach_y, c.attach_z,
               c.attach_rx, c.attach_ry, c.attach_rz,
               c.attach_sx, c.attach_sy, c.attach_sz,
               c.emote_command, c.source_model_id,
               c.is_public, c.sales, c.created_at, c.updated_at,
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
    elif exclude_types:
        clean_ex = [t for t in exclude_types if t in CATALOG_ITEM_TYPES]
        if clean_ex:
            placeholders = ", ".join("?" for _ in clean_ex)
            sql += f" AND c.item_type NOT IN ({placeholders})"
            params.extend(clean_ex)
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
    attachment_part: Optional[str] = None,
    attach_x: Optional[float] = None,
    attach_y: Optional[float] = None,
    attach_z: Optional[float] = None,
    attach_rx: Optional[float] = None,
    attach_ry: Optional[float] = None,
    attach_rz: Optional[float] = None,
    attach_sx: Optional[float] = None,
    attach_sy: Optional[float] = None,
    attach_sz: Optional[float] = None,
    emote_command: Optional[str] = None,
) -> bool:
    now = int(time.time())
    with db_session() as conn:
        fields = ["name = ?", "description = ?", "is_public = ?", "updated_at = MAX(?, updated_at + 1)"]
        params: List[Any] = [name.strip()[:60], description.strip()[:500], 1 if is_public else 0, now]
        if attachment_part is not None:
            fields.append("attachment_part = ?")
            params.append((attachment_part.strip() or "Head")[:32])
        if emote_command is not None:
            fields.append("emote_command = ?")
            params.append(normalize_emote_command(emote_command, name))
        for col, val in (
            ("attach_x", attach_x),
            ("attach_y", attach_y),
            ("attach_z", attach_z),
            ("attach_rx", attach_rx),
            ("attach_ry", attach_ry),
            ("attach_rz", attach_rz),
            ("attach_sx", attach_sx),
            ("attach_sy", attach_sy),
            ("attach_sz", attach_sz),
        ):
            if val is not None:
                fields.append(f"{col} = ?")
                params.append(float(val))
        if thumbnail_data is not None:
            fields.append("thumbnail_data = ?")
            fields.append("thumbnail_mime = ?")
            params.append(thumbnail_data)
            params.append(thumbnail_mime)
        params.extend([int(item_id), int(creator_id)])
        cur = conn.execute(
            f"UPDATE catalog_items SET {', '.join(fields)} WHERE id = ? AND creator_id = ?",
            params,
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
               c.attachment_part, c.emote_command, c.source_model_id, c.is_public, c.sales, c.created_at, c.updated_at,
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
            ORDER BY CASE
                WHEN e.slot = 'shirt' THEN 1
                WHEN e.slot = 'pants' THEN 2
                WHEN e.slot = 'tshirt' THEN 3
                WHEN e.slot = 'face' THEN 4
                WHEN e.slot LIKE 'hat%' THEN 5
                WHEN e.slot LIKE 'accessory%' THEN 6
                WHEN e.slot LIKE 'emote%' THEN 7
                ELSE 8
            END, e.rowid
            """,
            (int(user_id),),
        ).fetchall()
        return [dict(r) for r in rows]


def get_user_owned_emotes(user_id: int) -> List[Dict[str, Any]]:
    """Return all emotes owned by a user, along with their equipped slot (emote1..emote8) if equipped."""
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT c.id, c.name, c.emote_command, c.source_model_id,
                   e.slot
            FROM user_inventory inv
            JOIN catalog_items c ON c.id = inv.item_id
            LEFT JOIN user_equipped e ON e.user_id = inv.user_id AND e.item_id = inv.item_id AND e.slot LIKE 'emote%'
            WHERE inv.user_id = ? AND c.item_type = 'emote'
            ORDER BY CASE WHEN e.slot IS NOT NULL THEN 0 ELSE 1 END,
                     e.slot ASC,
                     c.id ASC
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
        if itype not in AVATAR_CATALOG_TYPES:
            return False, "Development assets cannot be equipped on your avatar."
        if itype == "emote":
            used_slots = {
                r["slot"]
                for r in conn.execute(
                    "SELECT slot FROM user_equipped WHERE user_id = ? AND slot LIKE 'emote%'",
                    (int(user_id),),
                ).fetchall()
            }
            target_slot = next((s for s in EMOTE_SLOTS if s not in used_slots), None)
            if not target_slot:
                return False, "You can equip up to 8 emotes at a time. Unequip one first."
        elif itype in ("hat", "accessory"):
            # Hats and accessories can be worn multiple at a time: allocate the first free numbered slot.
            prefix = itype
            used_slots = {
                r["slot"]
                for r in conn.execute(
                    "SELECT slot FROM user_equipped WHERE user_id = ? AND slot LIKE ?",
                    (int(user_id), f"{prefix}%"),
                ).fetchall()
            }
            n = 1
            while f"{prefix}{n}" in used_slots:
                n += 1
            target_slot = f"{prefix}{n}"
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


# --- Social, Presence, Friends, Messages, Comments & Favorites Helpers ---


def touch_user_last_seen(user_id: int) -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            "UPDATE users SET last_seen_at = ? WHERE id = ?",
            (now, int(user_id)),
        )


def clear_user_presence(user_id: int) -> None:
    with db_session() as conn:
        conn.execute(
            """
            UPDATE users
            SET last_seen_at = 0, current_place_id = NULL, current_job_id = NULL, in_game_updated_at = NULL
            WHERE id = ?
            """,
            (int(user_id),),
        )


def update_user_status(user_id: int, status_text: str) -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            "UPDATE users SET status_text = ?, status_updated_at = ? WHERE id = ?",
            (status_text[:140], now, int(user_id)),
        )


def update_user_chat_mode(user_id: int, chat_mode: str) -> str:
    mode = "none" if (chat_mode or "").strip().lower() == "none" else "safe"
    with db_session() as conn:
        conn.execute(
            "UPDATE users SET chat_mode = ? WHERE id = ?",
            (mode, int(user_id)),
        )
    return mode


def search_users(query: str = "", limit: int = 50, offset: int = 0) -> List[Dict[str, Any]]:
    q = query.strip()
    with db_session() as conn:
        if q:
            like_q = f"%{q}%"
            rows = conn.execute(
                """
                SELECT id, username, blurb, status_text, last_seen_at,
                       current_place_id, current_job_id, in_game_updated_at, created_at
                FROM users
                WHERE is_banned = 0 AND username LIKE ? COLLATE NOCASE
                ORDER BY COALESCE(in_game_updated_at, 0) DESC, COALESCE(last_seen_at, 0) DESC, id DESC
                LIMIT ? OFFSET ?
                """,
                (like_q, int(limit), int(offset)),
            ).fetchall()
        else:
            rows = conn.execute(
                """
                SELECT id, username, blurb, status_text, last_seen_at,
                       current_place_id, current_job_id, in_game_updated_at, created_at
                FROM users
                WHERE is_banned = 0
                ORDER BY COALESCE(in_game_updated_at, 0) DESC, COALESCE(last_seen_at, 0) DESC, id DESC
                LIMIT ? OFFSET ?
                """,
                (int(limit), int(offset)),
            ).fetchall()
        return [dict(r) for r in rows]



def get_friendship_status(user_a: int, user_b: int) -> Optional[Dict[str, Any]]:
    if int(user_a) == int(user_b):
        return None
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT * FROM friendships
            WHERE (requester_id = ? AND addressee_id = ?)
               OR (requester_id = ? AND addressee_id = ?)
            LIMIT 1
            """,
            (int(user_a), int(user_b), int(user_b), int(user_a)),
        ).fetchone()
        return dict(row) if row else None


def send_friend_request(requester_id: int, addressee_id: int) -> Tuple[bool, str]:
    req_id = int(requester_id)
    add_id = int(addressee_id)
    if req_id == add_id:
        return False, "You cannot add yourself as a friend."
    now = int(time.time())
    with db_session() as conn:
        target = conn.execute("SELECT id FROM users WHERE id = ?", (add_id,)).fetchone()
        if not target:
            return False, "User not found."
        existing = conn.execute(
            """
            SELECT * FROM friendships
            WHERE (requester_id = ? AND addressee_id = ?)
               OR (requester_id = ? AND addressee_id = ?)
            LIMIT 1
            """,
            (req_id, add_id, add_id, req_id),
        ).fetchone()
        if existing:
            if existing["status"] == "accepted":
                return False, "You are already friends."
            if int(existing["requester_id"]) == add_id:
                conn.execute(
                    "UPDATE friendships SET status = 'accepted', updated_at = ? WHERE id = ?",
                    (now, existing["id"]),
                )
                return True, "accepted"
            return False, "Friend request already sent."
        conn.execute(
            """
            INSERT INTO friendships (requester_id, addressee_id, status, created_at, updated_at)
            VALUES (?, ?, 'pending', ?, ?)
            """,
            (req_id, add_id, now, now),
        )
        return True, "pending"


def accept_friend_request(user_id: int, other_id: int) -> bool:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            """
            UPDATE friendships
            SET status = 'accepted', updated_at = ?
            WHERE requester_id = ? AND addressee_id = ? AND status = 'pending'
            """,
            (now, int(other_id), int(user_id)),
        )
        return cur.rowcount > 0


def remove_friendship(user_a: int, user_b: int) -> bool:
    with db_session() as conn:
        cur = conn.execute(
            """
            DELETE FROM friendships
            WHERE (requester_id = ? AND addressee_id = ?)
               OR (requester_id = ? AND addressee_id = ?)
            """,
            (int(user_a), int(user_b), int(user_b), int(user_a)),
        )
        return cur.rowcount > 0


def list_friends(user_id: int) -> List[Dict[str, Any]]:
    uid = int(user_id)
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT u.id, u.username, u.blurb, u.status_text, u.status_updated_at, u.last_seen_at,
                   u.current_place_id, u.current_job_id, u.in_game_updated_at,
                   f.updated_at AS friends_since
            FROM friendships f
            JOIN users u ON u.id = CASE
                WHEN f.requester_id = ? THEN f.addressee_id
                ELSE f.requester_id
            END
            WHERE (f.requester_id = ? OR f.addressee_id = ?)
              AND f.status = 'accepted'
              AND u.is_banned = 0
            ORDER BY COALESCE(u.last_seen_at, 0) DESC, u.username ASC
            """,
            (uid, uid, uid),
        ).fetchall()
        return [dict(r) for r in rows]



def list_incoming_friend_requests(user_id: int) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT u.id, u.username, u.last_seen_at, f.created_at AS requested_at
            FROM friendships f
            JOIN users u ON u.id = f.requester_id
            WHERE f.addressee_id = ? AND f.status = 'pending' AND u.is_banned = 0
            ORDER BY f.created_at DESC
            """,
            (int(user_id),),
        ).fetchall()
        return [dict(r) for r in rows]



def list_outgoing_friend_requests(user_id: int) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT u.id, u.username, u.last_seen_at, f.created_at AS requested_at
            FROM friendships f
            JOIN users u ON u.id = f.addressee_id
            WHERE f.requester_id = ? AND f.status = 'pending' AND u.is_banned = 0
            ORDER BY f.created_at DESC
            """,
            (int(user_id),),
        ).fetchall()
        return [dict(r) for r in rows]



def count_incoming_friend_requests(user_id: int) -> int:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT COUNT(*) FROM friendships f
            JOIN users u ON u.id = f.requester_id
            WHERE f.addressee_id = ? AND f.status = 'pending' AND u.is_banned = 0
            """,
            (int(user_id),),
        ).fetchone()
        return int(row[0]) if row else 0


def list_friend_activity(user_id: int, limit: int = 8) -> List[Dict[str, Any]]:
    uid = int(user_id)
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT u.id, u.username, u.status_text, u.status_updated_at, u.last_seen_at
            FROM friendships f
            JOIN users u ON u.id = CASE
                WHEN f.requester_id = ? THEN f.addressee_id
                ELSE f.requester_id
            END
            WHERE (f.requester_id = ? OR f.addressee_id = ?)
              AND f.status = 'accepted'
              AND u.is_banned = 0
              AND u.status_text != ''
            ORDER BY COALESCE(u.status_updated_at, 0) DESC
            LIMIT ?
            """,
            (uid, uid, uid, int(limit)),
        ).fetchall()
        return [dict(r) for r in rows]



def send_message(sender_id: int, recipient_id: int, subject: str, body: str) -> Optional[Dict[str, Any]]:
    now = int(time.time())
    with db_session() as conn:
        recip = conn.execute("SELECT id FROM users WHERE id = ?", (int(recipient_id),)).fetchone()
        if not recip:
            return None
        cur = conn.execute(
            """
            INSERT INTO messages (sender_id, recipient_id, subject, body, created_at)
            VALUES (?, ?, ?, ?, ?)
            """,
            (int(sender_id), int(recipient_id), subject[:120], body[:4000], now),
        )
        row = conn.execute("SELECT * FROM messages WHERE id = ?", (cur.lastrowid,)).fetchone()
        return dict(row) if row else None


def list_inbox_messages(user_id: int, limit: int = 50) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT m.*, u.username AS sender_name
            FROM messages m
            JOIN users u ON u.id = m.sender_id
            WHERE m.recipient_id = ? AND m.deleted_by_recipient = 0
            ORDER BY m.created_at DESC
            LIMIT ?
            """,
            (int(user_id), int(limit)),
        ).fetchall()
        return [dict(r) for r in rows]



def list_sent_messages(user_id: int, limit: int = 50) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT m.*, u.username AS recipient_name
            FROM messages m
            JOIN users u ON u.id = m.recipient_id
            WHERE m.sender_id = ? AND m.deleted_by_sender = 0
            ORDER BY m.created_at DESC
            LIMIT ?
            """,
            (int(user_id), int(limit)),
        ).fetchall()
        return [dict(r) for r in rows]



def get_message_for_user(message_id: int, user_id: int) -> Optional[Dict[str, Any]]:
    uid = int(user_id)
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT m.*, s.username AS sender_name, r.username AS recipient_name
            FROM messages m
            JOIN users s ON s.id = m.sender_id
            JOIN users r ON r.id = m.recipient_id
            WHERE m.id = ?
              AND ((m.recipient_id = ? AND m.deleted_by_recipient = 0)
                OR (m.sender_id = ? AND m.deleted_by_sender = 0))
            """,
            (int(message_id), uid, uid),
        ).fetchone()
        if not row:
            return None
        if int(row["recipient_id"]) == uid and not row["is_read"]:
            conn.execute("UPDATE messages SET is_read = 1 WHERE id = ?", (int(message_id),))
            d = dict(row)
            d["is_read"] = 1
            return d
        return dict(row)


def delete_message_for_user(message_id: int, user_id: int) -> bool:
    uid = int(user_id)
    with db_session() as conn:
        row = conn.execute("SELECT * FROM messages WHERE id = ?", (int(message_id),)).fetchone()
        if not row:
            return False
        if int(row["recipient_id"]) == uid:
            conn.execute("UPDATE messages SET deleted_by_recipient = 1 WHERE id = ?", (int(message_id),))
            return True
        if int(row["sender_id"]) == uid:
            conn.execute("UPDATE messages SET deleted_by_sender = 1 WHERE id = ?", (int(message_id),))
            return True
        return False


def count_unread_messages(user_id: int) -> int:
    with db_session() as conn:
        row = conn.execute(
            """
            SELECT COUNT(*) FROM messages
            WHERE recipient_id = ? AND is_read = 0 AND deleted_by_recipient = 0
            """,
            (int(user_id),),
        ).fetchone()
        return int(row[0]) if row else 0


def add_comment(target_type: str, target_id: int, author_id: int, body: str) -> Optional[Dict[str, Any]]:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            """
            INSERT INTO comments (target_type, target_id, author_id, body, created_at)
            VALUES (?, ?, ?, ?, ?)
            """,
            (target_type, int(target_id), int(author_id), body[:1000], now),
        )
        row = conn.execute(
            """
            SELECT c.*, u.username AS author_name
            FROM comments c
            JOIN users u ON u.id = c.author_id
            WHERE c.id = ?
            """,
            (cur.lastrowid,),
        ).fetchone()
        return dict(row) if row else None


def list_comments(target_type: str, target_id: int, limit: int = 50) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT c.*, u.username AS author_name
            FROM comments c
            JOIN users u ON u.id = c.author_id
            WHERE c.target_type = ? AND c.target_id = ? AND u.is_banned = 0
            ORDER BY c.created_at DESC
            LIMIT ?
            """,
            (target_type, int(target_id), int(limit)),
        ).fetchall()
        return [dict(r) for r in rows]



def get_comment(comment_id: int) -> Optional[Dict[str, Any]]:
    with db_session() as conn:
        row = conn.execute("SELECT * FROM comments WHERE id = ?", (int(comment_id),)).fetchone()
        return dict(row) if row else None


def delete_comment(comment_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute("DELETE FROM comments WHERE id = ?", (int(comment_id),))
        return cur.rowcount > 0


def toggle_place_favorite(user_id: int, place_id: int) -> bool:
    now = int(time.time())
    with db_session() as conn:
        existing = conn.execute(
            "SELECT 1 FROM place_favorites WHERE user_id = ? AND place_id = ?",
            (int(user_id), int(place_id)),
        ).fetchone()
        if existing:
            conn.execute(
                "DELETE FROM place_favorites WHERE user_id = ? AND place_id = ?",
                (int(user_id), int(place_id)),
            )
            return False
        conn.execute(
            "INSERT INTO place_favorites (user_id, place_id, created_at) VALUES (?, ?, ?)",
            (int(user_id), int(place_id), now),
        )
        return True


def is_place_favorited(user_id: int, place_id: int) -> bool:
    with db_session() as conn:
        row = conn.execute(
            "SELECT 1 FROM place_favorites WHERE user_id = ? AND place_id = ?",
            (int(user_id), int(place_id)),
        ).fetchone()
        return bool(row)


def count_place_favorites(place_id: int) -> int:
    with db_session() as conn:
        row = conn.execute(
            "SELECT COUNT(*) FROM place_favorites WHERE place_id = ?",
            (int(place_id),),
        ).fetchone()
        return int(row[0]) if row else 0


def list_user_favorite_places(user_id: int, limit: int = 12) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT p.*, u.username AS creator_name
            FROM place_favorites pf
            JOIN places p ON p.id = pf.place_id
            JOIN users u ON u.id = p.creator_id
            WHERE pf.user_id = ? AND u.is_banned = 0
            ORDER BY pf.created_at DESC
            LIMIT ?
            """,
            (int(user_id), int(limit)),
        ).fetchall()
        return [dict(r) for r in rows]



def search_places(query: str = "", sort: str = "popular", limit: int = 100) -> List[Dict[str, Any]]:
    q = query.strip()
    order_clause = "p.visits DESC, p.id DESC"
    if sort == "newest":
        order_clause = "p.created_at DESC, p.id DESC"
    elif sort == "favorites":
        order_clause = "fav_count DESC, p.visits DESC, p.id DESC"

    with db_session() as conn:
        if q:
            like_q = f"%{q}%"
            rows = conn.execute(
                f"""
                SELECT p.*, u.username AS creator_name,
                       (SELECT COUNT(*) FROM place_favorites pf WHERE pf.place_id = p.id) AS fav_count
                FROM places p
                JOIN users u ON u.id = p.creator_id
                WHERE u.is_banned = 0 AND (p.name LIKE ? COLLATE NOCASE OR p.description LIKE ? COLLATE NOCASE OR u.username LIKE ? COLLATE NOCASE)
                ORDER BY {order_clause}
                LIMIT ?
                """,
                (like_q, like_q, like_q, int(limit)),
            ).fetchall()
        else:
            rows = conn.execute(
                f"""
                SELECT p.*, u.username AS creator_name,
                       (SELECT COUNT(*) FROM place_favorites pf WHERE pf.place_id = p.id) AS fav_count
                FROM places p
                JOIN users u ON u.id = p.creator_id
                WHERE u.is_banned = 0
                ORDER BY {order_clause}
                LIMIT ?
                """,
                (int(limit),),
            ).fetchall()
        return [dict(r) for r in rows]



# --- News Helpers ---


def create_news_post(title: str, body: str, author_id: int) -> Optional[Dict[str, Any]]:
    now = int(time.time())
    with db_session() as conn:
        cur = conn.execute(
            "INSERT INTO news_posts (title, body, author_id, created_at) VALUES (?, ?, ?, ?)",
            (title[:160], body[:8000], int(author_id), now),
        )
        row = conn.execute(
            """
            SELECT n.*, u.username AS author_name
            FROM news_posts n
            JOIN users u ON u.id = n.author_id
            WHERE n.id = ?
            """,
            (cur.lastrowid,),
        ).fetchone()
        return dict(row) if row else None


def list_news_posts(limit: int = 20) -> List[Dict[str, Any]]:
    with db_session() as conn:
        rows = conn.execute(
            """
            SELECT n.*, u.username AS author_name
            FROM news_posts n
            JOIN users u ON u.id = n.author_id
            ORDER BY n.created_at DESC, n.id DESC
            LIMIT ?
            """,
            (int(limit),),
        ).fetchall()
        return [dict(r) for r in rows]


def delete_news_post(post_id: int) -> bool:
    with db_session() as conn:
        cur = conn.execute("DELETE FROM news_posts WHERE id = ?", (int(post_id),))
        return cur.rowcount > 0


# --- In-Game Presence Helpers ---


def set_user_in_game(user_id: int, place_id: int, job_id: str = "") -> None:
    now = int(time.time())
    with db_session() as conn:
        conn.execute(
            """
            UPDATE users
            SET current_place_id = ?, current_job_id = ?, in_game_updated_at = ?, last_seen_at = ?
            WHERE id = ?
            """,
            (int(place_id), job_id or "", now, now, int(user_id)),
        )


def clear_user_in_game(user_id: int) -> None:
    with db_session() as conn:
        conn.execute(
            """
            UPDATE users
            SET current_place_id = NULL, current_job_id = NULL, in_game_updated_at = NULL
            WHERE id = ?
            """,
            (int(user_id),),
        )


def clear_job_presence(job_id: str) -> None:
    if not job_id:
        return
    with db_session() as conn:
        conn.execute(
            """
            UPDATE users
            SET current_place_id = NULL, current_job_id = NULL, in_game_updated_at = NULL
            WHERE current_job_id = ?
            """,
            (job_id,),
        )


ONLINE_WEB_TIMEOUT_SECONDS = 45
ONLINE_GAME_TIMEOUT_SECONDS = 30


def get_user_presence(user: Optional[Dict[str, Any]]) -> Dict[str, Any]:
    if not user or get_active_ban(user):
        return {"status": "offline", "place_id": None, "place_name": "", "job_id": "", "can_join": False}
    now = int(time.time())
    cpid = user.get("current_place_id")
    cjob = (user.get("current_job_id") or "").strip()
    ig_at = user.get("in_game_updated_at")
    if cpid and ig_at and (now - int(ig_at)) < ONLINE_GAME_TIMEOUT_SECONDS:
        with db_session() as conn:
            prow = conn.execute("SELECT id, name FROM places WHERE id = ?", (int(cpid),)).fetchone()
            if prow:
                can_join = False
                if cjob:
                    jrow = conn.execute("SELECT job_id FROM active_jobs WHERE job_id = ?", (cjob,)).fetchone()
                    can_join = bool(jrow)
                return {
                    "status": "in_game",
                    "place_id": int(prow["id"]),
                    "place_name": prow["name"],
                    "job_id": cjob,
                    "can_join": can_join,
                }
    last_seen = user.get("last_seen_at")
    if last_seen and (now - int(last_seen)) < ONLINE_WEB_TIMEOUT_SECONDS:
        return {"status": "online", "place_id": None, "place_name": "", "job_id": "", "can_join": False}
    return {"status": "offline", "place_id": None, "place_name": "", "job_id": "", "can_join": False}
