#!/bin/sh
# Entry point that the flashed launcher (S99zz_usbenv.psh) runs from the stick:
#   sh <stick>/wrx-env/start.sh <stick>
# Copies the WRX-mode programs and scripts into RAM (/tmp/wrx-env) and runs
# WRX mode from there, so the stick can be unplugged while it runs (for the
# HDMI adapter). If the copy fails, WRX mode runs straight from the stick.
# trigger-test.sh, experiment.sh and probe.sh (earlier tests) are kept on
# the stick for reuse. Everything here can change without reflashing.

STICK="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
SRC="$STICK/wrx-env"
RAM=/tmp/wrx-env

rm -rf "$RAM"
mkdir -p "$RAM"
if cp -r "$SRC/bin" "$SRC/games" "$SRC/wrx-mode.sh" "$SRC/link.sh" "$RAM/" 2>/dev/null; then
    cp "$SRC/VERSION" "$RAM/" 2>/dev/null
    cp -r "$SRC/fonts" "$RAM/" 2>/dev/null   # optional: without it, wrxui uses its block font
    exec sh "$RAM/wrx-mode.sh" "$STICK"
fi
exec sh "$SRC/wrx-mode.sh" "$STICK"
