#!/bin/sh

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)

show_menu() {
  printf "%s\n" '  ┌─────┬──────────────────────────────────────────────┐'
  printf "%s\n" '  │  ID │ Description                                  │'
  printf "%s\n" '  ├─────┼──────────────────────────────────────────────┤'
  printf "%s\n" '  │     │ BUILD                                        │'
  printf "%s\n" '  │  1  │ Build Booknotes                              │'
  printf "%s\n" '  │  2  │ Start Booknotes                              │'
  printf "%s\n" '  ├─────┼──────────────────────────────────────────────┤'
  printf "%s\n" '  │     │ SETUP                                        │'
  printf "%s\n" '  │ 11  │ Install tools and NAppGUI                    │'
  printf "%s\n" '  │ 12  │ Build the iroh library                       │'
  printf "%s\n" '  ├─────┼──────────────────────────────────────────────┤'
  printf "%s\n" '  │     │ CLEANUP                                      │'
  printf "%s\n" '  │ 21  │ Remove the build folder                      │'
  printf "%s\n" '  ├─────┼──────────────────────────────────────────────┤'
  printf "%s\n" '  │  0  │ Exit                                         │'
  printf "%s\n" '  └─────┴──────────────────────────────────────────────┘'
}

printf "\n  Booknotes desktop - Task Runner\n\n"

while true; do
  show_menu
  printf "  Enter Task ID: "
  read -r task || exit 0
  case "$task" in
    0) printf "  Goodbye!\n"; exit 0 ;;
    1) sh "$SCRIPT_DIR/ask.d/build.sh" ;;
    2) sh "$SCRIPT_DIR/ask.d/run.sh" ;;
    11)
      case "$(uname)" in
        Darwin) sh "$SCRIPT_DIR/ask.d/install_macos.sh" ;;
        *) sh "$SCRIPT_DIR/ask.d/install_linux.sh" ;;
      esac ;;
    12) sh "$SCRIPT_DIR/ask.d/build_iroh.sh" ;;
    21) sh "$SCRIPT_DIR/ask.d/clean.sh" ;;
    *) printf "  Unknown task: %s\n" "$task" ;;
  esac
  sleep 2
  printf "\n"
done
