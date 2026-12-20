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


def _build_clothing_helper_lua(base_url: str, local_emote_dir: str = "") -> str:
    """2007 Lua 5.1 helper that extracts @meta:shirt=..,pants=..,face=.. from
    player.CharacterAppearance and replicates a single template URL per Shirt/Pants
    via StringValue (ORBX_ShirtTemplate / ORBX_PantsTemplate) so OpenRBXPlayer
    downloads each 585x559 template only once and slices/caches all faces locally.
    """
    base = base_url.rstrip("/")
    emote_dir_lua = _lua_str(local_emote_dir) if local_emote_dir else "nil"
    return (
        f"local _CLOTH_BASE = {_lua_str(base)}\n"
        f"local _EMOTE_FILE_DIR = {emote_dir_lua}\n"
        "\n"
        "local function extractAppearanceMeta(raw)\n"
        "\tlocal clean = {}\n"
        "\tlocal meta = {}\n"
        '\tfor tok in string.gmatch(raw or "", "[^;]+") do\n'
        '\t\tif string.sub(tok, 1, 6) == "@meta:" then\n'
        '\t\t\tfor kv in string.gmatch(string.sub(tok, 7), "[^,]+") do\n'
        '\t\t\t\tlocal k, v = string.match(kv, "^([^=]+)=(.+)$")\n'
        "\t\t\t\tif k and v then meta[k] = v end\n"
        "\t\t\tend\n"
        "\t\telse\n"
        "\t\t\ttable.insert(clean, tok)\n"
        "\t\tend\n"
        "\tend\n"
        '\treturn table.concat(clean, ";"), meta\n'
        "end\n"
        "\n"
        "local function setClothingTemplateTag(char, tagName, itemId)\n"
        '\tlocal url = _CLOTH_BASE .. "/Asset/?id=" .. tostring(300000 + tonumber(itemId))\n'
        "\tlocal sv = char:findFirstChild(tagName)\n"
        "\tif sv then\n"
        "\t\tsv.Value = url\n"
        "\telse\n"
        '\t\tsv = Instance.new("StringValue")\n'
        "\t\tsv.Name = tagName\n"
        "\t\tsv.Value = url\n"
        "\t\tsv.Parent = char\n"
        "\tend\n"
        "end\n"
        "\n"
        "local function applyAppearanceMeta(char, meta)\n"
        "\tif not char or not meta then return end\n"
        "\tif meta.pants then\n"
        '\t\tpcall(function() setClothingTemplateTag(char, "ORBX_PantsTemplate", meta.pants) end)\n'
        "\tend\n"
        "\tif meta.shirt then\n"
        '\t\tpcall(function() setClothingTemplateTag(char, "ORBX_ShirtTemplate", meta.shirt) end)\n'
        "\tend\n"
        "\tif meta.face then\n"
        "\t\tpcall(function()\n"
        '\t\t\tlocal head = char:findFirstChild("Head")\n'
        "\t\t\tif head then\n"
        '\t\t\t\tlocal f = head:findFirstChild("face")\n'
        '\t\t\t\tlocal fUrl = _CLOTH_BASE .. "/Asset/?id=" .. tostring(300000 + tonumber(meta.face))\n'
        "\t\t\t\tif f then\n"
        "\t\t\t\t\tf.Texture = fUrl\n"
        "\t\t\t\telse\n"
        '\t\t\t\t\tlocal d = Instance.new("Decal")\n'
        '\t\t\t\t\td.Name = "face"\n'
        "\t\t\t\t\td.Face = 5\n"
        "\t\t\t\t\td.Texture = fUrl\n"
        "\t\t\t\t\td.Parent = head\n"
        "\t\t\t\tend\n"
        "\t\t\tend\n"
        "\t\tend)\n"
        "\tend\n"
        "\t-- Keep T-Shirt decal on top when equipped; otherwise remove default ROBLOX logo decal\n"
        '\tlocal torso = char:findFirstChild("Torso")\n'
        "\tif torso then\n"
        '\t\tlocal rbx = torso:findFirstChild("roblox")\n'
        "\t\tif rbx then\n"
        '\t\t\tif meta and meta.tshirt == "1" then\n'
        '\t\t\t\tif rbx.Texture ~= "" then\n'
        "\t\t\t\t\trbx.Parent = nil\n"
        "\t\t\t\t\trbx.Parent = torso\n"
        "\t\t\t\tend\n"
        "\t\t\telse\n"
        '\t\t\t\trbx.Texture = ""\n'
        "\t\t\t\trbx:remove()\n"
        "\t\t\tend\n"
        "\t\tend\n"
        "\tend\n"
        "\tpcall(function()\n"
        "\t\tlocal function applyAccessoryPart(acc)\n"
        '\t\t\tif not acc or (acc.className ~= "Hat" and acc.className ~= "Accoutrement") then return end\n'
        '\t\t\tlocal handle = acc:findFirstChild("Handle")\n'
        "\t\t\tif handle then handle.CanCollide = false end\n"
        '\t\t\tlocal ap = acc:findFirstChild("AttachmentPart")\n'
        '\t\t\tif not ap or ap.Value == "" or ap.Value == "Head" then return end\n'
        "\t\t\tlocal target = char:findFirstChild(ap.Value)\n"
        '\t\t\tlocal head = char:findFirstChild("Head")\n'
        "\t\t\tif not target or not head or not handle then return end\n"
        "\t\t\tfor _, w in ipairs(head:getChildren()) do\n"
        '\t\t\t\tif w.className == "Weld" and w.Part1 == handle then\n'
        "\t\t\t\t\tw.Part0 = target\n"
        "\t\t\t\t\tw.C0 = CFrame.new(0, 0, 0)\n"
        "\t\t\t\t\tw.Parent = target\n"
        "\t\t\t\t\tbreak\n"
        "\t\t\t\tend\n"
        "\t\t\tend\n"
        "\t\tend\n"
        "\t\tfor _, ch in ipairs(char:getChildren()) do\n"
        "\t\t\tapplyAccessoryPart(ch)\n"
        "\t\tend\n"
        "\t\tchar.ChildAdded:connect(function(ch)\n"
        '\t\t\tif ch and (ch.className == "Hat" or ch.className == "Accoutrement") then\n'
        "\t\t\t\tcoroutine.resume(coroutine.create(function()\n"
        "\t\t\t\t\twait(0.05)\n"
        "\t\t\t\t\tpcall(function() applyAccessoryPart(ch) end)\n"
        "\t\t\t\tend))\n"
        "\t\t\tend\n"
        "\t\tend)\n"
        "\tend)\n"
        "end\n"
        "\n"
        "local function bindWorkspaceAccessoryCollision()\n"
        "\tworkspace.ChildAdded:connect(function(child)\n"
        '\t\tif child and (child.className == "Hat" or child.className == "Accoutrement") then\n'
        '\t\t\tlocal h = child:findFirstChild("Handle")\n'
        "\t\t\tif h then h.CanCollide = true end\n"
        "\t\tend\n"
        "\tend)\n"
        "end\n"
        "\n"
        "local function parseEmoteMap(raw)\n"
        "\tlocal map = {}\n"
        '\tfor pair in string.gmatch(raw or "", "[^,]+") do\n'
        '\t\tlocal cmd, aid = string.match(pair, "^([^:]+):(%d+)$")\n'
        "\t\tif cmd and aid then\n"
        "\t\t\tmap[string.lower(cmd)] = aid\n"
        "\t\tend\n"
        "\tend\n"
        "\treturn map\n"
        "end\n"
        "\n"
        "local _savedEmoteJoints = {}\n"
        "local _EMOTE_R6_JOINTS = {\n"
        '\t"RootJoint", "Right Shoulder", "Left Shoulder", "Right Hip", "Left Hip", "Neck"\n'
        "}\n"
        "local _EMOTE_DEFAULT_C0 = {\n"
        '\t["RootJoint"] = CFrame.new(0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 1, 0),\n'
        '\t["Right Shoulder"] = CFrame.new(1, 0.5, 0, 0, 0, 1, 0, 1, 0, -1, 0, 0),\n'
        '\t["Left Shoulder"] = CFrame.new(-1, 0.5, 0, 0, 0, -1, 0, 1, 0, 1, 0, 0),\n'
        '\t["Right Hip"] = CFrame.new(1, -1, 0, 0, 0, 1, 0, 1, 0, -1, 0, 0),\n'
        '\t["Left Hip"] = CFrame.new(-1, -1, 0, 0, 0, -1, 0, 1, 0, 1, 0, 0),\n'
        '\t["Neck"] = CFrame.new(0, 1, 0, -1, 0, 0, 0, 0, 1, 0, 1, 0),\n'
        "}\n"
        "\n"
        "local function findEmoteJoint(char, jname)\n"
        "\tif not char then return nil end\n"
        '\tlocal hrp = char:findFirstChild("HumanoidRootPart")\n'
        "\tif hrp then\n"
        "\t\tlocal j = hrp:findFirstChild(jname)\n"
        "\t\tif j then return j end\n"
        "\tend\n"
        '\tlocal torso = char:findFirstChild("Torso")\n'
        "\tif torso then\n"
        "\t\tlocal j = torso:findFirstChild(jname)\n"
        "\t\tif j then return j end\n"
        "\tend\n"
        "\treturn nil\n"
        "end\n"
        "\n"
        "local function saveCharacterJoints(char)\n"
        "\tif not char or _savedEmoteJoints[char] then return end\n"
        '\tif not char:findFirstChild("HumanoidRootPart") and not char:findFirstChild("Torso") then return end\n'
        "\tlocal saved = {}\n"
        "\tfor _, jname in ipairs(_EMOTE_R6_JOINTS) do\n"
        "\t\tlocal j = findEmoteJoint(char, jname)\n"
        "\t\tif j then\n"
        "\t\t\tlocal mv = nil\n"
        "\t\t\tpcall(function() mv = j.MaxVelocity end)\n"
        "\t\t\tsaved[jname] = { c0 = j.C0, mv = mv }\n"
        "\t\tend\n"
        "\tend\n"
        "\t_savedEmoteJoints[char] = saved\n"
        "end\n"
        "\n"
        "local function restoreCharacterJoints(char)\n"
        "\tif not char then return end\n"
        '\tif not char:findFirstChild("HumanoidRootPart") and not char:findFirstChild("Torso") then return end\n'
        "\tlocal saved = _savedEmoteJoints[char]\n"
        "\tfor _, jname in ipairs(_EMOTE_R6_JOINTS) do\n"
        "\t\tlocal j = findEmoteJoint(char, jname)\n"
        "\t\tif j then\n"
        "\t\t\tlocal baseC0 = (saved and saved[jname] and saved[jname].c0) or _EMOTE_DEFAULT_C0[jname]\n"
        "\t\t\tif baseC0 then\n"
        "\t\t\t\tpcall(function() j.C0 = baseC0 end)\n"
        "\t\t\tend\n"
        "\t\t\tlocal baseMv = saved and saved[jname] and saved[jname].mv\n"
        "\t\t\tif baseMv ~= nil then\n"
        "\t\t\t\tpcall(function() j.MaxVelocity = baseMv end)\n"
        "\t\t\tend\n"
        "\t\t\tpcall(function() j.DesiredAngle = 0 end)\n"
        "\t\t\tpcall(function() j.CurrentAngle = 0 end)\n"
        "\t\tend\n"
        "\tend\n"
        "end\n"
        "\n"
        "local function stopActiveEmote(char)\n"
        "\tif not char then return end\n"
        '\tlocal existing = char:findFirstChild("VentusActiveEmote")\n'
        "\tif existing then\n"
        '\t\tlocal pVal = existing:findFirstChild("Playing")\n'
        "\t\tif pVal then pcall(function() pVal.Value = false end) end\n"
        "\t\tpcall(function() existing.Parent = nil end)\n"
        "\t\tpcall(function() existing:remove() end)\n"
        "\t\trestoreCharacterJoints(char)\n"
        "\tend\n"
        "end\n"
        "\n"
        "local function bindEmoteCharacterCancel(char)\n"
        "\tif not char then return end\n"
        '\tlocal hum = char:findFirstChild("Humanoid")\n'
        "\tif not hum then return end\n"
        "\tpcall(function()\n"
        "\t\thum.Running:connect(function(speed)\n"
        "\t\t\tif speed and speed > 1.5 then stopActiveEmote(char) end\n"
        "\t\tend)\n"
        "\tend)\n"
        "\tpcall(function()\n"
        "\t\thum.Jumping:connect(function()\n"
        "\t\t\tstopActiveEmote(char)\n"
        "\t\tend)\n"
        "\tend)\n"
        "\tpcall(function()\n"
        "\t\thum.Died:connect(function()\n"
        "\t\t\tstopActiveEmote(char)\n"
        "\t\tend)\n"
        "\tend)\n"
        "end\n"
        "\n"
        "local function bindPlayerEmotes(player, meta)\n"
        "\tif not player then return end\n"
        "\tlocal emoteMap = parseEmoteMap(meta and meta.emotes or \"\")\n"
        "\tlocal ownedVal = player:findFirstChild(\"VentusEmotesOwned\")\n"
        "\tif ownedVal and ownedVal.Value ~= \"\" then\n"
        "\t\tfor k, v in pairs(parseEmoteMap(ownedVal.Value)) do\n"
        "\t\t\temoteMap[k] = v\n"
        "\t\tend\n"
        "\tend\n"
        "\tplayer.Chatted:connect(function(msg)\n"
        "\t\tif not msg then return end\n"
        '\t\tlocal trimmed = string.gsub(string.gsub(msg, "^%s+", ""), "%s+$", "")\n'
        '\t\tlocal cmd = string.match(trimmed, "^/[eE][mM]?[oO]?[tT]?[eE]?%s+([%w_]+)")\n'
        "\t\tif not cmd then return end\n"
        "\t\tlocal lower = string.lower(trimmed)\n"
        '\t\tif string.sub(lower, 1, 3) ~= "/e " and string.sub(lower, 1, 7) ~= "/emote " then return end\n'
        "\t\tlocal assetId = emoteMap[string.lower(cmd)]\n"
        "\t\tif not assetId then return end\n"
        "\t\tlocal char = player.Character\n"
        "\t\tif not char then return end\n"
        "\t\tsaveCharacterJoints(char)\n"
        "\t\tstopActiveEmote(char)\n"
        "\t\tlocal emoteUrl = _EMOTE_FILE_DIR and (_EMOTE_FILE_DIR .. \"emote_\" .. tostring(assetId) .. \".rbxm\") or (_CLOTH_BASE .. \"/Asset/?id=\" .. tostring(assetId))\n"
        "\t\tlocal ok, objs = pcall(function()\n"
        "\t\t\treturn game:GetObjects(emoteUrl)\n"
        "\t\tend)\n"
        "\t\tif ok and objs and objs[1] then\n"
        "\t\t\tlocal emModel = objs[1]\n"
        '\t\t\temModel.Name = "VentusActiveEmote"\n'
        "\t\t\temModel.Parent = char\n"
        "\t\tend\n"
        "\tend)\n"
        "end\n"
    )


