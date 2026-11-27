#!/bin/sh
# Developer link to a Raspberry Pi over USB serial (CDC ACM).
#   sh link.sh LOGFILE
# Started in the background by wrx-mode.sh, in both stock and WRX mode.
#
# What it does:
#   1. Every 5 s, looks for a USB device offering a CDC ACM (serial)
#      interface. With none (the normal case today) it does nothing else.
#   2. Loads the firmware's own cdc-acm driver if it isn't loaded yet
#      (/lib/modules/2.6.37/kernel/drivers/usb/class/cdc-acm.ko, stock file).
#   3. Waits up to 10 s for the Pi to send the line "WRX-LINK HELLO".
#      Anything else (for example a modem that echoes) is ignored, so an
#      unrelated serial device never gets a shell.
#   4. Replies "WRX-LINK READY <version> <uptime>" and runs a shell on the
#      serial line until the device goes away, then starts over.
#
# The Pi side sends shell commands and frames each one with its own markers
# (for example: CMD; echo "__END__ $?"). Files go over as base64 text into
# `base64 -d > FILE`, checked with sha256sum.
#
# Never touches /dev/fb*, the unit's /dev/video* devices, or VPSS sysfs.
# Offline tests only: WRX_LINK_SYS (USB device folder), WRX_LINK_TTY (fixed
# serial device), WRX_LINK_POLL (seconds between checks).

LOGFILE="${1:-/tmp/wrx-link.txt}"
CODE="$(cd "$(dirname "$0")" && pwd)"
BB=/bin/busybox
SYS="${WRX_LINK_SYS:-/sys/bus/usb/devices}"
POLL="${WRX_LINK_POLL:-5}"
HELLO="WRX-LINK HELLO"

log() {
    echo "$(cut -d' ' -f1 /proc/uptime)s link: $*" >> "$LOGFILE"
}

# True when some USB interface is CDC ACM: class 02 (communications),
# subclass 02 (abstract control model).
acm_device_present() {
    for interface in "$SYS"/*:*; do
        [ -f "$interface/bInterfaceClass" ] || continue
        if [ "$(cat "$interface/bInterfaceClass")" = 02 ] &&
           [ "$(cat "$interface/bInterfaceSubClass" 2>/dev/null)" = 02 ]; then
            return 0
        fi
    done
    return 1
}

load_driver() {
    grep -q '^cdc_acm ' /proc/modules 2>/dev/null && return 0
    log "serial device seen, loading cdc-acm"
    $BB modprobe cdc-acm >> "$LOGFILE" 2>&1 ||
        $BB insmod /lib/modules/2.6.37/kernel/drivers/usb/class/cdc-acm.ko >> "$LOGFILE" 2>&1
}

# Prints the serial device path, creating the node from sysfs if udev
# hasn't made it yet.
find_tty() {
    if [ -n "$WRX_LINK_TTY" ]; then echo "$WRX_LINK_TTY"; return; fi
    for t in /dev/ttyACM*; do [ -c "$t" ] && { echo "$t"; return; }; done
    for d in /sys/class/tty/ttyACM*; do
        [ -f "$d/dev" ] || continue
        name=$(basename "$d")
        major=$(cut -d: -f1 "$d/dev"); minor=$(cut -d: -f2 "$d/dev")
        mknod "/dev/$name" c "$major" "$minor" 2>/dev/null && { echo "/dev/$name"; return; }
    done
}

session() {    # session TTY
    tty="$1"
    out="${WRX_LINK_TTY_OUT:-$tty}"    # offline tests: separate output pipe
    [ -c "$tty" ] && $BB stty -F "$tty" raw -echo 2>/dev/null   # real serial devices only
    # The Pi sends only the HELLO line, then waits for READY before sending
    # anything else, so `head` can't swallow the first command.
    first=$($BB timeout -t 10 head -n 1 < "$tty" 2>/dev/null | tr -d '\r')
    if [ "$first" != "$HELLO" ]; then
        log "no handshake on $tty (got: $(echo "$first" | cut -c1-40))"
        return
    fi
    log "handshake OK on $tty, starting shell"
    echo "WRX-LINK READY $(cat "$CODE/VERSION" 2>/dev/null || echo dev) $(cut -d' ' -f1 /proc/uptime)" > "$out"
    cd /tmp && sh < "$tty" > "$out" 2>&1
    log "shell on $tty ended"
}

# One copy at a time. The lock folder holds the running copy's pid, so a
# lock left by a copy that died doesn't keep the link off until a reboot.
LOCK=/tmp/wrxlink.lock
if ! mkdir "$LOCK" 2>/dev/null; then
    old=$(cat "$LOCK/pid" 2>/dev/null)
    if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then exit 0; fi
    log "taking over the lock from a copy that is gone (pid ${old:-unknown})"
fi
echo $$ > "$LOCK/pid"
# The serial line hanging up (the Pi restarting its USB device) must not end
# this watcher, only the shell on that line.
trap '' HUP
log "watching for a USB serial device every $POLL s"
while true; do
    if [ -n "$WRX_LINK_TTY" ] || acm_device_present; then
        [ -n "$WRX_LINK_TTY" ] || load_driver
        tty=""
        tries=0
        while [ -z "$tty" ] && [ $tries -lt 10 ]; do
            tty=$(find_tty)
            [ -n "$tty" ] || { sleep 1; tries=$((tries + 1)); }
        done
        if [ -n "$tty" ]; then
            session "$tty"
        else
            log "serial device present but no /dev/ttyACM* appeared"
        fi
    fi
    sleep "$POLL"
done
