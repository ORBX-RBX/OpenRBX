# OpenRBX 2007 Revival Portal — Protocol Specification

> Authoritative engine protocol reference derived directly from `c:\OpenRBX\Client\` and `c:\OpenRBX\WebService\`.

---

## 1. Critical Engine Constraints & Gotchas

1. **`RBX::Http::trustCheck` blocks `localhost` / `127.0.0.1` by default** (`Client/App/util/Http.cpp:552-622`):
   - Every `RBX::Http` call (`ContentProvider` HTTP loads, `game:HttpGet`, `game:HttpPost`, `game:Load`, `game:Save`, `WebService` HTTP script URLs, `AuthenticationNegotiator`, `postMachineConfiguration`, `ErrorUploader`) calls `Http::trustCheck(url)`.
   - By default, `trustCheck` **only allows** `*.roblox.com`, `*.googlesyndication.com`, `about:blank`, `res:`, `javascript:`, and `jscript:`. Any other host (including `localhost` / `127.0.0.1`) throws `trust check failed for <url>`.
   - **Windows bypass**: Setting `DWORD SkipTrustCheck = 1` under `HKCU\Software\OpenRBX` or `HKLM\Software\OpenRBX` makes `trustCheck` return `true` for all URLs (cached once per process). On non-Windows, `readSkipTrustCheck()` always returns `false`.
   - **Recommendation for `@client-uri` / portal setup**: Either set `HKCU\Software\OpenRBX\SkipTrustCheck = 1` during setup/registration or patch `Http::trustCheck` to allow `localhost` / `127.0.0.1` / configured `BaseUrl`.
2. **`WebService` uses HTTP+JSON (`cpp-httplib` + `nlohmann::json`), NOT SOAP XML** (`WebService/WebService.cpp`).
3. **Network Version Password Must Match** (`Client/Network/Server.cpp:189`, `Client/Network/Client.cpp:64`):
   - Both `Player` (`Client/Common/VersionInfo.cpp`) and `WebService` (`WebService/Version.h`) initialize `RBX::Network::API::init("0, 3, 676, 0")`.
   - `NetworkServer` sets ENet incoming password to `API::version`; `NetworkClient` sends `API::version`. Mismatches trigger `ID_INVALID_PASSWORD` / `ConnectionRejected`.
4. **`Player.CharacterAppearance` expects semicolon-separated RBXM URLs, NOT a plain-text CharacterFetch endpoint** (`Client/Network/Player.cpp:296-329`):
   - `loadCharacterAppearance()` splits `CharacterAppearance` on `";"` and calls `ContentProvider::load()` (XML parser) on **each** token directly. See Section 5 for exact format.
5. **HTTP Status & Compression Requirements** (`Client/App/util/Http.cpp:262-284, 634-732`):
   - `User-Agent: Roblox`, `Accept-Encoding: gzip`, redirects followed (`CURLOPT_FOLLOWLOCATION = 1`).
   - **Strict `200` check**: Any HTTP status other than `200` throws `statusCode = <code>`.
   - `Http::get()` automatically retries once on any failure.
   - `Http::post(..., compress=true)` sends `Content-Encoding: gzip` with raw gzip-compressed body. For POST bodies `> 10000` bytes, it also adds `Roblox-Content-Size`, `Roblox-Content-First`, `Roblox-Content-Last`, and `Roblox-Content-Hash` (lowercase hex MD5).

---

## 2. Client & Server HTTP Endpoints

Base URL (`{baseUrl}`) is resolved at startup in priority order:
1. CLI flag `-BaseUrl <url>` / `/BaseUrl <url>`
2. `AppSettings.xml` `<BaseUrl>` tag (in executable directory)
3. Windows registry `HKLM\Software\OpenRBX\BaseUrl` (`REG_SZ`)

### 2.1 Engine Built-in HTTP Requests

| Method | Path & Query | Caller | Request Body / Headers | Expected Response |
| :--- | :--- | :--- | :--- | :--- |
| `POST` | `{baseUrl}/Game/MachineConfiguration.ashx` | Player & Studio startup (`AppSettings.cpp:176`) | Uncompressed `key:value;` stream of `DebugSettings` (`Profile`) + `RenderSettings` (`General`) properties | `200 OK` (body ignored; exceptions swallowed) |
| `POST` | `{baseUrl}/Error/Dmp.ashx?filename={path}` | `ErrorUploader.cpp:44` (Player/Studio crash reporting) | Gzip-compressed crash log bytes (or `"Empty!!!"`) | `200 OK` |
| `GET` | `{authUrl}?suggest={ticket}` | `AuthenticationNegotiator.cpp:29` via JS `window.external.RobloxAuthenticate(url, ticket)` | Header: `RBXAuthenticationNegotiation:{baseUrlHost}` | `200 OK`, body string (ignored by `CApp`) |
| `POST` | `{abuseReportUrl}` | `Players.cpp:253` (set via `Players:SetAbuseReportUrl(url)`) | Uncompressed XML: `<report userID="..."><comment>...</comment><messages><message userID="...">...</message></messages></report>` | `200 OK` |

### 2.2 Embedded WebBrowser / Dialog URLs (Player & Studio)

| URL | Caller | Notes |
| :--- | :--- | :--- |
| `{baseUrl}/Error/ReportDialog.aspx` | Player & Studio `reportCrashes()` | Modal HTML dialog |
| `{baseUrl}/AbuseReport/InGameChat.aspx` | Player & Studio `reportAbuse()` | Modal HTML dialog with `CWorkspaceExternal` |
| `{baseUrl}/Game/Help.aspx` | Player & Studio Help | HTML popup |
| `{baseUrl}/IDE/ClientToolbox.aspx[?Category={n}]` | Player & Studio `WebToolbox` | Toolbox browser |
| `{baseUrl}/IDE/Start.aspx` / `{baseUrl}/Start.aspx` | Studio `BrowserView` | Home page |
| `{baseUrl}/IDE/Upload.aspx`, `{baseUrl}/Game/Upload.aspx`, `{baseUrl}/UI/Save.aspx?type=Model` | Studio `HtmlDialog` | Save/upload dialogs (`CContent::Upload` POSTs gzipped RBXL/RBXM XML) |

### 2.3 Script & Asset Endpoints (Portal-Served)

Loaded via `-Script <url>`, `game:Load(url)`, `game:GetObjects(url)`, `game:Save(url)`, `game:HttpGet(url, sync)`, `game:HttpPost(url, data, sync)`, `Player.CharacterAppearance`, and `ContentProvider` (`Decal.Texture`, `SpecialMesh.MeshId`, `Sound.SoundId`, `ShirtGraphic.Graphic`, etc.):

| Method | Recommended Portal Route | Used By | Expected Response (`200 OK`) |
| :--- | :--- | :--- | :--- |
| `GET` | `/Asset/?id={assetId}` | `game:Load`, `game:GetObjects`, `ContentProvider`, `CharacterAppearance` | Raw asset bytes: RBXL/RBXM XML (`<roblox version="4">...`), PNG/JPG texture, `.mesh`, `.wav`/`.mp3` |
| `GET` | `/Asset/BodyColors.ashx?userId={id}` | `Player.CharacterAppearance` | RBXM XML containing a `<Item class="BodyColors">` (see Section 5.2) |
| `GET` | `/Asset/CharacterFetch.ashx?userId={id}` | Optional helper called by `join.ashx`/`gameserver.ashx` via `game:HttpGet(url, true)` | Plain-text semicolon-separated list of RBXM URLs (e.g. `http://127.0.0.1:8080/Asset/BodyColors.ashx?userId=1;http://127.0.0.1:8080/Asset/?id=100`) |
| `GET` | `/Game/Join.ashx` (or `/game/join.ashx`) | Player `-Script` launch; Studio Test | Plain-text Lua script (no `--rbxsig` signature needed in OpenRBX) |
| `GET` | `/Game/GameServer.ashx` (or `/game/gameserver.ashx`) | RCC/`WebService` job or host Player `-Script` | Plain-text Lua script |
| `GET` | `/Game/Visit.ashx` (or `/game/visit.ashx`) | Solo play / Studio Test Solo | Plain-text Lua script |
| `GET` | `/Login/Negotiate.ashx?suggest={ticket}` | `AuthenticationNegotiator` | `200 OK` (ticket validation / session token) |
| `POST` | `/Data/Upload.ashx` (or Studio upload target) | `game:Save(url)` / `CContent::Upload(url)` | Receives gzip-compressed RBXL/RBXM XML (`Content-Encoding: gzip`), returns `200 OK` |

