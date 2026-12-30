#!/bin/bash
set -eo pipefail; cd "$(dirname "$0")/.."; export QEMU_TEST=${1:-1}; D=build/qemu$QEMU_TEST; mkdir -p $D; python3 tools/build.py; ninja -C $D $PWD/$D/fw.elf | tail -4 | cut -c1-400
python3 -m esptool --chip esp32 elf2image --flash-mode dio --flash-freq 40m --flash-size 4MB -o $D/fw.bin $D/fw.elf >/dev/null
python3 -m esptool --chip esp32 merge-bin --flash-mode dio --flash-freq 40m --flash-size 4MB -o $D/t.bin 0x1000 build/boot.bin 0x8000 build/partitions.bin 0x10000 $D/fw.bin 0x2D0000 build/list.bin >/dev/null
(sim/qemu.sh $D/t.bin 105 > $D/log.txt 2>&1 &) ; for i in $(seq 100); do grep -qE "TEST DONE|Rebooting|FAILED" $D/log.txt 2>/dev/null && break; sleep 1; done
sed -n '/CYD-Hole/,$p' $D/log.txt | head -60
