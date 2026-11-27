#!/bin/sh
# Builds wrxkey (CAMERA tile only) against the unit's glibc and its stock
# libModeManager.so. Runs in a Debian container: /hu = the "Head Unit" folder.
set -eu
apt-get update -qq >/dev/null
apt-get install -y -qq gcc-arm-linux-gnueabi e2fsprogs >/dev/null 2>&1
tail -c +513 "/hu/16220702-preflight/UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.215" | gzip -dc > /tmp/r.ext3
mkdir -p /tmp/fw/usr /tmp/fw/ulocal
debugfs -R "rdump /lib /tmp/fw" /tmp/r.ext3 >/dev/null 2>&1
debugfs -R "rdump /usr/lib /tmp/fw/usr" /tmp/r.ext3 >/dev/null 2>&1
debugfs -R "rdump /usr/local/lib /tmp/fw/ulocal" /tmp/r.ext3 >/dev/null 2>&1
OUT=/hu/usb-stick/wrx-env/bin/wrxkey
arm-linux-gnueabi-gcc -O2 -Wall -std=gnu99 -fno-stack-protector -U_FORTIFY_SOURCE \
    -nostdlib -nostartfiles -Wl,--dynamic-linker=/lib/ld-linux.so.3 \
    -Wl,-rpath-link=/tmp/fw/lib:/tmp/fw/usr/lib:/tmp/fw/ulocal/lib -Wl,--allow-shlib-undefined \
    -o "$OUT" /hu/probe-src/start.S /hu/probe-src/wrxkey.c \
    -L/tmp/fw/ulocal/lib -L/tmp/fw/lib -l:libModeManager.so -l:libc.so.6 -lgcc
arm-linux-gnueabi-readelf -d "$OUT" | grep NEEDED
echo "glibc versions:"; arm-linux-gnueabi-readelf -V "$OUT" | grep -o 'GLIBC_[0-9.]*' | sort -u
ls -l "$OUT"
