# OpenRBX Avatar Items Implementation Plan (Hats, Shirts, T-Shirts, Pants & Accessories)

> **Status**: Plan Only (no C++ or Portal code modified).  
> Derived directly from the Dec 2007 OpenRBX C++ engine (`Client/App/v8datamodel/`, `Client/Network/Player.cpp`, `Client/App/humanoid/`).

---

## 1. Dec 2007 OpenRBX Engine Support Matrix

`Player::loadCharacterAppearance()` (`Client/Network/Player.cpp:93-104, 296-329`) splits `player.CharacterAppearance` on `";"`, fetches each URL as RBXM XML via `ContentProvider::load()`, and parents each root `<Item>` to `player.Character`. **`setAppearanceParent()` strictly accepts ONLY `CharacterAppearance*` or `Accoutrement*`** — any other root class throws an exception.

| Item Type | Engine Class | Dec 2007 Status | Exact Properties / Behavior | C++ Work Needed |
| :--- | :--- | :--- | :--- | :--- |
| **Body Colors** | `BodyColors` (`CharacterAppearance`) | **Ready** | `HeadColor`, `TorsoColor`, `LeftArmColor`, `RightArmColor`, `LeftLegColor`, `RightLegColor` (`BrickColor` int). | None (already live). |
| **T-Shirt** | `ShirtGraphic` (`CharacterAppearance`) | **Ready** | `Graphic` (`TextureId`). Finds `Torso`'s `Decal` (from `character.rbxm`) and sets its texture. | **None** — works out-of-the-box! |
| **Hats** | `Hat` (`Accoutrement`) | **Ready** | `AttachmentPoint` (`CoordinateFrame`) + child `Part` named `Handle` (with optional `SpecialMesh`: `MeshType`, `MeshId`, `TextureId`, `Scale`, `VertexColor`). Welds `Handle` to `Head` via `humanoid->getTopOfHead()`. Multiple hats can be semicolon-chained in `CharacterAppearance`. | **None** for loading/wearing! *(Note: `Accoutrement::write()` checks `Accoutrement::writeUnlocked` — if Studio `Publish Selection` is used to export a `Hat`, ensure `writeUnlocked` is enabled during selection export or export via Portal upload.)* |
| **2007 Solid-Color Shirt** | `Shirt` (`ShirtGraphic` -> `CharacterAppearance`) | **Ready** | `LeftSleeveColor`, `RightSleeveColor`, `TorsoColor` (`BrickColor`) + inherited `Graphic` (`TextureId`). Overrides `BodyColors` on torso/arms. | **None** (classic 2007 solid-color shirt only). |
| **Faces** | `Decal` on `Head` | **Partial** | `character.rbxm` already has `Head.face` (`Decal`), **but** `Player.cpp:93-104` rejects `Decal` in `CharacterAppearance`. | **Tiny C++ (~25 lines)** OR server Lua: add `Face` (`CharacterAppearance` subclass) or handle `Decal` inside `setAppearanceParent()` to replace `Head.face.Texture`. |
| **UV-Mapped Shirts (2008+)** | *(None)* | **Not in engine** | Dec 2007 `Shirt` has no `ShirtTemplate` property, and `Humanoid`/`PartInstance` has no 585×559 clothing UV compositor. | **Medium C++**: Add `ShirtTemplate` (`TextureId`) + 6-face UV-sliced limb/torso texture compositing (or per-face decals/custom mesh UVs) in `Client/Rendering/` & `CharacterAppearance.cpp`. |
| **Pants (2008+)** | *(None)* | **Not in engine** | No `Pants` class exists in Dec 2007 OpenRBX. | **Medium C++**: Add `Pants` (`CharacterAppearance` subclass with `PantsTemplate`) sharing the same clothing UV compositor as UV-mapped Shirts (or solid-color `Pants` with `LeftLegColor`/`RightLegColor`/`TorsoColor` as a lightweight interim option). |
| **Non-Head Accessories** (Back, Shoulder, Waist, Front, Neck) | `Accoutrement` | **Head-only** | `Accoutrement::upTo_Equipped()` (`Accoutrement.cpp:259-271`) hardcodes `humanoid->getHead()` and `humanoid->getTopOfHead()`. | **Small C++ (~40 lines)**: Add an `AttachmentPart` property (e.g. `Head`, `Torso`, `LeftArm`, `RightArm`, `LeftLeg`, `RightLeg`) on `Accoutrement` (or a new `Accessory` subclass) so `upTo_Equipped()` welds to the target body part. |

---

## 2. Portal Database Schema (SQLite, Safe Migration)

Add three tables via `CREATE TABLE IF NOT EXISTS` (zero impact on existing `users`, `places`, `models`):