def generate_gameserver_script(
    place_id: Optional[int],
    port: int,
    base_url: str,
    max_players: int = 12,
    place_load_url: Optional[str] = None,
    presence_url_prefix: Optional[str] = None,
    allow_drop_accessories: bool = True,
    local_emote_dir: str = "",
) -> str:
    """Generate 2007 Lua 5.1 GameServer.ashx script.

    When place_id and place_load_url are both absent, the already loaded local
    document (Studio Test Server) is kept instead of loading a remote place.
    """
    place_url = place_load_url
    if not place_url and place_id is not None:
        place_url = f"{base_url.rstrip('/')}/Asset/?id={int(place_id)}"
    load_place = f"game:Load({_lua_str(place_url)})\n\n" if place_url else ""
    abuse_url = f"{base_url.rstrip('/')}/AbuseReport/InGameChatHandler.ashx"
    presence_helper = ""
    presence_join = ""
    presence_tick = ""
    presence_leave = ""
    if presence_url_prefix:
        presence_helper = (
            f"local _presenceBase = {_lua_str(presence_url_prefix)}\n"
            "local function reportPresence(action, uid)\n"
            "\tif uid and uid > 0 then\n"
            '\t\tpcall(function() game:HttpGet(_presenceBase .. "&action=" .. action .. "&userId=" .. tostring(uid), true) end)\n'
            "\tend\n"
            "end\n\n"
        )
        presence_join = "\treportPresence(\"join\", player.userId)\n\tlocal _hb = 0\n"
        presence_tick = (
            "\t\t_hb = _hb + 1\n"
            "\t\tif _hb >= 15 then\n"
            "\t\t\t_hb = 0\n"
            "\t\t\treportPresence(\"ping\", player.userId)\n"
            "\t\tend\n"
        )
        presence_leave = "\treportPresence(\"leave\", player.userId)\n"
    return (
        load_place
        + 'local ns = game:service("NetworkServer")\n'
        'local players = game:service("Players")\n'
        'local runService = game:service("RunService")\n'
        'local lighting = game:service("Lighting")\n'
        "\n"
        f"players.MaxPlayers = {int(max_players)}\n"
        f"players:SetAbuseReportUrl({_lua_str(abuse_url)})\n"
        'local _da = Instance.new("StringValue")\n'
        '_da.Name = "VentusAllowDropAccessories"\n'
        f'_da.Value = {_lua_str("1" if allow_drop_accessories else "0")}\n'
        "_da.Parent = lighting\n"
        "\n"
        + presence_helper
        + _build_clothing_helper_lua(base_url, local_emote_dir=local_emote_dir)
        + "\n"
        "bindWorkspaceAccessoryCollision()\n\n"
        "local function safeLoadCharacter(player, meta)\n"
        "\tlocal ok, err = pcall(function() player:LoadCharacter() end)\n"
        "\tif not ok then\n"
        '\t\tprint("LoadCharacter failed: " .. tostring(err))\n'
        '\t\tplayer.CharacterAppearance = ""\n'
        "\t\tplayer:LoadCharacter()\n"
        "\tend\n"
        "\tif player.Character then\n"
        "\t\tapplyAppearanceMeta(player.Character, meta)\n"
        "\t\tsaveCharacterJoints(player.Character)\n"
        "\t\tbindEmoteCharacterCancel(player.Character)\n"
        "\tend\n"
        "end\n"
        "\n"
        "players.PlayerAdded:connect(function(player)\n"
        + presence_join
        + "\tlocal cleanApp, meta = extractAppearanceMeta(player.CharacterAppearance)\n"
        "\tplayer.CharacterAppearance = cleanApp\n"
        "\tbindPlayerEmotes(player, meta)\n"
        "\tsafeLoadCharacter(player, meta)\n"
        "\twhile player.Parent == players do\n"
        "\t\twait(0.1)\n"
        + presence_tick
        + "\t\tif player.Character then\n"
        '\t\t\tlocal humanoid = player.Character:findFirstChild("Humanoid")\n'
        "\t\t\tif humanoid and humanoid.Health == 0 then\n"
        "\t\t\t\twait(5)\n"
        "\t\t\t\tif player.Parent == players then\n"
        "\t\t\t\t\tsafeLoadCharacter(player, meta)\n"
        "\t\t\t\tend\n"
        "\t\t\tend\n"
        "\t\tend\n"
        "\tend\n"
        + presence_leave
        + "end)\n"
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
    chat_mode: str = "safe",
    allow_drop_accessories: bool = True,
    emotes_menu: str = "",
    emotes_owned: str = "",
) -> str:
    """Generate 2007 Lua 5.1 Join.ashx script."""
    abuse_url = f"{base_url.rstrip('/')}/AbuseReport/InGameChatHandler.ashx"
    clean_chat_mode = "none" if (chat_mode or "").strip().lower() == "none" else "safe"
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
        'local cm = Instance.new("StringValue")\n'
        'cm.Name = "VentusChatMode"\n'
        f"cm.Value = {_lua_str(clean_chat_mode)}\n"
        "cm.Parent = player\n"
        'local da = Instance.new("StringValue")\n'
        'da.Name = "VentusAllowDropAccessories"\n'
        f'da.Value = {_lua_str("1" if allow_drop_accessories else "0")}\n'
        "da.Parent = player\n"
        'local em = Instance.new("StringValue")\n'
        'em.Name = "VentusEmotes"\n'
        f"em.Value = {_lua_str(emotes_menu)}\n"
        "em.Parent = player\n"
        'local eo = Instance.new("StringValue")\n'
        'eo.Name = "VentusEmotesOwned"\n'
        f"eo.Value = {_lua_str(emotes_owned)}\n"
        "eo.Parent = player\n"
        "\n"
        f"nc:Connect({_lua_str(server_host)}, {int(server_port)}, 0, 20)\n"
    )


