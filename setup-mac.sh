#!/bin/bash
# Gets a Mac ready for Lyte OS. Safe to run again.
#   bash setup-mac.sh
set -euo pipefail
cd "$(dirname "$0")"
say() { printf '\n== %s\n' "$*"; }
die() { printf '\nStopped: %s\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = Darwin ] || die "this script is for a Mac."
[ "$(uname -m)" = arm64 ] || die "this needs an Apple Silicon Mac (the build uses its Arm processor)."
command -v brew >/dev/null || die "install Homebrew first: https://brew.sh"

say "Tools"
brew install git lima qemu

say "ETA, for reference"
mkdir -p work
[ -d work/eta/.git ] || git clone https://github.com/etaaudio/ETA work/eta

say "Done. Now run: ./build.sh"
