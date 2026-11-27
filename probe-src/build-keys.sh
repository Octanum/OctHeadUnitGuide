#!/bin/sh
# Builds wrxkeys (button watcher) for the head unit against its own glibc 2.11.
# Runs in a Debian container: /hu = the "Head Unit" folder.
set -eu
apt-get update -qq >/dev/null
apt-get install -y -qq gcc-arm-linux-gnueabi e2fsprogs >/dev/null 2>&1
tail -c +513 "/hu/16220702-preflight/UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.215" | gzip -dc > /tmp/r.ext3
mkdir -p /tmp/fw && debugfs -R "rdump /lib /tmp/fw" /tmp/r.ext3 >/dev/null 2>&1
OUT=/hu/usb-stick/wrx-env/bin/wrxkeys
arm-linux-gnueabi-gcc -O2 -Wall -std=gnu99 -fno-stack-protector -U_FORTIFY_SOURCE \
    -nostdlib -nostartfiles -Wl,--dynamic-linker=/lib/ld-linux.so.3 \
    -o "$OUT" /hu/probe-src/start.S /hu/probe-src/wrxkeys.c \
    -L/tmp/fw/lib -Wl,-rpath-link=/tmp/fw/lib -l:libc.so.6 -l:librt.so.1 -lgcc
echo "glibc symbol versions used:"; arm-linux-gnueabi-readelf -V "$OUT" | grep -o 'GLIBC_[0-9.]*' | sort -u
ls -l "$OUT"
