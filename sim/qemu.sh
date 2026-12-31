#!/bin/bash
# Boots the finished image in Espressif's QEMU (no Wi-Fi or display there, so this checks boot, partitions, blocklist).
cd "$(dirname "$0")/.."; F=$(mktemp); trap "rm -f $F" EXIT; cp ${1:-cyd-hole.bin} $F; truncate -s 4M $F
timeout ${2:-35} ${QEMU:-/opt/esp/qemu/qemu/bin/qemu-system-xtensa} $QEMU_ARGS -nographic -machine esp32 -m 4M -global driver=timer.esp32.timg,property=wdt_disable,value=true -drive file=$F,if=mtd,format=raw </dev/null
