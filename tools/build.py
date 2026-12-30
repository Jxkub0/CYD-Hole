#!/usr/bin/env python3
"""Generates build.ninja for the ESP32 firmware (no PlatformIO/Arduino IDE needed). See README."""
import glob, os
E=os.environ.get('ESP_ROOT','/opt/esp'); R=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sdk=E+'/libs/esp32-arduino-libs/esp32'; core=E+'/core/esp32-3.0.7'; lg=glob.glob(E+'/lgfx/*/src')[0]
tc=E+'/gcc12/xtensa-esp32-elf/bin/xtensa-esp32-elf-'
T=os.environ.get('QEMU_TEST'); B=R+('/build/qemu'+T if T else '/build'); os.makedirs(B,exist_ok=True)
libs=['WiFi','Network','Preferences']
inc=[R+'/src',core+'/cores/esp32',core+'/variants/esp32',lg]+[f'{core}/libraries/{l}/src' for l in libs]
D='-DF_CPU=240000000L -DARDUINO=10819 -DARDUINO_ESP32_DEV -DARDUINO_ARCH_ESP32 -DARDUINO_BOARD=\\"ESP32_DEV\\" -DARDUINO_VARIANT=\\"esp32\\" -DARDUINO_HOST_OS=\\"linux\\" -DARDUINO_FQBN=\\"esp32\\" -DESP32=ESP32 -DCORE_DEBUG_LEVEL=0 -DARDUINO_RUNNING_CORE=1 -DARDUINO_EVENT_RUNNING_CORE=1 -DARDUINO_USB_CDC_ON_BOOT=0'+(' -DQEMU_TEST='+T if T else '')
pre=f'@{sdk}/flags/defines -iprefix {sdk}/include/ @{sdk}/flags/includes -I{sdk}/dio_qspi/include '+' '.join('-I'+i for i in inc)
W=['rule cc\n command = %sgcc -MMD -MF $out.d -c @%s/flags/c_flags -w -Os %s %s $in -o $out\n depfile = $out.d\n deps = gcc'%(tc,sdk,D,pre),
'rule cxx\n command = %sg++ -MMD -MF $out.d -c @%s/flags/cpp_flags $warn -Os %s %s $in -o $out\n depfile = $out.d\n deps = gcc'%(tc,sdk,D,pre),
'rule as\n command = %sgcc -x assembler-with-cpp -c @%s/flags/S_flags -w -Os %s %s $in -o $out'%(tc,sdk,D,pre),
'rule ar\n command = rm -f $out && %sgcc-ar cr $out $in'%tc,
f'rule ld\n command = {tc}g++ @{sdk}/flags/ld_flags @{sdk}/flags/ld_scripts -Wl,--Map={B}/fw.map -L{sdk}/lib -L{sdk}/ld -L{sdk}/dio_qspi -Wl,--wrap=esp_panic_handler -Wl,--start-group $in @{sdk}/flags/ld_libs -Wl,--end-group -Wl,-EL -o $out && {tc}size $out']
def src(d,pat=('*.c','*.cpp','*.S'),rec=False):
    return sorted(sum([glob.glob(d+('/**/' if rec else '/')+p,recursive=rec) for p in pat],[]))
S=src(core+'/cores/esp32',rec=True)+src(core+'/variants/esp32')
for l in libs: S+=src(f'{core}/libraries/{l}/src')
S+=src(lg+'/lgfx/v1',rec=True)+src(lg+'/lgfx/utility',rec=True)+src(lg+'/lgfx/Fonts',rec=True)
S=[s for s in S if '/platforms/' not in s or '/platforms/esp32/' in s or s.endswith('/esp32/common.cpp')]
def rule(s): return 'as' if s.endswith('.S') else 'cc' if s.endswith('.c') else 'cxx'
objs=[]
for i,s in enumerate(S):
    o=f'{B}/lib/{i:03d}_{os.path.basename(s)}.o'; objs.append(o); W.append(f'build {o}: {rule(s)} {s}\n warn = -w')
W.append(f'build {B}/libs.a: ar '+' '.join(objs))
mine=[]
for s in src(R+'/src'):
    o=f'{B}/app/{os.path.basename(s)}.o'; mine.append(o); W.append(f'build {o}: {rule(s)} {s}\n warn = -Wall -Wno-misleading-indentation -Wno-overloaded-virtual -Wno-missing-field-initializers')
W.append(f'build {B}/fw.elf: ld '+' '.join(mine)+f' {B}/libs.a'); W.append(f'default {B}/fw.elf')
open(B+'/build.ninja','w').write('\n'.join(W)+'\n')