```sql
CREATE TABLE IF NOT EXISTS catalog_items (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    creator_id    INTEGER NOT NULL REFERENCES users(id),
    name          TEXT NOT NULL,
    description   TEXT NOT NULL DEFAULT '',
    item_type     TEXT NOT NULL, -- 'tshirt' | 'hat' | 'face' | 'shirt' | 'pants' | 'accessory'
    asset_id      INTEGER NOT NULL, -- FK or unified ID served by /Asset/?id=<asset_id>
    texture_blob  BLOB,             -- raw PNG/JPG for T-Shirt/Face/Shirt/Pants/Hat texture
    texture_mime  TEXT,
    mesh_blob     BLOB,             -- optional .mesh file for FileMesh hats/accessories
    rbxm_blob     BLOB,             -- full RBXM XML (for Hats/Accessories uploaded as .rbxm)
    thumb_blob    BLOB,             -- cached WebService 3D/2D PNG thumbnail (or uploaded)
    price         INTEGER NOT NULL DEFAULT 0, -- 0 = Free (or future Tickets/Robux)
    is_public     INTEGER NOT NULL DEFAULT 1,
    created_at    TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS user_inventory (
    user_id       INTEGER NOT NULL REFERENCES users(id),
    item_id       INTEGER NOT NULL REFERENCES catalog_items(id),
    acquired_at   TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (user_id, item_id)
);

CREATE TABLE IF NOT EXISTS user_equipped (
    user_id       INTEGER NOT NULL REFERENCES users(id),
    item_id       INTEGER NOT NULL REFERENCES catalog_items(id),
    slot          TEXT NOT NULL, -- 'tshirt' | 'hat1' | 'hat2' | 'hat3' | 'face' | 'shirt' | 'pants' | 'accessory'
    PRIMARY KEY (user_id, slot)
);
```

- **Slot limits**: Max 1 `tshirt`, 1 `face`, 1 `shirt`, 1 `pants`, up to 3 `hat` slots (`hat1`–`hat3`), plus optional `accessory` slots.

---

## 3. RBXM XML Templates & `CharacterAppearance` Serialization

### 3.1 `CharacterAppearance` String Format

Portal constructs `player.CharacterAppearance` (used by `join.ashx`, `visit.ashx`, and `render_avatar_thumbnail()`) as a semicolon-separated list of RBXM URLs:

```text
https://rbx.tiruse.uk/Asset/BodyColors.ashx?userId=1;https://rbx.tiruse.uk/Asset/?id=101;https://rbx.tiruse.uk/Asset/?id=205
```

- Always put `BodyColors.ashx` **first**, followed by equipped `ShirtGraphic` / `Shirt` / `Pants` / `Face` / `Hat` URLs.
- `/Asset/CharacterFetch.ashx?userId={id}` returns the exact same semicolon-separated string as `text/plain` for compatibility.

### 3.2 Exact RBXM XML Templates Served by `/Asset/?id={id}`

**T-Shirt (`ShirtGraphic` — Ready Today)**:
```xml
<roblox version="4">
	<External>null</External>
	<External>nil</External>
	<Item class="ShirtGraphic">
		<Properties>
			<Content name="Graphic"><url>https://rbx.tiruse.uk/Asset/?id={TEXTURE_ASSET_ID}</url></Content>
			<string name="Name">Shirt Graphic</string>
		</Properties>
	</Item>
</roblox>
```

**Hat (`Hat` + `Part[Handle]` + `SpecialMesh` — Ready Today)**:
```xml
<roblox version="4">
	<External>null</External>
	<External>nil</External>
	<Item class="Hat">
		<Properties>
			<CoordinateFrame name="AttachmentPoint">
				<X>0</X><Y>0</Y><Z>0</Z>
				<R00>1</R00><R01>0</R01><R02>0</R02>
				<R10>0</R10><R11>1</R11><R12>0</R12>
				<R20>0</R20><R21>0</R21><R22>1</R22>
			</CoordinateFrame>
			<string name="Name">{HAT_NAME}</string>
		</Properties>
		<Item class="Part">
			<Properties>
				<string name="Name">Handle</string>
				<Vector3 name="size"><X>2</X><Y>1</Y><Z>2</Z></Vector3>
				<int name="BrickColor">24</int>
				<bool name="CanCollide">false</bool>
			</Properties>
			<Item class="SpecialMesh">
				<Properties>
					<token name="MeshType">5</token> <!-- 5 = FileMesh (or 0=Head, 2=Cylinder, 3=Sphere) -->
					<Content name="MeshId"><url>https://rbx.tiruse.uk/Asset/?id={MESH_ASSET_ID}</url></Content>
					<Content name="TextureId"><url>https://rbx.tiruse.uk/Asset/?id={TEX_ASSET_ID}</url></Content>
					<Vector3 name="Scale"><X>1</X><Y>1</Y><Z>1</Z></Vector3>
					<Vector3 name="VertexColor"><X>1</X><Y>1</Y><Z>1</Z></Vector3>
				</Properties>
			</Item>
		</Item>
	</Item>
</roblox>
```
*(When a `.rbxm` hat is uploaded directly from Studio or web, serve the validated `.rbxm` XML directly after rewriting any local `rbxasset://` or embedded texture/mesh references if needed.)*

