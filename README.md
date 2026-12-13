<div align="center">
  <img src="https://github.com/user-attachments/assets/44d0875e-d46f-40eb-88ea-ea89875f2f99" width="100px" alt="OpenRBX logo">

  [Discord] | [Contributing]
</div>

[Discord]: https://discord.gg/2JcBQFxVPv
[Contributing]: CONTRIBUTING.md

# OpenRBX

OpenRBX is a source port of Roblox as it was released in December 2007. It is built from the code recovered by [RBXDecomp](https://github.com/OpenRBX-org/RBXDecomp), and the goal is a modern, cross-platform codebase.

<img width="2559" height="1390" alt="Screenshot 2026-12-13 145626" src="https://github.com/user-attachments/assets/0f1dacd1-b3df-48af-a2d7-14dc2ec23748" />

## Getting OpenRBX

### Compiling from source

The client and the RBXGS web service build for Windows and Linux. Other platforms including macOS are planned.

| Platform | Setup | Notes |
|----------|-------|-------|
| Windows (x64) | `Setup.bat` | Needs Visual Studio 2022 or later and Python. |
| Linux (x64) | `./Setup.sh` | Installs its dependencies with apt or dnf. Tested on Ubuntu 24.04 and Fedora 45. |
| Linux (ARM64) | `./Setup.sh` | Same dependencies as Linux (x64). Built on Ubuntu 24.04. |

#### Prerequisites (Windows)

* [Git](https://git-scm.com/downloads)
* [Visual Studio](https://visualstudio.microsoft.com/) 2022 or later with the Desktop development with C++ workload
* [Python](https://www.python.org/downloads/) 3.10 or later, used to build Mesa

#### Prerequisites (Linux)

* Git
* `sudo` rights, so `Setup.sh` can install the packages it needs

#### Building

```sh
# Clone the repo
git clone https://github.com/OpenRBX-org/OpenRBX.git
cd OpenRBX

# Windows
Setup.bat

# Linux
./Setup.sh
```

Once the build completes, the player (`OpenRBXPlayer`), the studio (`OpenRBXStudio`) and the RBXGS web service (`WebService`) are in the `build` folder. To rebuild after pulling changes, run the setup script again. Arguments to the script are passed to CMake, for example `Setup.bat -DCMAKE_BUILD_TYPE=Debug`.

## Contributing

If you would like to contribute, please see the [contributing guide](CONTRIBUTING.md).

If you want to report bugs or request new features, see [issues](https://github.com/OpenRBX-org/OpenRBX/issues).

## License

The OpenRBX source code is licensed under the [GNU General Public License v3.0](LICENSE).

This project includes third-party components that are separately licensed.
Those components are not covered by the license above and remain subject to their original licenses.
