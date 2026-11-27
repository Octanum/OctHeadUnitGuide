#!/bin/sh
# Verifies the rebuilt S216NSSB.215 against stock. Runs in a Debian container:
#   /hu  = the "Head Unit" folder (read-only), /out = build output folder
# Every check prints PASS or FAIL. Exits non-zero if any check fails.
set -u
STOCK="/hu/16220702-preflight/UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.215"
NEW=/out/S216NSSB.${VERSION:-216}
W=/tmp/verify
mkdir -p "$W"
failed=0
pass() { echo "PASS  $1"; }
fail() { echo "FAIL  $1"; failed=1; }

echo "== Header (first 512 bytes): only the version digit in the name (0x2B), checksum (0x84) and size (0x88) may differ"
head -c 512 "$STOCK" > "$W/h1"; head -c 512 "$NEW" > "$W/h2"
diffs=$(cmp -l "$W/h1" "$W/h2" | awk '{printf "%d ", $1-1}')
bad=$(for o in $diffs; do { [ "$o" -ge 132 ] && [ "$o" -le 139 ]; } || [ "$o" -eq 43 ] || echo "$o"; done)
[ -z "$bad" ] && pass "header differs only at offsets: ${diffs:-none}" || fail "header differs at unexpected offsets: $bad"

echo "== Checksum and size fields"
python3 -I /hu/repack/clarion_image.py "$NEW" | grep -q '^OK' && pass "new image checksum and size valid" || fail "new image checksum/size invalid"

echo "== Round trip: the final file unpacks to exactly the filesystem that was built"
tail -c +513 "$NEW" | gzip -dc > "$W/roundtrip.ext3"
cmp -s "$W/roundtrip.ext3" /out/new.ext3 && pass "unpacked image identical to built filesystem" || fail "round trip mismatch"
tail -c +513 "$NEW" | gzip -t && pass "gzip stream intact" || fail "gzip stream damaged"

echo "== Files: every stock file unchanged; exactly one file added"
mkdir -p "$W/a" "$W/b"
debugfs -R "rdump / $W/a" /out/stock.ext3 >/dev/null 2>&1
debugfs -R "rdump / $W/b" "$W/roundtrip.ext3" >/dev/null 2>&1
diff -r --no-dereference "$W/a" "$W/b" > "$W/filediff" 2>&1
cat "$W/filediff"
if [ "$(cat "$W/filediff")" = "Only in $W/b/etc/rcS.d: S99zz_usbenv.psh" ]; then
    pass "only difference is the added /etc/rcS.d/S99zz_usbenv.psh"
else
    fail "unexpected file differences (above)"
fi
# Ownership and permissions of every stock path, plus the new file's.
(cd "$W/a" && find . -printf '%p %m %U %G %l\n' | sort) > "$W/meta-a"
(cd "$W/b" && find . -printf '%p %m %U %G %l\n' | sort) > "$W/meta-b"
diff "$W/meta-a" "$W/meta-b" | grep '^[<>]' > "$W/metadiff" || true
cat "$W/metadiff"
if [ "$(grep -c . "$W/metadiff")" = "1" ] && grep -q 'S99zz_usbenv.psh 755 0 0' "$W/metadiff"; then
    pass "permissions/ownership unchanged; new file is root:root 755"
else
    fail "metadata differences beyond the new file"
fi
cmp -s "$W/b/etc/rcS.d/S99zz_usbenv.psh" <(true) 2>/dev/null
tr -d '\r' < /hu/launcher/S99zz_usbenv.psh > "$W/expected.psh"
cmp -s "$W/b/etc/rcS.d/S99zz_usbenv.psh" "$W/expected.psh" && pass "added file matches launcher source (Unix line endings)" || fail "added file content differs from launcher source"
grep -q "$(printf '\r')" "$W/b/etc/rcS.d/S99zz_usbenv.psh" && fail "added file has Windows line endings" || pass "no Windows line endings in added file"

BS=$(dumpe2fs -h /out/stock.ext3 2>/dev/null | awk -F: '/^Block size/ {gsub(/ /,"",$2); print $2}')
echo "== Disk blocks: which ${BS}-byte filesystem blocks changed"
python3 -I - "$W/roundtrip.ext3" /out/stock.ext3 "$BS" > "$W/blocks" <<'EOF'
import sys
a = open(sys.argv[1], "rb"); b = open(sys.argv[2], "rb"); size = int(sys.argv[3])
block = 0; changed = []
while True:
    x = a.read(size); y = b.read(size)
    if not x and not y: break
    if x != y: changed.append(block)
    block += 1
print(" ".join(map(str, changed)))
EOF
echo "changed blocks: $(cat "$W/blocks")"
for blk in $(cat "$W/blocks"); do
    owner=$(debugfs -R "icheck $blk" "$W/roundtrip.ext3" 2>/dev/null | awk 'NR==2 {print $2}')
    if [ -n "$owner" ] && [ "$owner" != "<block" ]; then
        path=$(debugfs -R "ncheck $owner" "$W/roundtrip.ext3" 2>/dev/null | awk 'NR==2 {print $2}')
        echo "  block $blk -> inode $owner ${path:-}"
    else
        echo "  block $blk -> filesystem metadata (superblock, group descriptors, bitmaps or inode table)"
    fi
done
echo "== Full superblock comparison (dumpe2fs -h): only free counts and write time may differ"
dumpe2fs -h /out/stock.ext3 2>/dev/null > "$W/sb-a"; dumpe2fs -h "$W/roundtrip.ext3" 2>/dev/null > "$W/sb-b"
diff "$W/sb-a" "$W/sb-b" | grep '^[<>]' > "$W/sbdiff" || true
cat "$W/sbdiff"
if grep -vE '^[<>] (Free blocks|Free inodes|Last write time):' "$W/sbdiff" | grep -q .; then
    fail "superblock differs beyond free counts and write time"
else
    pass "superblock differs only in free block/inode counts and last write time"
fi

echo
[ "$failed" = 0 ] && echo "ALL CHECKS PASSED" || echo "SOME CHECKS FAILED"
exit $failed
