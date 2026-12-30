#!/bin/sh
set -e
printf "  Installing the build tools and libraries\n"
if command -v apt-get >/dev/null 2>&1; then
  sudo apt-get update
  sudo apt-get install -y build-essential cmake pkg-config curl git libsqlite3-dev libcurl4-openssl-dev libgtk-3-dev libwebkit2gtk-4.1-0
elif command -v dnf >/dev/null 2>&1; then
  sudo dnf install -y gcc gcc-c++ cmake pkgconf-pkg-config curl git sqlite-devel libcurl-devel gtk3-devel webkit2gtk4.1
elif command -v pacman >/dev/null 2>&1; then
  sudo pacman -S --needed base-devel cmake curl git sqlite gtk3 webkit2gtk-4.1
else
  printf "  Install CMake, SQLite, libcurl, GTK 3 and WebKitGTK with your package manager.\n"
fi
sh "$(dirname "$0")/install_nappgui.sh"