**Face (`Face` or `Decal` — Phase 1b with small C++ hook)**:
```xml
<roblox version="4">
	<External>null</External>
	<External>nil</External>
	<Item class="Decal">
		<Properties>
			<token name="Face">5</token> <!-- Front -->
			<string name="Name">face</string>
			<Content name="Texture"><url>https://rbx.tiruse.uk/Asset/?id={FACE_TEXTURE_ID}</url></Content>
		</Properties>
	</Item>
</roblox>
```

---

## 4. 2007 Catalog, Character UI & Studio Upload Flow

1. **Catalog (`/catalog`)**:
   - Classic 2007 category sidebar: **Hats**, **T-Shirts**, **Shirts**, **Pants**, **Faces**, **Accessories**.
   - Item detail page (`/item/<id>`): 3D/2D thumbnail (rendered via `WebService` `ThumbnailGenerator:Click` / `ClickTexture`), creator link, **Take / Get Free** button (adds to `user_inventory`), and **Wear** shortcut.
   - Upload page (`/catalog/create`):
     - **T-Shirt / Face / Shirt / Pants**: Upload PNG/JPG image + Name/Description -> Portal auto-generates the RBXM wrapper and renders a thumbnail via `WebService`.
     - **Hat / Accessory**: Upload `.rbxm` file (exported from OpenRBX Studio) OR mesh + texture + attachment offset -> Portal validates root `<Item class="Hat">` / `<Item class="Accoutrement">` and renders a 3D thumbnail via `WebService`.
2. **Character Page (`/character`)**:
   - Left column: Live 3D avatar thumbnail (invalidated & re-rendered via `WebService` whenever colors or equipped items change) + **Currently Wearing** strip with one-click **Remove**.
   - Right column: Tabbed **Wardrobe** (`Hats`, `T-Shirts`, `Shirts`, `Pants`, `Faces`, `Body Colors`) showing owned `user_inventory` items with **Wear / Remove** buttons.
3. **Studio Upload Flow**:
   - Extend `/UI/Save.aspx?type=Model` (already used by `File -> Publish Selection to ROBLOX`) with a radio toggle: **Save as Toolbox Model** vs **Publish as Catalog Hat** (enabled when uploaded RBXM root is `<Item class="Hat">`).
   - Requires setting `RBX::Accoutrement::writeUnlocked = true` temporarily in `CWorkspace::writeSelectionElement()` (`Client/Common/Workspace.cpp`) so Studio actually serializes `<Item class="Hat">` instead of `<External>`.

---

## 5. Phased Rollout Order

### Phase 1 — Zero/Minimal C++ (Fastest Win, Authentic 2007)
- **Portal**: Add `catalog_items`, `user_inventory`, `user_equipped` tables; `/catalog`, `/item/<id>`, `/catalog/create`; Wardrobe tabs on `/character`; update `join.ashx`, `visit.ashx`, and `render_avatar_thumbnail()` to pass semicolon-chained `CharacterAppearance` URLs.
- **Items enabled immediately (0 C++ changes)**:
  - **T-Shirts (`ShirtGraphic`)** — PNG upload -> RBXM wrapper -> renders on Torso immediately.
  - **Hats (`Hat`)** — `.rbxm` upload (or built-in mesh/part hats) -> welds to Head immediately (up to 3 hats).
  - **2007 Solid-Color Shirts (`Shirt`)** — sleeve/torso BrickColors + optional graphic.
- **Phase 1b (Tiny ~25-line C++ patch in `Player.cpp`)**:
  - Allow `Decal` (named `face`) in `Player::setAppearanceParent()` to update `Head.face.Texture` -> unlocks **Faces** natively in both multiplayer and `WebService` thumbnails.
  - Unlock `Accoutrement::writeUnlocked` during `CWorkspace::writeSelectionElement()` -> unlocks **Studio Publish Hat**.

### Phase 2 — Classic 2008+ UV-Mapped Shirts & Pants (C++ Rendering + Portal)
- **C++ Engine**:
  - Add `Pants` (`CharacterAppearance` subclass with `PantsTemplate`) and add `ShirtTemplate` property to `Shirt` (`CharacterAppearance.h/.cpp`, `Player.cpp` factory registration).
  - Implement 585×559 classic Roblox template UV slicing / texture compositing on `Humanoid` limbs & torso in `Client/Rendering/` (falling back to `BodyColors` when template is transparent/empty).
  - Rebuild `OpenRBXPlayer.exe`, `OpenRBXStudio.exe`, and `WebService.exe` so live games and 3D thumbnails both render Shirts & Pants identically.
- **Portal**: Enable `Shirts` and `Pants` PNG template upload + catalog categories.

### Phase 3 — Non-Head Accessories & Custom Mesh Polish (C++ + Portal)
- **C++ Engine**:
  - Extend `Accoutrement` (`Accoutrement.h/.cpp`) with an `AttachmentPart` enum/property (`Head`, `Torso`, `LeftArm`, `RightArm`, `LeftLeg`, `RightLeg`) so `upTo_Equipped()` welds handles to the specified body part (Back/Shoulder/Waist/Front accessories).
  - Rebuild Player, Studio, and WebService.
- **Portal**: Add `Accessories` catalog category, multi-slot equip rules (e.g. Back, Shoulder, Waist), and Studio accessory publishing.
