#!/bin/sh
set -e
cd "$(dirname "$0")/.."
[ -d iroh ] || sh ask.d/build_iroh.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local/nappgui
cmake --build build --config Release -j 4
