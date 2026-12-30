#!/bin/bash
# Usage: tools/release.sh "One line about what changed"   (after raising FW_VERSION in src/app.h and running tools/make.sh)
# Creates update/, which devices read from the main branch of the GitHub repo.
set -eo pipefail; cd "$(dirname "$0")/.."; V=$(sed -n 's/.*FW_VERSION "\(.*\)".*/\1/p' src/app.h); F=cyd-hole-$V.bin; mkdir -p update
grep -aqF "CYD-Hole $V" build/fw.bin || { echo "build/fw.bin is not version $V, run tools/make.sh first"; exit 1; }
cp build/fw.bin update/$F; printf '%s\n%s\n%s\n%s\n%s\n' "$V" "$F" "$(stat -c%s update/$F)" "$(sha256sum update/$F | cut -d' ' -f1)" "$1" > update/latest.txt; cat update/latest.txt