> **Studio test launcher note** (`Client/Studio/RobloxDoc.cpp:185-228`): Studio launches the sibling Player executable (`Ventus.exe` / `Ventus`, **not** `VentusStudio.exe`) and invokes `{baseUrl}/game/visit.ashx`, `{baseUrl}/game/gameserver.ashx`, and `{baseUrl}/game/join.ashx?studioPlayer=1` / `game/join.ashx?studioPlayer=2`. The Player opens a local test copy (`Test/Visit.rbxl` / `Test/Server.rbxl`) first and Studio does not pass `placeId`; `/Game/Visit.ashx` and `/Game/GameServer.ashx` must omit `game:Load(...)` when no `placeId` is supplied so the local map is kept. `/Game/Join.ashx` without a `placeId` is a Studio local test join: it must target `127.0.0.1` on the portal's default game-server port, use distinct synthetic local test identities (`Player1` / `Player2` with reserved numeric IDs, ignoring any session cookie) so the test players never collide with Guest or each other, and use HTTP appearance URLs, even when the portal host materializes `file://` assets for production servers. Older Studio builds (no `studioPlayer` marker, `UserID=0` for the second player) are mapped to the same `Player1` / `Player2` identities. The Player also strips a legacy leading `game:Load(...)` from `visit.ashx`/`gameserver.ashx` when launched with a local document, keeping Studio tests working with older deployed portals. Making `/game/*.ashx` case-insensitive on the portal supports both Studio and Portal launches.