def generate_visit_script(
    place_id: Optional[int],
    user_id: int,
    username: str,
    character_appearance: str,
    base_url: str,
    chat_mode: str = "safe",
    allow_drop_accessories: bool = True,
    emotes_menu: str = "",
    emotes_owned: str = "",
) -> str:
    """Generate 2007 Lua 5.1 Visit.ashx solo-play script.

    When place_id is None (Studio Test Solo launches the local test copy),
    skip game:Load so the document already opened by the client is kept.
    """
    place_url = f"{base_url.rstrip('/')}/Asset/?id={int(place_id)}" if place_id is not None else ""
    load_place = f"game:Load({_lua_str(place_url)})\n" if place_url else ""
    clean_chat_mode = "none" if (chat_mode or "").strip().lower() == "none" else "safe"
    return (
        load_place
        + 'local runService = game:service("RunService")\n'
        'local players = game:service("Players")\n'
        "\n"
        + _build_clothing_helper_lua(base_url)
        + "\n"
        f"local player = players:CreateLocalPlayer({int(user_id)})\n"
        f"player.Name = {_lua_str(username)}\n"
        'local cm = Instance.new("StringValue")\n'
        'cm.Name = "VentusChatMode"\n'
        f"cm.Value = {_lua_str(clean_chat_mode)}\n"
        "cm.Parent = player\n"
        'local da = Instance.new("StringValue")\n'
        'da.Name = "VentusAllowDropAccessories"\n'
        f'da.Value = {_lua_str("1" if allow_drop_accessories else "0")}\n'
        "da.Parent = player\n"
        'local em = Instance.new("StringValue")\n'
        'em.Name = "VentusEmotes"\n'
        f"em.Value = {_lua_str(emotes_menu)}\n"
        "em.Parent = player\n"
        'local eo = Instance.new("StringValue")\n'
        'eo.Name = "VentusEmotesOwned"\n'
        f"eo.Value = {_lua_str(emotes_owned)}\n"
        "eo.Parent = player\n"
        "bindWorkspaceAccessoryCollision()\n"
        f"local cleanApp, meta = extractAppearanceMeta({_lua_str(character_appearance)})\n"
        "player.CharacterAppearance = cleanApp\n"
        "bindPlayerEmotes(player, meta)\n"
        "player:LoadCharacter()\n"
        "applyAppearanceMeta(player.Character, meta)\n"
        "saveCharacterJoints(player.Character)\n"
        "bindEmoteCharacterCancel(player.Character)\n"
        "runService:Run()\n"
        "\n"
        "while true do\n"
        "\twait(0.1)\n"
        "\tif player.Character then\n"
        '\t\tlocal humanoid = player.Character:findFirstChild("Humanoid")\n'
        "\t\tif humanoid and humanoid.Health == 0 then\n"
        "\t\t\twait(5)\n"
        "\t\t\tplayer:LoadCharacter()\n"
        "\t\t\tapplyAppearanceMeta(player.Character, meta)\n"
        "\t\t\tsaveCharacterJoints(player.Character)\n"
        "\t\t\tbindEmoteCharacterCancel(player.Character)\n"
        "\t\tend\n"
        "\tend\n"
        "end\n"
    )


def generate_place_thumbnail_script(place_url: str, width: int, height: int) -> str:
    return (
        f"game:Load({_lua_str(place_url)})\n"
        f'return game:service("ThumbnailGenerator"):Click("PNG", {int(width)}, {int(height)}, false)\n'
    )


def generate_avatar_thumbnail_script(
    appearance_url: str, width: int, height: int, extra_lua: str = ""
) -> str:
    return (
        'local players = game:service("Players")\n'
        "local player = players:CreateLocalPlayer(0)\n"
        f"player.CharacterAppearance = {_lua_str(appearance_url)}\n"
        "player:LoadCharacter()\n"
        + (extra_lua + "\n" if extra_lua else "")
        + f'return game:service("ThumbnailGenerator"):Click("PNG", {int(width)}, {int(height)}, true)\n'
    )
