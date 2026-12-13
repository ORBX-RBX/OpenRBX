#!/bin/sh
set -e
cd -- "$(dirname -- "$0")"

APT_PACKAGES="git cmake ninja-build g++-14 libx11-dev libxext-dev libxrandr-dev libxcursor-dev
  libxi-dev libxfixes-dev libxss-dev libxtst-dev libxt-dev libxaw7-dev libxxf86vm-dev libx11-xcb-dev
  libxcb1-dev libxcb-cursor-dev libxcb-icccm4-dev libxcb-image0-dev libxcb-keysyms1-dev
  libxcb-randr0-dev libxcb-render-util0-dev libxcb-shape0-dev libxcb-shm0-dev libxcb-sync-dev
  libxcb-util-dev libxcb-xfixes0-dev libxcb-xkb-dev libxkbcommon-dev libxkbcommon-x11-dev
  libfontconfig1-dev libfreetype-dev libglib2.0-dev libgtk-3-dev libwebkit2gtk-4.1-dev libcups2-dev
  libpipewire-0.3-dev libpulse-dev libasound2-dev libdrm-dev libudev-dev python3 flex bison"

DNF_PACKAGES="git cmake ninja-build gcc-c++ libX11-devel libXext-devel libXrandr-devel
  libXcursor-devel libXi-devel libXfixes-devel libXScrnSaver-devel libXtst-devel libXt-devel
  libXaw-devel libXxf86vm-devel libxcb-devel xcb-util-cursor-devel xcb-util-wm-devel
  xcb-util-image-devel xcb-util-keysyms-devel xcb-util-renderutil-devel xcb-util-devel
  libxkbcommon-devel libxkbcommon-x11-devel fontconfig-devel freetype-devel glib2-devel gtk3-devel
  webkit2gtk4.1-devel cups-devel pipewire-devel pulseaudio-libs-devel alsa-lib-devel libdrm-devel
  systemd-devel python3 flex bison"

SUDO=
if [ "$(id -u)" -ne 0 ]; then
    SUDO=sudo
fi

if command -v apt-get >/dev/null 2>&1; then
    MISSING=
    for package in $APT_PACKAGES; do
        dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q "ok installed" || MISSING="$MISSING $package"
    done
    if [ -n "$MISSING" ]; then
        echo "Installing build dependencies:$MISSING"
        $SUDO apt-get update
        $SUDO apt-get install -y $MISSING
    fi
elif command -v dnf >/dev/null 2>&1; then
    MISSING=
    for package in $DNF_PACKAGES; do
        rpm -q "$package" >/dev/null 2>&1 || MISSING="$MISSING $package"
    done
    if [ -n "$MISSING" ]; then
        echo "Installing build dependencies:$MISSING"
        $SUDO dnf install -y $MISSING
    fi
else
    echo "Neither apt nor dnf was found. Install the equivalents of the packages listed in Setup.sh, then rerun ./Setup.sh."
fi

if [ -z "$CXX" ]; then
    GCC_MAJOR=$(g++ -dumpversion 2>/dev/null | cut -d. -f1)
    if [ "${GCC_MAJOR:-0}" -lt 14 ]; then
        if command -v g++-14 >/dev/null 2>&1; then
            export CC=gcc-14 CXX=g++-14
        else
            echo "GCC 14 or later is required but was not found."
            exit 1
        fi
    fi
fi

cmake --preset linux "$@"
cmake --build --preset linux
