"""HTTP/1.1 + JSON client bridge for OpenRBX WebService.exe (RCCService replacement).

Implements the exact protocol documented in PROTOCOL_SPEC.md Section 3:
- Base URL: http://127.0.0.1:64989 (default)
- Never sends an `Origin` header (WebService rejects requests with `Origin` as 403)
- Methods: get_version, get_status, list_jobs, open_job, execute, batch_job,
  touch_job, get_job_timeout, close_job, close_timedout, close_orphaned,
  render_place_thumbnail, render_avatar_thumbnail, ensure_game_server
"""

import base64
import json
import secrets
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from config import PortalConfig
from lua_scripts import (
    generate_avatar_thumbnail_script,
    generate_gameserver_script,
    generate_place_thumbnail_script,
)


class WebServiceError(Exception):
    """Raised when WebService returns an HTTP error or is unreachable."""

    def __init__(self, message: str, status_code: Optional[int] = None):
        super().__init__(message)
        self.status_code = status_code


class WebServiceBridge:
    """Clean HTTP+JSON client for OpenRBX WebService.exe."""

    def __init__(self, base_url: Optional[str] = None, timeout: float = 25.0):
        self.base_url = (base_url or PortalConfig.WEBSERVICE_URL).rstrip("/")
        self.timeout = timeout

    def _request(
        self,
        method: str,
        path: str,
        payload: Optional[Dict[str, Any]] = None,
        timeout: Optional[float] = None,
    ) -> Dict[str, Any]:
        url = f"{self.base_url}{path}"
        data: Optional[bytes] = None
        headers: Dict[str, str] = {"Accept": "application/json"}
        if payload is not None:
            data = json.dumps(payload).encode("utf-8")
            headers["Content-Type"] = "application/json"

        req = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout or self.timeout) as resp:
                raw = resp.read().decode("utf-8")
                return json.loads(raw) if raw else {}
        except urllib.error.HTTPError as exc:
            body = exc.read().decode("utf-8", errors="replace")
            try:
                err_msg = json.loads(body).get("error", body)
            except Exception:
                err_msg = body or str(exc)
            raise WebServiceError(
                f"WebService {method} {path} failed ({exc.code}): {err_msg}",
                status_code=exc.code,
            ) from exc
        except urllib.error.URLError as exc:
            raise WebServiceError(f"WebService unreachable at {self.base_url}: {exc.reason}") from exc
        except Exception as exc:
            raise WebServiceError(f"WebService request error: {exc}") from exc

    # --- Core WebService API ---

    def get_version(self) -> Dict[str, Any]:
        return self._request("GET", "/version", timeout=3.0)

    def get_status(self) -> Dict[str, Any]:
        return self._request("GET", "/status", timeout=3.0)

    def is_online(self) -> bool:
        try:
            self.get_status()
            return True
        except WebServiceError:
            return False

    def list_jobs(self) -> List[str]:
        resp = self._request("GET", "/jobs", timeout=5.0)
        return list(resp.get("jobs", []))

    def open_job(
        self,
        job_id: str,
        script: str,
        name: str = "OpenJob",
        arguments: Optional[List[Any]] = None,
        timeout: float = 600.0,
    ) -> List[Any]:
        safe_id = urllib.parse.quote(job_id, safe="")
        payload = {
            "timeout": float(timeout),
            "script": {
                "name": name,
                "script": script,
                "arguments": arguments if arguments is not None else [],
            },
        }
        resp = self._request("PUT", f"/jobs/{safe_id}", payload=payload, timeout=30.0)
        return list(resp.get("result", []))

    def execute(
        self,
        job_id: str,
        script: str,
        name: str = "Execute",
        arguments: Optional[List[Any]] = None,
    ) -> List[Any]:
        safe_id = urllib.parse.quote(job_id, safe="")
        payload = {
            "script": {
                "name": name,
                "script": script,
                "arguments": arguments if arguments is not None else [],
            }
        }
        resp = self._request("POST", f"/jobs/{safe_id}/execute", payload=payload, timeout=30.0)
        return list(resp.get("result", []))

    def batch_job(
        self,
        job_id: str,
        script: str,
        name: str = "BatchJob",
        arguments: Optional[List[Any]] = None,
        timeout: float = 30.0,
    ) -> List[Any]:
        safe_id = urllib.parse.quote(job_id, safe="")
        payload = {
            "timeout": float(timeout),
            "script": {
                "name": name,
                "script": script,
                "arguments": arguments if arguments is not None else [],
            },
        }
        resp = self._request("POST", f"/jobs/{safe_id}/batch", payload=payload, timeout=45.0)
        return list(resp.get("result", []))

    def touch_job(self, job_id: str, timeout: float = 600.0) -> None:
        safe_id = urllib.parse.quote(job_id, safe="")
        self._request("POST", f"/jobs/{safe_id}/touch", payload={"timeout": float(timeout)}, timeout=5.0)

    def get_job_timeout(self, job_id: str) -> float:
        safe_id = urllib.parse.quote(job_id, safe="")
        resp = self._request("GET", f"/jobs/{safe_id}/timeout", timeout=5.0)
        return float(resp.get("timeout", 0.0))

    def close_job(self, job_id: str) -> None:
        safe_id = urllib.parse.quote(job_id, safe="")
        self._request("DELETE", f"/jobs/{safe_id}", timeout=10.0)

    def close_all_jobs(self) -> None:
        self._request("DELETE", "/jobs", timeout=10.0)

    def close_timedout(self) -> int:
        resp = self._request("POST", "/jobs/close-timedout", timeout=10.0)
        return int(resp.get("closed", 0))

    def close_orphaned(self, active_jobs: List[str]) -> int:
        resp = self._request("POST", "/jobs/close-orphaned", payload={"activeJobs": active_jobs}, timeout=10.0)
        return int(resp.get("closed", 0))

    # --- High-level Portal Helpers ---

    def start_game_server(
        self,
        job_id: str,
        place_id: int,
        port: int,
        portal_base_url: str,
        max_players: int = 12,
        lease_seconds: float = 600.0,
        place_load_url: Optional[str] = None,
        presence_url_prefix: Optional[str] = None,
        allow_drop_accessories: bool = True,
        local_emote_dir: str = "",
    ) -> List[Any]:
        script = generate_gameserver_script(
            place_id=place_id,
            port=port,
            base_url=portal_base_url,
            max_players=max_players,
            place_load_url=place_load_url,
            presence_url_prefix=presence_url_prefix,
            allow_drop_accessories=allow_drop_accessories,
            local_emote_dir=local_emote_dir,
        )
        return self.open_job(
            job_id=job_id,
            script=script,
            name=f"GameServer-Place-{place_id}",
            timeout=lease_seconds,
        )

    def render_place_thumbnail(
        self,
        place_id: int,
        portal_base_url: str,
        width: int = 420,
        height: int = 230,
        force_refresh: bool = False,
        place_load_url: Optional[str] = None,
        cache_version: Optional[int] = None,
    ) -> Tuple[Optional[bytes], bool]:
        """Render and cache a place thumbnail PNG via WebService ThumbnailGenerator.

        Returns (png_bytes, True) if rendered/cached by WebService, or (None, False) if offline.
        """
        cache_dir = PortalConfig.THUMB_CACHE_DIR
        cache_dir.mkdir(parents=True, exist_ok=True)
        version_tag = f"_{int(cache_version)}" if cache_version is not None else ""
        cache_file = cache_dir / f"place_{int(place_id)}{version_tag}_{width}x{height}.png"

        if cache_file.exists() and not force_refresh:
            return cache_file.read_bytes(), True

        place_url = place_load_url or f"{portal_base_url.rstrip('/')}/Asset/?id={int(place_id)}"
        script = generate_place_thumbnail_script(place_url, width, height)
        job_id = f"thumb-place-{place_id}-{secrets.token_hex(4)}"

        try:
            result = self.batch_job(job_id=job_id, script=script, name="RenderPlace", timeout=30.0)
            if result and isinstance(result[0], str) and result[0]:
                png_bytes = base64.b64decode(result[0])
                cache_file.write_bytes(png_bytes)
                return png_bytes, True
        except Exception:
            pass

        return None, False

    def render_avatar_thumbnail(
        self,
        user_id: int,
        appearance_url: str,
        width: int = 200,
        height: int = 200,
        force_refresh: bool = False,
        extra_lua: str = "",
    ) -> Tuple[Optional[bytes], bool]:
        """Render and cache an avatar thumbnail PNG via WebService ThumbnailGenerator."""
        cache_dir = PortalConfig.THUMB_CACHE_DIR
        cache_dir.mkdir(parents=True, exist_ok=True)
        cache_file = cache_dir / f"avatar_{int(user_id)}_{width}x{height}.png"

        if cache_file.exists() and not force_refresh:
            return cache_file.read_bytes(), True

        script = generate_avatar_thumbnail_script(appearance_url, width, height, extra_lua=extra_lua)
        job_id = f"thumb-avatar-{user_id}-{secrets.token_hex(4)}"

        try:
            result = self.batch_job(job_id=job_id, script=script, name="RenderAvatar", timeout=30.0)
            if result and isinstance(result[0], str) and result[0]:
                png_bytes = base64.b64decode(result[0])
                cache_file.write_bytes(png_bytes)
                return png_bytes, True
        except Exception:
            pass

        return None, False

    @staticmethod
    def invalidate_avatar_cache(user_id: int) -> None:
        cache_dir = PortalConfig.THUMB_CACHE_DIR
        if not cache_dir.exists():
            return
        for p in cache_dir.glob(f"avatar_{int(user_id)}_*.png"):
            try:
                p.unlink()
            except OSError:
                pass

    @staticmethod
    def invalidate_place_cache(place_id: int) -> None:
        cache_dir = PortalConfig.THUMB_CACHE_DIR
        if not cache_dir.exists():
            return
        for p in cache_dir.glob(f"place_{int(place_id)}_*.png"):
            try:
                p.unlink()
            except OSError:
                pass


def make_no_image_svg(width: int = 420, height: int = 230, label: str = "No Image") -> bytes:
    """Clean minimal static placeholder SVG (no procedural/random graphics)."""
    svg = (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{int(width)}" height="{int(height)}" '
        f'viewBox="0 0 {int(width)} {int(height)}">'
        f'<rect width="100%" height="100%" fill="#F0F0F0" stroke="#CCCCCC" stroke-width="2"/>'
        f'<text x="50%" y="50%" dominant-baseline="middle" text-anchor="middle" '
        f'font-family="Verdana,Arial,sans-serif" font-size="13" fill="#777777">{label}</text>'
        "</svg>"
    )
    return svg.encode("utf-8")
