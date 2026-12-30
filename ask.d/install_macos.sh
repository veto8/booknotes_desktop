#!/bin/sh
set -e
command -v brew >/dev/null 2>&1 || { printf "  Homebrew is missing. See https://brew.sh\n"; exit 1; }
brew install cmake sqlite curl
sh "$(dirname "$0")/install_nappgui.sh"
