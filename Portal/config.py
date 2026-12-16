"""Configuration for the Ventus 2007 Portal."""

import os
import secrets
from pathlib import Path

PORTAL_DIR = Path(__file__).resolve().parent
REPO_ROOT = PORTAL_DIR.parent


def _load_or_create_secret_key() -> str:
    env_key = os.environ.get("VENTUS_SECRET_KEY") or os.environ.get("OPENRBX_SECRET_KEY")
    if env_key:
        return env_key
    key_file = PORTAL_DIR / ".secret_key"
    try:
        if key_file.is_file():
            existing = key_file.read_text(encoding="utf-8").strip()
            if len(existing) >= 32:
                return existing
        generated = secrets.token_hex(32)
        key_file.write_text(generated, encoding="utf-8")
        try:
            os.chmod(key_file, 0o600)
        except OSError:
            pass
        return generated
    except OSError:
        return secrets.token_hex(32)


class PortalConfig:
    """Mutable runtime configuration loaded from env vars and CLI flags."""

    HOST: str = os.environ.get("VENTUS_HOST") or os.environ.get("OPENRBX_HOST", "127.0.0.1")
    PORT: int = int(os.environ.get("VENTUS_PORT") or os.environ.get("OPENRBX_PORT", "8080"))
    PUBLIC_BASE_URL: str = (os.environ.get("VENTUS_BASE_URL") or os.environ.get("OPENRBX_BASE_URL", "")).rstrip("/")
    GAME_SERVER_HOST: str = os.environ.get("VENTUS_GAME_HOST") or os.environ.get("OPENRBX_GAME_HOST", "127.0.0.1")
    GAME_SERVER_PORT_MIN: int = int(os.environ.get("VENTUS_GAME_PORT_MIN") or os.environ.get("OPENRBX_GAME_PORT_MIN", "53640"))
    GAME_SERVER_PORT_MAX: int = int(os.environ.get("VENTUS_GAME_PORT_MAX") or os.environ.get("OPENRBX_GAME_PORT_MAX", "53699"))
    WEBSERVICE_URL: str = (os.environ.get("VENTUS_WEBSERVICE_URL") or os.environ.get("OPENRBX_WEBSERVICE_URL", "http://127.0.0.1:64989")).rstrip("/")
    CONTENT_DIR: Path = Path(
        os.environ.get("VENTUS_CONTENT_DIR") or os.environ.get("OPENRBX_CONTENT_DIR", str(REPO_ROOT / "build" / "content"))
    )
    PLAYER_EXE_PATH: str = (
        os.environ.get("VENTUS_PLAYER_EXE") or os.environ.get("OPENRBX_PLAYER_EXE", r"C:\OpenRBX\build\Ventus.exe")
    )
    DB_PATH: Path = Path(
        os.environ.get("VENTUS_DB_PATH") or os.environ.get("OPENRBX_DB_PATH", str(PORTAL_DIR / "portal.db"))
    )
    THUMB_CACHE_DIR: Path = Path(
        os.environ.get("VENTUS_THUMB_CACHE") or os.environ.get("OPENRBX_THUMB_CACHE", str(PORTAL_DIR / "cache" / "thumbnails"))
    )
    PLACES_DIR: Path = Path(
        os.environ.get("VENTUS_PLACES_DIR") or os.environ.get("OPENRBX_PLACES_DIR", str(PORTAL_DIR / "places"))
    )
    USE_LOCAL_WEBSERVICE_FILES: bool = (
        (os.environ.get("VENTUS_LOCAL_WEBSERVICE_FILES") or os.environ.get("OPENRBX_LOCAL_WEBSERVICE_FILES", "1")).lower() not in ("0", "false", "no")
    )
    SECRET_KEY: str = _load_or_create_secret_key()
    RATE_LIMIT_ENABLED: bool = (
        (os.environ.get("VENTUS_RATE_LIMIT") or "1").lower() not in ("0", "false", "no")
    )
    SESSION_COOKIE_NAME: str = ".ROBLOSECURITY"
    SESSION_TTL_SECONDS: int = 7 * 24 * 3600
    TICKET_TTL_SECONDS: int = 300
    JOB_LEASE_SECONDS: float = 600.0

    @classmethod
    def get_base_url(cls) -> str:
        if cls.PUBLIC_BASE_URL:
            return cls.PUBLIC_BASE_URL.rstrip("/")
        host = "127.0.0.1" if cls.HOST in ("0.0.0.0", "::", "") else cls.HOST
        return f"http://{host}:{cls.PORT}"
