#!/bin/sh
# Builds S216NSSB.215 (the OS filesystem image) with the USB launcher added.
# Runs inside a Debian container:
#   /hu   = the "Head Unit" folder (read-only)
#   /out  = output folder
# Steps: unpack stock -> add one file in place -> check -> repack -> seal.
set -eu
STOCK="/hu/16220702-preflight/UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.215"
LAUNCHER="/hu/launcher/S99zz_usbenv.psh"
WORK=/tmp/work
mkdir -p "$WORK" /out

VERSION="${VERSION:-216}"   # see "Why the version changes" in repack/README.md

echo "== 1. Unpack the stock image (512-byte header + gzip-compressed ext3)"
head -c 512 "$STOCK" > "$WORK/header.bin"
# The header stores the image's file name at 0x20 ("S216NSSB.215"). The updater
# takes the installed version from it on the next update, so it must match the
# new file name.
printf "S216NSSB.%s" "$VERSION" | dd of="$WORK/header.bin" bs=1 seek=32 conv=notrunc 2>/dev/null
tail -c +513 "$STOCK" > "$WORK/stock.gz"
gzip -dc "$WORK/stock.gz" > "$WORK/stock.ext3"
cp "$WORK/stock.ext3" "$WORK/new.ext3"

echo "== 2. Add the launcher to /etc/rcS.d inside the existing filesystem"
# Strip any Windows line endings so the stock shell reads it correctly.
tr -d '\r' < "$LAUNCHER" > "$WORK/S99zz_usbenv.psh"
debugfs -w "$WORK/new.ext3" <<EOF >/dev/null
cd /etc/rcS.d
write $WORK/S99zz_usbenv.psh S99zz_usbenv.psh
sif S99zz_usbenv.psh mode 0100755
sif S99zz_usbenv.psh uid 0
sif S99zz_usbenv.psh gid 0
EOF

echo "== 3. Filesystem checks (read-only)"
e2fsck -fn "$WORK/stock.ext3" >/dev/null 2>&1 && echo "stock filesystem: clean" || echo "stock filesystem: e2fsck reported issues (exit $?)"
e2fsck -fn "$WORK/new.ext3"
dumpe2fs -h "$WORK/stock.ext3" 2>/dev/null | grep -E "features|Block count|Inode count" > "$WORK/stock.feat"
dumpe2fs -h "$WORK/new.ext3" 2>/dev/null | grep -E "features|Block count|Inode count" > "$WORK/new.feat"
diff "$WORK/stock.feat" "$WORK/new.feat" && echo "features, block and inode counts: unchanged"

echo "== 4. Repack: same gzip format, stock header, new size and checksum"
# Match the stock gzip stream: stored name rootfs_ext3.img, timestamp
# 0x58C79F94 (2017-03-14 07:46:28 UTC), Unix, default compression level.
mkdir -p "$WORK/gz"
cp "$WORK/new.ext3" "$WORK/gz/rootfs_ext3.img"
touch -d @1489477524 "$WORK/gz/rootfs_ext3.img"
(cd "$WORK/gz" && gzip -6 -c rootfs_ext3.img) > "$WORK/new.gz"
head -c 10 "$WORK/new.gz" | od -An -tx1 | sed 's/^/new gzip header:   /'
tail -c +513 "$STOCK" | head -c 10 | od -An -tx1 | sed 's/^/stock gzip header: /'
cat "$WORK/header.bin" "$WORK/new.gz" > "$WORK/unsealed.img"
python3 -I /hu/repack/seal_image.py "$WORK/unsealed.img" "/out/S216NSSB.$VERSION"
python3 -I /hu/repack/clarion_image.py "/out/S216NSSB.$VERSION"
cp "$WORK/stock.ext3" /out/stock.ext3
cp "$WORK/new.ext3" /out/new.ext3