---

## 3. WebService (RCCService Replacement) API Specification

**Protocol**: **HTTP/1.1 + JSON** (`cpp-httplib` + `nlohmann::json`) — **NOT SOAP XML**.
- **Source**: `c:\OpenRBX\WebService\WebService.cpp`, `WebService.h`, `ThumbnailGenerator.cpp`, `Version.h`
- **Default Bind**: `127.0.0.1:64989`
- **CLI Usage**: `WebService.exe [--host address] [--port number] [--content folder]`
- **Version**: `WEBSERVICE_VERSION_STRING = "0, 3, 676, 0"` (reported by `/version` & `/status` as `"0.3.676.0"`).

### 3.1 Security Pre-Routing Rules (`WebService.cpp:488-495`)

Every request is rejected with `403 {"error": "forbidden"}` if:
- The request includes an `Origin` header (blocks browser CORS requests), **OR**
- `WebService` is bound to a loopback address (`127.0.0.1`, `localhost`, `::1`, `[::1]`) and the `Host` header hostname is **not** loopback.

### 3.2 Error Responses

All responses have `Content-Type: application/json`:
- `400`: `{"error": "<nlohmann::json::exception message>"}` (malformed JSON or missing required field)
- `403`: `{"error": "forbidden"}` (pre-routing security rejection)
- `500`: `{"error": "<std::exception message>"}` (e.g., `"Job <id> not found"`, Lua runtime error)

### 3.3 Script Execution Object Schema

Used in `PUT /jobs/:id`, `POST /jobs/:id/execute`, and `POST /jobs/:id/batch`:

```json
{
  "name": "optional-script-name",
  "script": "local x = ...; return x",
  "arguments": [123, "hello", true, [1, 2]]
}
```

- `name` (string, optional, default `""`): Script chunk name.
- `script` (string, optional, default `""`): Inline Lua source **OR** an `http://` / `https://` URL (if `ContentProvider::isHttpUrl(code)` is true, `WebService` fetches the Lua source via `ContentProvider::getContent()`).
- `arguments` (array, optional): Passed as Lua varargs (`...`). Supported JSON types: numbers (converted to `double`), booleans, strings, and nested arrays (up to depth `10`; JSON objects/nulls are ignored/nil).
- **Security Identity**: Scripts execute under `RBX::Security::TrustedWebService` (full `Administrator` / `NeedTrustedCaller` access).
- **Return Value**: Lua return tuple serialized as a JSON array (`int`, `float`, `double`, `bool`, `string`, `ContentId` -> `string`, nested `std::vector<Value>` -> JSON array up to depth `10`, anything else -> `null`).

### 3.4 Complete Route Reference

