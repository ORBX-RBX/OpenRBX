"""Entrypoint for the OpenRBX 2007 Revival Portal."""

import argparse
from pathlib import Path

from config import PortalConfig


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="OpenRBX 2007 Revival Portal")
    parser.add_argument("--host", default=PortalConfig.HOST, help="Bind host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=PortalConfig.PORT, help="Bind port (default: 8080)")
    parser.add_argument(
        "--base-url",
        default=PortalConfig.PUBLIC_BASE_URL,
        help="Public portal base URL (e.g. http://127.0.0.1:8080, no trailing slash)",
    )
    parser.add_argument(
        "--webservice-url",
        default=PortalConfig.WEBSERVICE_URL,
        help="OpenRBX WebService.exe base URL (default: http://127.0.0.1:64989)",
    )
    parser.add_argument(
        "--game-host",
        default=PortalConfig.GAME_SERVER_HOST,
        help="Public IP/hostname clients connect to for ENet game servers (default: 127.0.0.1)",
    )
    parser.add_argument(
        "--game-port-min",
        type=int,
        default=PortalConfig.GAME_SERVER_PORT_MIN,
        help="First UDP port for hosted game servers (default: 53640)",
    )
    parser.add_argument(
        "--game-port-max",
        type=int,
        default=PortalConfig.GAME_SERVER_PORT_MAX,
        help="Last UDP port for hosted game servers (default: 53699)",
    )
    parser.add_argument(
        "--content-dir",
        default=str(PortalConfig.CONTENT_DIR),
        help="Path to OpenRBX build/content folder",
    )
    parser.add_argument(
        "--player-exe",
        default=str(PortalConfig.PLAYER_EXE_PATH),
        help="Path to OpenRBXPlayer.exe for .reg installer",
    )
    parser.add_argument("--debug", action="store_true", help="Enable Flask debug mode")
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    PortalConfig.HOST = args.host
    PortalConfig.PORT = args.port
    PortalConfig.PUBLIC_BASE_URL = args.base_url.rstrip("/")
    PortalConfig.WEBSERVICE_URL = args.webservice_url.rstrip("/")
    PortalConfig.GAME_SERVER_HOST = args.game_host
    PortalConfig.GAME_SERVER_PORT_MIN = args.game_port_min
    PortalConfig.GAME_SERVER_PORT_MAX = args.game_port_max
    PortalConfig.CONTENT_DIR = Path(args.content_dir)
    PortalConfig.PLAYER_EXE_PATH = str(args.player_exe)

    from app import create_app

    app = create_app()
    print(f"[OpenRBX Portal] Starting on {PortalConfig.get_base_url()}")
    print(f"[OpenRBX Portal] WebService URL: {PortalConfig.WEBSERVICE_URL}")
    print(f"[OpenRBX Portal] Game Server Host: {PortalConfig.GAME_SERVER_HOST}:{PortalConfig.GAME_SERVER_PORT_MIN}+")
    app.run(host=PortalConfig.HOST, port=PortalConfig.PORT, debug=args.debug, threaded=True)


if __name__ == "__main__":
    main()
