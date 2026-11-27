#!/bin/sh
# Builds wrxgl (GPU text display) for the head unit against the unit's own
# glibc 2.11 and PowerVR EGL/GLES libraries. Runs in a Debian container:
#   /hu = the "Head Unit" folder; output: /hu/usb-stick/wrx-env/bin/wrxgl
set -eu
apt-get update -qq >/dev/null
apt-get install -y -qq gcc-arm-linux-gnueabi libc6-dev-armel-cross e2fsprogs >/dev/null 2>&1
tail -c +513 "/hu/16220702-preflight/UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.215" | gzip -dc > /tmp/r.ext3
mkdir -p /tmp/fw/usrlib
debugfs -R "rdump /lib /tmp/fw" /tmp/r.ext3 >/dev/null 2>&1
debugfs -R "rdump /usr/lib /tmp/fw/usrlib" /tmp/r.ext3 >/dev/null 2>&1
U=/tmp/fw/usrlib/lib

OUT=/hu/usb-stick/wrx-env/bin/wrxgl
arm-linux-gnueabi-gcc -O2 -Wall -std=gnu99 -fno-stack-protector -U_FORTIFY_SOURCE \
    -nostdlib -nostartfiles -Wl,--dynamic-linker=/lib/ld-linux.so.3 \
    -Wl,-rpath-link=/tmp/fw/lib:$U -Wl,--allow-shlib-undefined \
    -o "$OUT" /hu/probe-src/start.S /hu/probe-src/wrxgl.c \
    -L$U -L/tmp/fw/lib -l:libEGL.so.1 -l:libGLESv2.so.1 -l:libc.so.6 -l:librt.so.1 -l:libm.so.6 -lgcc

echo "needed libraries:"; arm-linux-gnueabi-readelf -d "$OUT" | grep NEEDED
echo "glibc symbol versions used:"
arm-linux-gnueabi-readelf -V "$OUT" | grep -o 'GLIBC_[0-9.]*' | sort -u
if arm-linux-gnueabi-readelf -V "$OUT" | grep -o 'GLIBC_[0-9.]*' | sort -u | \
   awk -F'[_.]' '($2 > 2) || ($2 == 2 && $3 > 11) {bad=1} END {exit !bad}'; then
    echo "ERROR: needs a newer glibc than the unit has"; exit 1
fi
ls -l "$OUT"

# wrxui: the WRX-mode screens (menu, text pages, testers, camera), same libraries.
UI=/hu/usb-stick/wrx-env/bin/wrxui
arm-linux-gnueabi-gcc -O2 -Wall -std=gnu99 -fno-stack-protector -U_FORTIFY_SOURCE \
    -nostdlib -nostartfiles -Wl,--dynamic-linker=/lib/ld-linux.so.3 \
    -Wl,-rpath-link=/tmp/fw/lib:$U -Wl,--allow-shlib-undefined \
    -I/hu/probe-src -o "$UI" /hu/probe-src/start.S /hu/probe-src/wrxui.c \
    -L$U -L/tmp/fw/lib -l:libEGL.so.1 -l:libGLESv2.so.1 -l:libc.so.6 -l:librt.so.1 -l:libm.so.6 -lgcc
echo "wrxui glibc versions:"; arm-linux-gnueabi-readelf -V "$UI" | grep -o 'GLIBC_[0-9.]*' | sort -u
ls -l "$UI"

# Emulator stand-in for the PowerVR libraries (offline screenshots only).
arm-linux-gnueabi-gcc -O2 -Wall -std=gnu99 -shared -fPIC -fno-stack-protector -U_FORTIFY_SOURCE \
    -o /hu/probe-src/test/libfakegl.so /hu/probe-src/test/fakegl.c
echo "libfakegl glibc versions:"; arm-linux-gnueabi-readelf -V /hu/probe-src/test/libfakegl.so | grep -o 'GLIBC_[0-9.]*' | sort -u