| Method | Route | Request Body | Response (`200 OK`) | Behavior |
| :--- | :--- | :--- | :--- | :--- |
| `GET` | `/version` | *(none)* | `{"version": "0.3.676.0"}` | Returns dot-formatted version |
| `GET` | `/status` | *(none)* | `{"version": "0.3.676.0", "environmentCount": 0}` | Returns version and active job count |
| `GET` | `/messages` | Query: `?maxCount=1000` (optional) | `{"messages": [{"type": 0, "time": 123.4, "text": "..."}]}` | **Drains** stdout log queue (max 1000 buffered) |
| `GET` | `/jobs` | *(none)* | `{"jobs": ["job-1", "job-2"]}` | Lists all open job IDs |
| `DELETE` | `/jobs` | *(none)* | `{}` | Closes all open jobs |
| `POST` | `/jobs/close-timedout` | *(none)* | `{"closed": 1}` | Closes jobs where `expiration < now` |
| `POST` | `/jobs/close-orphaned` | `{"activeJobs": ["job-1"]}` | `{"closed": 1}` | Closes jobs not in `activeJobs` |
| `PUT` | `/jobs/:id` | `{"script": {...}, "timeout": 60.0}` | `{"result": [...]}` | **OpenJob**: Creates `DataModel`, sets expiration (`now + timeout` sec), executes `script`, keeps job open |
| `POST` | `/jobs/:id/execute` | `{"script": {...}}` | `{"result": [...]}` | **Execute**: Runs `script` in existing job's `DataModel` |
| `POST` | `/jobs/:id/batch` | `{"script": {...}, "timeout": 60.0}` | `{"result": [...]}` | **BatchJob**: `openJob` + `closeJob` in one call (ideal for thumbnails) |
| `POST` | `/jobs/:id/touch` | `{"timeout": 60.0}` | `{}` | **RenewLease**: Resets expiration to `now + timeout` seconds |
| `GET` | `/jobs/:id/timeout` | *(none)* | `{"timeout": 42.5}` | Remaining seconds before expiration (negative if expired) |
| `DELETE` | `/jobs/:id` | *(none)* | `{}` | **CloseJob**: Closes `DataModel` and removes job (no-op if not found) |

### 3.5 ThumbnailGenerator API (`WebService/ThumbnailGenerator.cpp`)

`ThumbnailGenerator` is registered as an `RBX::Service` inside `WebService` and renders offscreen using **Lavapipe** (software Vulkan, no GPU required). Both methods require `NeedTrustedCaller` (granted to `TrustedWebService`).

| Lua Method | Signature | Returns |
| :--- | :--- | :--- |
| `Click` | `game:GetService("ThumbnailGenerator"):Click(fileType, width, height, hideSky)` | Base64-encoded image string (no newlines). `fileType`: `"PNG"`, `"JPEG"`, `"BMP"`, `"TGA"` (via `G3D::GImage::stringToFormat`). When `hideSky == true` and `fileType == "PNG"`, renders transparent alpha background (`Color4(0,0,0,0)`) and frames the scene via `workspace:setImageServerView`. |
| `ClickTexture` | `game:GetService("ThumbnailGenerator"):ClickTexture(textureId, fileType, width, height)` | Base64-encoded 2D image string of `textureId` (e.g. decal/shirt graphic URL or `rbxasset://...`). |

**Example Batch Thumbnail Request (`POST http://127.0.0.1:64989/jobs/thumb-1/batch`)**:
```json
{
  "timeout": 30,
  "script": {
    "name": "RenderPlace",
    "script": "game:Load('http://127.0.0.1:8080/Asset/?id=1')\nreturn game:GetService('ThumbnailGenerator'):Click('PNG', 420, 230, false)",
    "arguments": []
  }
}
```
Response: `{"result": ["iVBORw0KGgoAAAANSUhEUgAA..."]}` (decode base64 to raw PNG bytes).

**Avatar Thumbnail Pattern**:
```lua
local players = game:GetService("Players")
local player = players:CreateLocalPlayer(0)
player.CharacterAppearance = "http://127.0.0.1:8080/Asset/BodyColors.ashx?userId=1;http://127.0.0.1:8080/Asset/?id=100"
player:LoadCharacter()
return game:GetService("ThumbnailGenerator"):Click("PNG", 352, 352, true)
```

---

## 4. Lua Join, Host & Visit Script Contracts

