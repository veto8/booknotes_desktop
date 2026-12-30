#!/bin/sh
set -e
cd "$(dirname "$0")/.."
if [ -d build/Release/bin/booknotes.app ]; then
  open build/Release/bin/booknotes.app
elif [ -x build/Release/bin/booknotes ]; then
  build/Release/bin/booknotes
else
  printf "  Booknotes is not built yet. Choose task 1 first.\n"
fi
