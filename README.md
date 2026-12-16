<div align="center">
  <img src="https://github.com/user-attachments/assets/44d0875e-d46f-40eb-88ea-ea89875f2f99" width="100px" alt="OpenRBX logo">

  [Website] | [Wiki] | [Discord] | [Contributing]
</div>

[Website]: https://openrbx.com/
[Wiki]: https://openrbx.com/wiki/
[Discord]: https://discord.gg/2JcBQFxVPv
[Contributing]: CONTRIBUTING.md

# OpenRBX

OpenRBX is a source port of Roblox from December 2007, both the client and the server. It is built from the code recovered by [RBXDecomp](https://github.com/OpenRBX-org/RBXDecomp).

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

The Player (`OpenRBXPlayer`), the Studio (`OpenRBXStudio`) and the server (`WebService`) can be run from the `build` folder. Just like with the downloads, you need to put a `content` folder next to them first.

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

## ORBX Custom Fork (`ORBX-RBX/OpenRBX`)

This repository is a fork of [OpenRBX-org/OpenRBX](https://github.com/OpenRBX-org/OpenRBX), maintained by **ORBX-RBX** under the same [GNU General Public License v3.0](LICENSE) license.

### Summary of Modifications (2026-12-15)
- **Native One-Click Launch (`Client/`)**: Added `openrbx-player:` custom URI scheme parsing, Win32 `-Register`/`-Unregister` protocol registration, process-wide libcurl shared cookie jar (`CURLSH`), automatic `/Login/Negotiate.ashx` ticket exchange, `BaseUrl` trust check support for Player & Studio Start Page, plain `OpenRBX Player` window title, and startup crash-dialog bypass.
- **Engine & Build Fixes (`Client/`, `3rdparty/`)**: Fixed Vulkan `atexit` exit crash by flushing `HeadMesh`, `TorsoMesh`, `WedgeMesh`, and `textureCache` in `View::~View()`; added `/utf-8` flag for `slangc` MSVC builds.
- **2007 Revival Web Portal (`Portal/`)**: Added a Flask + SQLite 2007-style web portal, `WebService` HTTP+JSON bridge (game server job management & Lavapipe 3D thumbnails), real thumbnail upload, Studio Toolbox (`/IDE/ClientToolbox.aspx`), and Studio gzip Publish/Upload (`/IDE/Upload.aspx`, `/UI/Save.aspx`, `/Data/Upload.ashx`).
- **Docs**: Added [PROTOCOL_SPEC.md](PROTOCOL_SPEC.md), [AVATAR_ITEMS_PLAN.md](AVATAR_ITEMS_PLAN.md), and [Portal/DEPLOY_CLOUDFLARE.md](Portal/DEPLOY_CLOUDFLARE.md).

### Syncing Upstream Changes
```sh
git remote add upstream https://github.com/OpenRBX-org/OpenRBX.git
git fetch upstream
git rebase upstream/main   # or: git merge upstream/main
```

## License

The OpenRBX source code is licensed under the [GNU General Public License v3.0](LICENSE).

This project includes third-party components that are separately licensed.
Those components are not covered by the license above and remain subject to their original licenses.