### 4.1 Execution Contexts & Security

- **Player `-Script <file-or-url>`** (`Client/Player/RobloxDoc.cpp:139-163`):
  - If argument starts with `http://` or `https://`, downloaded to local cache via `ContentProvider::getFile()`.
  - Executed via `ScriptContext::executeInNewThread(RBX::Security::LocalGUI, ...)` — has `Administrator` / `NeedTrustedCaller` permissions.
- **WebService Job** (`WebService/WebService.cpp:329`):
  - Executed under `RBX::Security::TrustedWebService` — has `Administrator` / `NeedTrustedCaller` permissions.
- **NetworkServer / NetworkClient / Players / Player Reflected APIs**:
  - `NetworkServer`: `Start(port, threadSleepTime=30)`, `Stop(blockDuration=1000)`, `GetClientCount()`, signal `IncommingConnection(peer, replicator)` *(exact spelling: double `m`)*.
  - `NetworkClient`: `Connect(server, serverPort, clientPort, threadSleepTime=30)`, `Disconnect(blockDuration=3000)`, signals `ConnectionAccepted(peer, replicator)`, `ConnectionRejected(peer)`, `ConnectionFailed(peer, code)`.
  - `NetworkReplicator`: `RequestCharacter()`, `SendMarker()` (returns `NetworkMarker` with signal `Received()`), `CloseConnection()`, `GetPlayer()`, signal `Disconnection(peer, lostConnection)`.
  - `Players`: `CreateLocalPlayer(userId)`, `GetPlayerByID(userID)`, `GetPlayers()` / `players()`, `GetPlayerFromCharacter(char)`, `SetAbuseReportUrl(url)`, `Chat(msg)`, `ReportAbuse(player, msg)`, properties `LocalPlayer`, `MaxPlayers` (default `12`), `NumPlayers`, signals `PlayerAdded(player)`, `PlayerRemoving(player)`.
  - `Player`: `LoadCharacter()`, `RemoveCharacter()`, `SetUnder13(bool)`, `SetSuperSafeChat(bool)`, properties `Name` *(requires Administrator to set)*, `userId`, `Character`, `CharacterAppearance`, `TeamColor`, `Neutral`, `Under13`, `SuperSafeChat`, signals `Chatted(msg, recipient)`, `Idled(time)`.
  - `DataModel` (`game`): `Load(url)`, `Save(url)`, `GetObjects(url)`, `HttpGet(url, synchronous=false)`, `HttpPost(url, data, synchronous=false)`, `SetMessage(msg)`, `ClearMessage()`, `SetMessageBrickCount()`, `ClearContent()`, `Close()`.

### 4.2 Reference `gameserver.ashx` (Hosted via WebService or Player)

Derived from `build/game/gameserver.ashx`, `Server.cpp`, and `Players.cpp`:
```lua
local placeId, port, baseUrl = ... -- or template-substituted by portal
if placeId then
    game:Load(baseUrl .. "/Asset/?id=" .. placeId)
end

local ns = game:GetService("NetworkServer")
local players = game:GetService("Players")
local runService = game:GetService("RunService")

players.PlayerAdded:connect(function(player)
    player:LoadCharacter()
    while player.Parent == players do
        wait(0.1)
        if player.Character then
            local humanoid = player.Character:findFirstChild("Humanoid")
            if humanoid and humanoid.Health == 0 then
                wait(5)
                if player.Parent == players then
                    player:LoadCharacter()
                end
            end
        end
    end
end)

ns:Start(port or 53640, 20)
runService:Run()
```
> Note: On `ID_REQUEST_CHARACTER` from a client (`replicator:RequestCharacter()`), `Server::ClientProxy` also calls `remotePlayer->loadCharacter()` (`Server.cpp:114-138`).

### 4.3 Reference `join.ashx` (Client Join Script)

