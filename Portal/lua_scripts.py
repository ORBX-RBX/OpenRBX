"""Strictly 2007-compatible Lua 5.1 script generators for OpenRBX.

Rules enforced:
- Uses `game:service(...)` (2007 ServiceProvider API)
- Uses lowercase `findFirstChild(...)` and `:connect(...)`
- No modern Roblox APIs (no `task.wait`, `WaitForChild`, `Connect`, etc.)
- Sets `player.Name` and `player.CharacterAppearance` BEFORE `nc:Connect(...)`
"""

from typing import Optional


def _lua_str(value: str) -> str:
    """Safely quote a Python string as a Lua 5.1 double-quoted string literal."""
    escaped = (
        value.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
    )
    return f'"{escaped}"'


def build_character_appearance_url(
    base_url: str, user_id: int, tshirt_id: Optional[int] = None
) -> str:
    """Build semicolon-separated RBXM URL list for Player.CharacterAppearance.

    Per PROTOCOL_SPEC.md Section 5.1, Player::loadCharacterAppearance() splits
    CharacterAppearance on ';' and loads each token directly as RBXM XML.
    """
    base = base_url.rstrip("/")
    parts = [f"{base}/Asset/BodyColors.ashx?userId={int(user_id)}"]
    if tshirt_id is not None:
        parts.append(f"{base}/Asset/?id={int(tshirt_id)}")
    return ";".join(parts)


def generate_gameserver_script(
    place_id: int,
    port: int,
    base_url: str,
    max_players: int = 12,
    place_load_url: Optional[str] = None,
) -> str:
    """Generate 2007 Lua 5.1 GameServer.ashx script."""
    place_url = place_load_url or f"{base_url.rstrip('/')}/Asset/?id={int(place_id)}"
    abuse_url = f"{base_url.rstrip('/')}/AbuseReport/InGameChatHandler.ashx"
    return (
        f"game:Load({_lua_str(place_url)})\n"
        "\n"
        'local ns = game:service("NetworkServer")\n'
        'local players = game:service("Players")\n'
        'local runService = game:service("RunService")\n'
        "\n"
        f"players.MaxPlayers = {int(max_players)}\n"
        f"players:SetAbuseReportUrl({_lua_str(abuse_url)})\n"
        "\n"
        "local function safeLoadCharacter(player)\n"
        "\tlocal ok, err = pcall(function() player:LoadCharacter() end)\n"
        "\tif not ok then\n"
        '\t\tprint("LoadCharacter failed: " .. tostring(err))\n'
        '\t\tplayer.CharacterAppearance = ""\n'
        "\t\tplayer:LoadCharacter()\n"
        "\tend\n"
        "end\n"
        "\n"
        "players.PlayerAdded:connect(function(player)\n"
        "\tsafeLoadCharacter(player)\n"
        "\twhile player.Parent == players do\n"
        "\t\twait(0.1)\n"
        "\t\tif player.Character then\n"
        '\t\t\tlocal humanoid = player.Character:findFirstChild("Humanoid")\n'
        "\t\t\tif humanoid and humanoid.Health == 0 then\n"
        "\t\t\t\twait(5)\n"
        "\t\t\t\tif player.Parent == players then\n"
        "\t\t\t\t\tsafeLoadCharacter(player)\n"
        "\t\t\t\tend\n"
        "\t\t\tend\n"
        "\t\tend\n"
        "\tend\n"
        "end)\n"
        "\n"
        f"ns:Start({int(port)}, 20)\n"
        "runService:Run()\n"
    )


def generate_join_script(
    server_host: str,
    server_port: int,
    user_id: int,
    username: str,
    character_appearance: str,
    base_url: str,
) -> str:
    """Generate 2007 Lua 5.1 Join.ashx script."""
    abuse_url = f"{base_url.rstrip('/')}/AbuseReport/InGameChatHandler.ashx"
    return (
        'local nc = game:service("NetworkClient")\n'
        'local players = game:service("Players")\n'
        "\n"
        'game:SetMessage("Connecting to server...")\n'
        "\n"
        "nc.ConnectionAccepted:connect(function(peer, replicator)\n"
        "\tgame:SetMessageBrickCount()\n"
        "\tlocal marker = replicator:SendMarker()\n"
        "\tmarker.Received:connect(function()\n"
        "\t\tgame:ClearMessage()\n"
        "\tend)\n"
        "\treplicator.Disconnection:connect(function(peer, lostConnection)\n"
        '\t\tgame:SetMessage("You have lost the connection to the game")\n'
        "\tend)\n"
        "end)\n"
        "\n"
        "nc.ConnectionRejected:connect(function()\n"
        '\tgame:SetMessage("This game is not available. Please try another")\n'
        "end)\n"
        "\n"
        "nc.ConnectionFailed:connect(function(peer, code)\n"
        '\tgame:SetMessage("Failed to connect to the Game. (ID=" .. tostring(code) .. ")")\n'
        "end)\n"
        "\n"
        f"players:SetAbuseReportUrl({_lua_str(abuse_url)})\n"
        f"local player = players:CreateLocalPlayer({int(user_id)})\n"
        f"player.Name = {_lua_str(username)}\n"
        f"player.CharacterAppearance = {_lua_str(character_appearance)}\n"
        "player:SetSuperSafeChat(false)\n"
        "player:SetUnder13(false)\n"
        "\n"
        f"nc:Connect({_lua_str(server_host)}, {int(server_port)}, 0, 20)\n"
    )


def generate_visit_script(
    place_id: int,
    user_id: int,
    username: str,
    character_appearance: str,
    base_url: str,
) -> str:
    """Generate 2007 Lua 5.1 Visit.ashx solo-play script."""
    place_url = f"{base_url.rstrip('/')}/Asset/?id={int(place_id)}"
    return (
        f"game:Load({_lua_str(place_url)})\n"
        'local runService = game:service("RunService")\n'
        'local players = game:service("Players")\n'
        "\n"
        f"local player = players:CreateLocalPlayer({int(user_id)})\n"
        f"player.Name = {_lua_str(username)}\n"
        f"player.CharacterAppearance = {_lua_str(character_appearance)}\n"
        "player:LoadCharacter()\n"
        "runService:Run()\n"
        "\n"
        "while true do\n"
        "\twait(0.1)\n"
        "\tif player.Character then\n"
        '\t\tlocal humanoid = player.Character:findFirstChild("Humanoid")\n'
        "\t\tif humanoid and humanoid.Health == 0 then\n"
        "\t\t\twait(5)\n"
        "\t\t\tplayer:LoadCharacter()\n"
        "\t\tend\n"
        "\tend\n"
        "end\n"
    )


def generate_place_thumbnail_script(place_url: str, width: int, height: int) -> str:
    return (
        f"game:Load({_lua_str(place_url)})\n"
        f'return game:service("ThumbnailGenerator"):Click("PNG", {int(width)}, {int(height)}, false)\n'
    )


def generate_avatar_thumbnail_script(appearance_url: str, width: int, height: int) -> str:
    return (
        'local players = game:service("Players")\n'
        "local player = players:CreateLocalPlayer(0)\n"
        f"player.CharacterAppearance = {_lua_str(appearance_url)}\n"
        "player:LoadCharacter()\n"
        f'return game:service("ThumbnailGenerator"):Click("PNG", {int(width)}, {int(height)}, true)\n'
    )
