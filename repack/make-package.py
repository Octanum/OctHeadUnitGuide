"""Assemble the update package: a copy of the package that installed version
215 on this unit, with only the OS image replaced by the rebuilt one.

Usage (from the "Head Unit" folder):  python repack/make-package.py [VERSION]

Changes made, and nothing else:
  * PROG/S216NSSB.215 is removed and PROG/S216NSSB.<VERSION> (rebuilt) added.
  * The inner product.inf entry "S216NSSB.215" is renamed to match.
"""
import hashlib
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HEAD_UNIT = os.path.dirname(HERE)
VERSION = sys.argv[1] if len(sys.argv) > 1 else "216"
SOURCE = os.path.join(HEAD_UNIT, "16220702-preflight")
TARGET = os.path.join(HEAD_UNIT, "16220702-usbenv")
INNER = os.path.join("UPDATE", "16220702", "FFFFFFFF")
OLD_NAME = b"S216NSSB.215"
NEW_NAME = ("S216NSSB." + VERSION).encode()

if os.path.exists(TARGET):
    raise SystemExit(f"Output already exists: {TARGET}")
shutil.copytree(SOURCE, TARGET)

prog = os.path.join(TARGET, INNER, "PROG")
os.remove(os.path.join(prog, OLD_NAME.decode()))
shutil.copyfile(os.path.join(HERE, "out", NEW_NAME.decode()), os.path.join(prog, NEW_NAME.decode()))

manifest = os.path.join(TARGET, INNER, "16220702", "product.inf")
data = open(manifest, "rb").read()
assert data.count(OLD_NAME) == 1, "expected exactly one S216 entry in product.inf"
assert len(OLD_NAME) == len(NEW_NAME)
open(manifest, "wb").write(data.replace(OLD_NAME, NEW_NAME))

# Record SHA-256 of every file, to check the USB copy before use.
lines = []
for root, _, files in os.walk(TARGET):
    for name in sorted(files):
        path = os.path.join(root, name)
        digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
        lines.append(f"{digest}  {os.path.relpath(path, TARGET).replace(os.sep, '/')}")
with open(TARGET + ".sha256", "w", newline="\n") as f:
    f.write("\n".join(sorted(lines, key=lambda l: l.split("  ")[1])) + "\n")
print(f"Package written to {TARGET} ({len(lines)} files)")