Derived from `build/game/join.ashx`, `Client.cpp`, `Player.cpp`:
```lua
local nc = game:GetService("NetworkClient")
local players = game:GetService("Players")

game:SetMessage("Connecting to server...")

nc.ConnectionAccepted:connect(function(peer, replicator)
    game:SetMessageBrickCount()
    local marker = replicator:SendMarker()
    marker.Received:connect(function()
        game:ClearMessage()
    end)
    replicator.Disconnection:connect(function(peer, lostConnection)
        game:SetMessage("You have lost the connection to the game")
    end)
end)

nc.ConnectionRejected:connect(function()
    game:SetMessage("This game is not available. Please try another")
end)

nc.ConnectionFailed:connect(function(peer, code)
    game:SetMessage("Failed to connect to the Game. (ID=" .. tostring(code) .. ")")
end)

local player = players:CreateLocalPlayer(USER_ID)
player.Name = "USERNAME"
player.CharacterAppearance = "http://127.0.0.1:8080/Asset/BodyColors.ashx?userId=USER_ID;http://127.0.0.1:8080/Asset/?id=HAT_ID"
player:SetSuperSafeChat(false)
player:SetUnder13(false)

nc:Connect("SERVER_HOST", SERVER_PORT, 0, 20)
```
> **Important**: Set `player.Name` and `player.CharacterAppearance` **before** `nc:Connect(...)` so the replicated `Player` instance carries them when `PlayerAdded` fires on the server.

### 4.4 Reference `visit.ashx` (Solo Play)

```lua
game:Load("http://127.0.0.1:8080/Asset/?id=PLACE_ID")
local runService = game:GetService("RunService")
local players = game:GetService("Players")

local player = players:CreateLocalPlayer(USER_ID)
player.Name = "USERNAME"
player.CharacterAppearance = "http://127.0.0.1:8080/Asset/BodyColors.ashx?userId=USER_ID"
player:LoadCharacter()
runService:Run()

while true do
    wait(0.1)
    if player.Character then
        local humanoid = player.Character:findFirstChild("Humanoid")
        if humanoid and humanoid.Health == 0 then
            wait(5)
            player:LoadCharacter()
        end
    end
end
```

---

## 5. CharacterAppearance, Asset XML & AppSettings.xml

### 5.1 How `Player::loadCharacter()` & `CharacterAppearance` Work (`Client/Network/Player.cpp:296-401`)

1. Loads base rig from local content folder:
   - `rbxasset://fonts\character.rbxm`
   - `rbxasset://fonts\humanoidSound.rbxm`
   - `rbxasset://fonts\humanoidHealth.rbxm`
   - `rbxasset://fonts\humanoidAnimate.rbxm`
2. Calls `loadCharacterAppearance()`:
   - Splits `player.CharacterAppearance` string by `";"`.
   - For **each** token, calls `ContentProvider::singleton().load(ContentId(token), instances)` which parses RBXM XML via `TextXmlParser` + `SerializerV2`.
   - Every root `<Item>` loaded **must** be a subclass of `CharacterAppearance` (`BodyColors`, `Shirt`, `ShirtGraphic`, `Skin`) or `Accoutrement` (`Hat`, `Accoutrement`). Any other class throws `"Attempt to add a non-CharacterAppearance/Accoutrement object to a character"`.
   - **Precedence**: `Skin` overrides `BodyColors`; `Shirt` overrides torso/arm colors from `BodyColors`/`Skin` and applies `Graphic` decal to Torso.

### 5.2 Exact XML Schemas for Character Appearance Assets

**`BodyColors` (`/Asset/BodyColors.ashx?userId={id}`)** (`CharacterAppearance.cpp:33-57`):
```xml
<roblox xmlns:xmime="http://www.w3.org/2005/05/xmlmime" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="http://www.roblox.com/roblox.xsd" version="4">
	<External>null</External>
	<External>nil</External>
	<Item class="BodyColors">
		<Properties>
			<int name="HeadColor">24</int>
			<int name="LeftArmColor">24</int>
			<int name="LeftLegColor">119</int>
			<string name="Name">Body Colors</string>
			<int name="RightArmColor">24</int>
			<int name="RightLegColor">119</int>
			<int name="TorsoColor">23</int>
			<bool name="archivable">true</bool>
		</Properties>
	</Item>
</roblox>
```

**`ShirtGraphic` (2007 T-Shirt)** (`CharacterAppearance.cpp:11-17`):
```xml
<roblox version="4">
	<External>null</External>
	<External>nil</External>
	<Item class="ShirtGraphic">
		<Properties>
			<Content name="Graphic"><url>http://127.0.0.1:8080/Asset/?id=TEXTURE_ID</url></Content>
			<string name="Name">Shirt Graphic</string>
		</Properties>
	</Item>
</roblox>
```

