#!/bin/sh
set -e
cd "$(dirname "$0")/.."
VERSION=83d2f9da4fd23821c7d324d63513bdb1cfc0ac2b
command -v cargo >/dev/null 2>&1 || { printf "  Rust is missing. Install it from https://rustup.rs\n"; exit 1; }
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
printf "  Downloading iroh-c-ffi\n"
curl -fL "https://github.com/n0-computer/iroh-c-ffi/archive/$VERSION.tar.gz" | tar -xz -C "$WORK" --strip-components=1
printf "  Building the iroh library. This takes several minutes.\n"
(cd "$WORK" && CARGO_TARGET_DIR="$WORK/target" cargo build --release --locked --lib)
mkdir -p iroh
cp "$WORK/target/release/libiroh_c_ffi.a" iroh/
cp "$WORK/irohnet.h" src/third_party/irohnet.h
printf "  Saved iroh/libiroh_c_ffi.a\n"
