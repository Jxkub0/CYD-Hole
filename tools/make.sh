#!/bin/bash
# Builds everything: simulator, preloaded blocklist, firmware, single flashable image.
set -eo pipefail; cd "$(dirname "$0")/.."; ESP=${ESP_ROOT:-/opt/esp}; mkdir -p build
python3 - <<'P'
s=open('src/web.html').read(); open('src/web_html.h','w').write('// Generated from web.html\n#pragma once\nstatic const char WEB_HTML[] = R"HTML('+')HTML" R"HTML('.join(s[i:i+8000] for i in range(0,len(s),8000))+')HTML";\n')
P
g++ -std=c++17 -O1 -g -DWEB -fsanitize=address,undefined sim/sim.cpp src/{core,blocklist,dns,gfx,ui,web,fonts}.cpp -o build/sim -lpthread &
python3 tools/build.py; ninja -C build $PWD/build/fw.elf | tail -4; wait
build/sim image "$ESP/hosts.txt" "$(date +%s)" build/list.bin </dev/null
python3 "$ESP"/core/*/tools/gen_esp32part.py -q --flash-size 4MB tools/partitions.csv build/partitions.bin
E8="python3 -m esptool --chip esp32"
$E8 elf2image --flash-mode dio --flash-freq 40m --flash-size 4MB -o build/fw.bin build/fw.elf >/dev/null
$E8 elf2image --flash-mode dio --flash-freq 40m --flash-size 4MB -o build/boot.bin "$ESP"/libs/esp32-arduino-libs/esp32/bin/bootloader_dio_40m.elf >/dev/null
$E8 merge-bin --flash-mode dio --flash-freq 40m --flash-size 4MB -o cyd-hole.bin 0x1000 build/boot.bin 0x8000 build/partitions.bin 0x10000 build/fw.bin 0x2D0000 build/list.bin >/dev/null
ls -l build/fw.bin build/list.bin cyd-hole.bin
