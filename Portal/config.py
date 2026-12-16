"""Configuration for the OpenRBX 2007 Revival Portal."""

import os
from pathlib import Path

PORTAL_DIR = Path(__file__).resolve().parent
REPO_ROOT = PORTAL_DIR.parent


class PortalConfig:
    """Mutable runtime configuration loaded from env vars and CLI flags."""

    HOST: str = os.environ.get("OPENRBX_HOST", "127.0.0.1")
    PORT: int = int(os.environ.get("OPENRBX_PORT", "8080"))
    PUBLIC_BASE_URL: str = os.environ.get("OPENRBX_BASE_URL", "").rstrip("/")
    GAME_SERVER_HOST: str = os.environ.get("OPENRBX_GAME_HOST", "127.0.0.1")
    GAME_SERVER_PORT_MIN: int = int(os.environ.get("OPENRBX_GAME_PORT_MIN", "53640"))
    GAME_SERVER_PORT_MAX: int = int(os.environ.get("OPENRBX_GAME_PORT_MAX", "53699"))
    WEBSERVICE_URL: str = os.environ.get("OPENRBX_WEBSERVICE_URL", "http://127.0.0.1:64989").rstrip("/")
    CONTENT_DIR: Path = Path(
        os.environ.get("OPENRBX_CONTENT_DIR", str(REPO_ROOT / "build" / "content"))
    )
    PLAYER_EXE_PATH: str = os.environ.get(
        "OPENRBX_PLAYER_EXE", r"C:\OpenRBX\build\OpenRBXPlayer.exe"
    )
    DB_PATH: Path = Path(
        os.environ.get("OPENRBX_DB_PATH", str(PORTAL_DIR / "portal.db"))
    )
    THUMB_CACHE_DIR: Path = Path(
        os.environ.get("OPENRBX_THUMB_CACHE", str(PORTAL_DIR / "cache" / "thumbnails"))
    )
    PLACES_DIR: Path = Path(
        os.environ.get("OPENRBX_PLACES_DIR", str(PORTAL_DIR / "places"))
    )
    USE_LOCAL_WEBSERVICE_FILES: bool = (
        os.environ.get("OPENRBX_LOCAL_WEBSERVICE_FILES", "1").lower() not in ("0", "false", "no")
    )
    SECRET_KEY: str = os.environ.get("OPENRBX_SECRET_KEY", "openrbx-2007-revival-portal-secret")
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
