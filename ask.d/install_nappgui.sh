#!/bin/sh
set -e
if [ -d /usr/local/nappgui ]; then
  printf "  NAppGUI is already in /usr/local/nappgui\n"
  exit 0
fi
printf "  Building and installing NAppGUI 1.5.1\n"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
git clone --depth 1 --branch v1.5.1 https://github.com/frang75/nappgui_src.git "$WORK/nappgui_src"
cmake -S "$WORK/nappgui_src" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$WORK/build" --config Release -j 4
sudo cmake --install "$WORK/build" --config Release