**`Hat` (`Accoutrement`)**: `<Item class="Hat">` containing `<CoordinateFrame name="AttachmentPoint">` and a child `<Item class="Part">` named `Handle` with optional `<Item class="SpecialMesh">`.

### 5.3 `AppSettings.xml` Format (`Client/Common/AppSettings.cpp:98-174`)

Located beside the Player/Studio executable (e.g. `c:\OpenRBX\build\AppSettings.xml`):
```xml
<Settings>
	<BaseUrl>http://127.0.0.1:8080</BaseUrl>
	<ContentFolder>content</ContentFolder>
	<SilentCrashReport>false</SilentCrashReport>
</Settings>
```
- `BaseUrl`: Used if `-BaseUrl` CLI flag was not supplied. Do **not** include a trailing slash (client appends `"/Game/..."`, `"/Error/..."`, etc.).
- `ContentFolder`: Relative to executable directory; resolved and passed to `ContentProvider::setAssetFolder()`.
- `SilentCrashReport` (Windows only): `"1"` or `"true"` (case-insensitive).

---

## 6. CLI Arguments & Auth Negotiation

### 6.1 Current CLI Arguments (`Client/Common/CommandLineInfo.cpp`, `Client/Player/Roblox.cpp`)

Flags accept `-` prefix (and `/` on Windows) and are **case-insensitive**:

| Flag | Argument | Effect |
| :--- | :--- | :--- |
| `-BaseUrl` | `<url>` | Sets `m_baseUrl` (overrides `AppSettings.xml` and registry) |
| `-Script` | `<file-or-url>` | Appends to `scripts` list; executed sequentially after document load via `CRobloxDoc::executeScriptFile()` (`Security::LocalGUI`). Supports local paths and `http://`/`https://` URLs. |
| `[fileName]` | *(positional)* | Opens `.rbxl` local file (`FileOpen`) instead of blank document (`FileNew`). |
| `-No3D` | *(none)* | Sets `no3D = true` |
| `-Browser` | *(none)* | Sets `browser = true` |
| `-Register` / `-Regserver` | *(none)* | Sets `shellCommand = AppRegister` (Player currently returns `false` and exits without registering anything) |
| `-Unregister` / `-Unregserver` | *(none)* | Sets `shellCommand = AppUnregister` (Player currently returns `false` and exits) |
| `-Embedding`, `-Automation`, `-dde`, `-p`, `-pt` | *(legacy COM/print)* | Legacy MFC/COM flags |

> **Gap for `@client-uri`**: `CommandLineInfo.cpp` and `Player/Roblox.cpp` do **not** currently parse custom URI protocol arguments (e.g. `openrbx://...` or `roblox-player:...`), nor do they register a Windows `HKCU\Software\Classes\<scheme>` protocol handler on `-Register`.

### 6.2 Authentication Negotiation (`Client/Common/AuthenticationNegotiator.cpp`, `Client/Common/App.cpp`)

- **Trigger**: Exposed to embedded web views via `window.external.RobloxAuthenticate(url, ticket)` in `CApp::Call()` (`App.cpp:146-160`).
- **Behavior**:
  1. Checks `isNegotiationSupported()` (Windows Vista+ `dwMajorVersion >= 6`, or always `true` on non-Windows).
  2. Builds request URL: `{url}?suggest={ticket}` (if `ticket` is non-null).
  3. Sends `GET` via `RBX::Http` with custom header: `RBXAuthenticationNegotiation:{hostName(siteBaseUrl)}`.
  4. Returns response body string (or `""` on error). `CApp` discards the return value and returns `null` to JS.
- **Note**: `CApp` also exposes `CreateGame(windowType)` (`0` = new workspace, `2` = play workspace), `LaunchIDE()`, `Version`, `ID` (MD5 of network adapter names), `ClearFileCache()`, and crash log methods. `CWorkspaceExternal` exposes `Insert(url)`, `Write()`, `WriteSelection()`, `ExecScript(script, ...)`, `ExecUrlScript(url, ...)`, and `Close()`. All `CreateGame` / `CWorkspaceExternal` calls enforce `RBX::Http::trustCheck(siteUrl)`.

---

## 7. OpenRBX Studio Toolbox, Publish/Upload & Start Page

