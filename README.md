<div align="center">
  <img src="https://github.com/user-attachments/assets/44d0875e-d46f-40eb-88ea-ea89875f2f99" width="100px" alt="OpenRBX logo">

  [Website] | [Wiki] | [Discord] | [Contributing]
</div>

[Website]: https://openrbx.com/
[Wiki]: https://openrbx.com/wiki/
[Discord]: https://discord.gg/2JcBQFxVPv
[Contributing]: CONTRIBUTING.md

# Ventus

Ventus is a 2007-era sandbox game platform, client, studio, and web portal (built on the OpenRBX December 2007 source port).

<img width="2559" height="1390" alt="Screenshot 2026-12-13 145626" src="https://github.com/user-attachments/assets/0f1dacd1-b3df-48af-a2d7-14dc2ec23748" />

If you just want to play or host a server, you don't have to build anything, you can simply download one of the builds below. This repository is for building OpenRBX from source, for those who want to work on it.

## Getting OpenRBX

### Download

Builds of the main branch are on the [releases page](https://github.com/OpenRBX-org/OpenRBX/releases/tag/continuous). There are three packages: the Player, the Studio and the Server.

Keep in mind that none of them include the game's `content` folder, because we can't ship Roblox's assets. You have to copy it from a 2007 Roblox client yourself, the [wiki](https://openrbx.com/wiki/) explains where it goes and how to set everything up.

### Compiling from Source

| Platform | Setup | Notes |
|----------|-------|-------|
| Windows (x64) | `Setup.bat` | |
| Linux (x64) | `./Setup.sh` | |
| Linux (ARM64) | `./Setup.sh` | |
| Web | [Building for Web](#building-for-web) | Player only |

#### Prerequisites (Windows)

* [Git](https://git-scm.com/downloads)
* [Visual Studio](https://visualstudio.microsoft.com/) 2022 or later with the Desktop development with C++ workload
* [Python](https://www.python.org/downloads/) 3.10 or later

#### Prerequisites (Linux)

* Git
* `sudo` rights

`Setup.sh` installs all other packages with `apt` or `dnf`. If your distro uses something else, you need to install the packages listed in `Setup.sh` on your own.

#### Building

```sh
# Clone the repo
git clone https://github.com/OpenRBX-org/OpenRBX.git
```

Once you've cloned the repo, simply run `Setup.bat` on Windows or `./Setup.sh` on Linux. It will configure and build everything, and you can run it again whenever you need to rebuild.

The Player (`Ventus`), the Studio (`VentusStudio`) and the server (`WebService`) can be run from the `build` folder. Just like with the downloads, you need to put a `content` folder next to them first.

If you need to change any CMake options, you can pass them to the setup script, for example `Setup.bat -DCMAKE_BUILD_TYPE=Debug`.

#### Building for Web

There is no setup script for the web build. You need the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) active in your shell (we use 7.0.5), and also CMake, Ninja and GCC, because the shader compiler still has to be built for your own machine.

```sh
emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target player
```

This will give you `OpenRBXPlayer.html` in `build-web`, along with a few files that it loads. Please note that it won't work if you just open this file in a browser, it has to come from a web server that sends the `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` headers. `emrun` does this, so you can use it for testing:

```sh
emrun build-web/OpenRBXPlayer.html
```

The page will ask you for the `content` folder when it opens. If you'd like to package it into your build instead, add `-DOPENRBX_WEB_CONTENT=path/to/content` to the first command.

## Contributing

If you would like to contribute, please see the [contributing guide](CONTRIBUTING.md).

If you want to report bugs or request new features, see [issues](https://github.com/OpenRBX-org/OpenRBX/issues).

## Upstream Attribution & Modifications (`ORBX-RBX/OpenRBX`)

**Ventus** is an independent derivative project based on [OpenRBX-org/OpenRBX](https://github.com/OpenRBX-org/OpenRBX) (which is built on code recovered by [RBXDecomp](https://github.com/OpenRBX-org/RBXDecomp)). In compliance with the [GNU General Public License v3.0](LICENSE), all source code modifications are published here under the same GPLv3 license.

### Summary of Modifications (2026-12-15 – 2026-12-16)
- **Ventus Rebranding & Ventus Manager (`Client/`, `WebService/`, `Portal/`)**: Rebranded Player (`Ventus.exe`), Studio (`VentusStudio.exe`), WebService, and Portal to **Ventus**; added standalone **Ventus Manager** (`VentusManager.exe`) for install, SHA-256 file verification, update checks, and `ventus-player:` auto-updating protocol launch.
- **Client Gameplay & Multi-Language Improvements (`Client/`)**:
  - Locked 1st-person character Torso yaw directly to camera look direction (`ICharacterSubject`, `Humanoid`) so backpedaling (`S`) and strafing keep the character facing straight ahead.
  - Added dynamic Win32 GDI Unicode glyph atlas (`RbxFont.cpp`) for full UTF-8 rendering of Korean, Japanese, Chinese, Cyrillic, and other international scripts in chat and in-game UI.
  - Added `ventus-player:` (with `openrbx-player:` fallback) URI scheme parsing, libcurl shared cookie jar (`CURLSH`), automatic `/Login/Negotiate.ashx` ticket exchange, and Vulkan exit crash fixes.
- **2007 Web Portal & Social Platform (`Portal/`)**:
  - Authentic December 2007 UI/UX (`My Ventus` dashboard, Places Accordion, `Games`, `Catalog`, `Browse`, `News`, `Help`, `Install`), `WebService` HTTP+JSON bridge, Studio Toolbox & gzip Publish/Upload.
  - Social features: People directory, Friends system, Private Messages (Inbox/Sent), Place/Profile/Item comments, Place Favorites, User Statuses, real-time In-Game presence (`Online: Playing ...`), Follow / `Join Game`, and multi-language portal support (`en`, `ko`, `ja`, `zh`, `es`).
  - Web security hardening: CSRF token protection, Open Redirect validation, security HTTP headers, HTTPS `Secure`/`SameSite=Lax` cookies, magic-byte thumbnail verification, `Path.is_relative_to` path validation, DOM XSS fixes, and rate limiting.
- **Docs**: Added [PROTOCOL_SPEC.md](PROTOCOL_SPEC.md), [AVATAR_ITEMS_PLAN.md](AVATAR_ITEMS_PLAN.md), and [Portal/DEPLOY_CLOUDFLARE.md](Portal/DEPLOY_CLOUDFLARE.md).

## License

The Ventus source code (derived from OpenRBX) is licensed under the [GNU General Public License v3.0](LICENSE).

This project includes third-party components that are separately licensed.
Those components are not covered by the license above and remain subject to their original licenses.