### 7.1 Studio Embedded Browser URLs

| Feature | Exact URL | `window.external` Object | Source |
| :--- | :--- | :--- | :--- |
| **Toolbox** (default) | `{baseUrl}/IDE/ClientToolbox.aspx` | `CWorkspaceExternal` | `Client/Studio/WebToolbox.cpp:34` |
| **Toolbox** (category) | `{baseUrl}/IDE/ClientToolbox.aspx?Category={int}` | `CWorkspaceExternal` | `Client/Studio/WebToolbox.cpp:22` |
| **File -> Publish to ROBLOX** | `{baseUrl}/IDE/Upload.aspx` | `CWorkspaceExternal` | `Client/Studio/HtmlDialog.cpp:127`, `RobloxDoc.cpp:536` |
| **Close Modified Visit Place** | `{baseUrl}/Game/Upload.aspx` | `CWorkspaceExternal` | `Client/Studio/HtmlDialog.cpp:132`, `RobloxDoc.cpp:757` |
| **File -> Publish Selection to ROBLOX** | `{baseUrl}/UI/Save.aspx?type=Model` | `CWorkspaceExternal` | `Client/Studio/HtmlDialog.cpp:137`, `RobloxDoc.cpp:542` |
| **Start Page (IDE)** | `{baseUrl}/IDE/Start.aspx` | `CBrowserViewExternal` (`IsRobloxIDE = true`, `GetApp() -> CApp`) | `Client/Studio/BrowserView.cpp:238` |
| **Play Browser Start Page** | `{baseUrl}/Start.aspx` | `CBrowserViewExternal` (`IsRobloxIDE = false`, `GetApp() -> CApp`) | `Client/Studio/BrowserView.cpp:243` |

### 7.2 `window.external` JS Bridge Calls

**Toolbox (`CWorkspaceExternal`)**:
- `window.external.Insert(assetUrl)` — Synchronous call (`Workspace.cpp:270-283`). Checks `Http::trustCheck(assetUrl)`, fetches RBXM XML via `ContentProvider::getContent`, parses with `SerializerV2`, and inserts into `Workspace` (`INSERT_TO_3D_VIEW`). No `Drag()` method exists in OpenRBX; click-to-insert calls `window.external.Insert(url)`.

**Publish / Upload Dialogs (`CWorkspaceExternal` + `CContent`)**:
- `var content = window.external.Write();` — Serializes the entire `DataModel` to RBXL XML (`TextXmlWriterWithEmbeddedContent`) and returns a wrapped `CContent` object (`Workspace.cpp:284-298`).
- `var content = window.external.WriteSelection();` — Serializes only the currently selected instances to RBXM XML and returns a wrapped `CContent` object.
- `content.Upload(uploadUrl);` — Checks `Http::trustCheck(uploadUrl)`, then executes `RBX::Http(uploadUrl).post(m_stream, /*compress=*/true, response)` (`Content.cpp:17-31`):
  - **HTTP Method**: `POST`
  - **Headers**: `User-Agent: Roblox`, `Accept-Encoding: gzip`, **`Content-Encoding: gzip`**, plus `Roblox-Content-Size`, `Roblox-Content-First`, `Roblox-Content-Last`, `Roblox-Content-Hash` (MD5) when compressed size `> 10000` bytes.
  - **Body**: Raw gzip-compressed RBXL/RBXM XML.
  - **Expected Response**: **HTTP `200 OK`** (any other status throws `statusCode = <code>` back to JS as an `Error`; response body is ignored).
  - **Cookie Isolation Gotcha**: Studio dialogs render in WebView2 (separate Chromium cookie jar from `RBX::Http`'s in-memory `CURLSH`). Do **not** rely solely on `.ROBLOSECURITY` cookies inside `content.Upload(uploadUrl)` — embed a short-lived upload auth token in `uploadUrl` (e.g. `{baseUrl}/Data/Upload.ashx?placeId=1&token=<token>`).
- **Closing Modal Dialogs**: Calling `window.close()` closes the dialog (`WebBrowser.cpp:96-99`). If an element `<input type="hidden" id="DialogResult" value="1">` exists (`IDOK = 1`, `IDCANCEL = 2`), `DoModal()` returns that integer (important for `/Game/Upload.aspx` which checks `DoModal() == IDOK`).

