#!/bin/sh
# WRX mode. Run by start.sh, from the RAM copy it makes of wrx-env:
#   sh /tmp/wrx-env/wrx-mode.sh <stick>
# Running from RAM means the stick can be unplugged while WRX mode runs (for
# the HDMI adapter on the unit's only USB port). Settings and logs are kept in
# RAM and mirrored to the stick whenever it is plugged in.
#
#   Stick plugged in at power-up  ->  WRX mode starts by itself (the stock
#                                     UI is stopped and our menu shows).
#   Hold HOME 2 s (stock screen)  ->  WRX mode, when it did not auto-start.
#   Hold HOME 2 s (WRX mode), or  ->  the head unit reboots: the stock UI comes
#   EXIT TO STOCK in the menu         back exactly as after a key cycle.
#                                     That one boot stays stock: leaving
#                                     writes wrx-env/stay-stock-once, which
#                                     the next boot removes instead of
#                                     auto-starting.
#
# Why reboot instead of restarting qtapp: a manually restarted qtapp came up
# black and a power press then shut the whole system down (trigger test,
# 2026-11-15). A reboot uses the normal startup path (about 30 s).
#
# Screens are drawn by bin/wrxui (one screen per run); this script decides
# what comes next. Settings (theme, logging): wrx-env/settings.txt on the stick.
#
# CAMERA (experimental): sends ModeManager the same DisplayController calls
# qtapp sends on reverse (59, 40 [1], 60 [1]; then 40 [0]), switches on the
# colour key qtapp uses (bin/wrxkey) and fills our screen with the key colour.
# A see-through (alpha 0) screen alone gave black on the car: the graphics
# layer ignores alpha and only honours the colour key.
# Reverse itself is still ignored in WRX mode.
#
# VIDEO: shows the USB HDMI adapter (MS2109, YUYV 720x480). Unplug the stick
# first; WRX mode keeps running from RAM.
#
# Logs: wrx-env/wrx-mode-logs/boot-NN/ on the stick (one folder per boot); a
# RAM copy in /tmp/wrx-logs is copied over again before each reboot.
# Nothing here opens /dev/fb*, the unit's /dev/video* devices, or VPSS sysfs.
# Offline tests only: WRX_KEYDEV (button device), WRX_REBOOT (reboot command).

STICK="${1:-/media/sda1}"
CODE="$(cd "$(dirname "$0")" && pwd)"   # programs and scripts (RAM copy)
DATA="$STICK/wrx-env"                    # settings, logs (stick, when present)
BB=/bin/busybox
UI=/tmp/wrxui.$$       # own copies: overwriting a running program crashes it
KEYS=/tmp/wrxkeys.$$
KEY=/tmp/wrxkey.$$     # colour-key helper, used only by the CAMERA tile
GL=/tmp/wrxgl.$$       # live text screen (USB HUB TEST)
PATCH=/tmp/wrxpatch.$$ # in-place same-length edit (USB WAIT option only)
LAUNCHER="${WRX_LAUNCHER:-/etc/rcS.d/S99zz_usbenv.psh}"   # the flashed launcher
KEYDEV="${WRX_KEYDEV:-/dev/input/event0}"
REBOOT="${WRX_REBOOT:-reboot}"
HOME_KEY=102
SETTINGS=/tmp/wrx-settings.txt          # RAM copy; see set_setting
# The stick's settings.txt, or settings.new if a power cut came in the middle
# of saving (see set_setting); an empty or damaged file doesn't count.
: > "$SETTINGS"
for f in "$DATA/settings.txt" "$DATA/settings.new"; do
    if grep -q "=" "$f" 2>/dev/null; then cp "$f" "$SETTINGS"; break; fi
done
export DBUS_SESSION_BUS_ADDRESS=$(cat /tmp/dbus_session_bus_addr 2>/dev/null)

mkdir /tmp/wrxmode.lock 2>/dev/null || exit 0    # one copy at a time

LOGS="$DATA/wrx-mode-logs"
mkdir -p "$LOGS"
# Numbered one past the highest existing folder (not the first gap, so the
# order survives old folders being deleted). Only the last 100 are kept.
last=$(ls -1 "$LOGS" 2>/dev/null | sed -n 's/^boot-0*\([0-9][0-9]*\)$/\1/p' | sort -n | tail -n 1)
n=$(( ${last:-0} + 1 ))
ls -1 "$LOGS" 2>/dev/null | sed -n 's/^boot-0*\([0-9][0-9]*\)$/\1/p' | sort -n | while read -r old; do
    [ "$old" -le $((n - 100)) ] && rm -rf "$LOGS/boot-$(printf %02d "$old")"
done
BOOTDIR="boot-$(printf %02d $n)"
OUT="$LOGS/$BOOTDIR"                     # on the stick
PREV="$LOGS/boot-$(printf %02d $((n - 1)))"
mkdir -p "$OUT"
RAMLOG=/tmp/wrx-logs/boot-$(printf %02d $n)   # always available
mkdir -p "$RAMLOG"

# Where is the stick now? After a hub swap it can come back under another
# name (for example /media/sdb1 instead of /media/sda1), so besides the place
# it started from, any mounted USB disk (/dev/sd*) holding wrx-env counts.
# DATA and OUT follow it.
find_stick_data() {
    while read -r dev mp rest; do
        case "$dev" in
            /dev/sd*) if [ -d "$mp/wrx-env" ]; then echo "$mp/wrx-env"; return 0; fi ;;
        esac
    done < /proc/mounts
    return 1
}
stick_present() {
    [ -d "$DATA" ] && return 0
    found=$(find_stick_data) || return 1
    DATA=$found
    OUT="$DATA/wrx-mode-logs/$BOOTDIR"
    return 0
}

# If a USB disk has been plugged in for 10 s and the stock USB service has not
# mounted it (seen behind a hub), mount it ourselves under /tmp so the logs can
# still be saved. Only kept mounted if it is our stick (has wrx-env).
mount_unmounted_stick() {
    stick_present && return 0
    for dev in /dev/sd[a-z]1; do
        seen=/tmp/wrx-seen-${dev##*/}
        if [ ! -b "$dev" ]; then rm -f "$seen"; continue; fi
        grep -q "^$dev " /proc/mounts && continue
        if [ ! -f "$seen" ]; then date +%s > "$seen"; continue; fi
        [ $(( $(date +%s) - $(cat "$seen") )) -ge 10 ] || continue
        mp=/tmp/wrx-stick-${dev##*/}
        mkdir -p "$mp"
        if mount -t vfat "$dev" "$mp" 2>/dev/null; then
            if [ -d "$mp/wrx-env" ]; then
                log "stick: $dev was not mounted by the system after 10 s; mounted it at $mp for the logs"
                return 0
            fi
            umount "$mp"
        fi
        rm -f "$seen"
    done
    return 1
}

log() {
    line="$(cut -d' ' -f1 /proc/uptime)s $(date +%s) $*"
    echo "$line" >> "$RAMLOG/log.txt"
    if stick_present; then mkdir -p "$OUT" && echo "$line" >> "$OUT/log.txt" && sync; fi
}

# Copies the RAM logs (including helper output) to the stick, if plugged in.
# Only files that changed are copied, to keep writes to the stick down (a
# power cut during a write is how FAT sticks get damaged).
save_logs() {
    stick_present && mkdir -p "$OUT" || return 1
    changed=0
    for f in "$RAMLOG"/*; do
        [ -f "$f" ] || continue
        cmp -s "$f" "$OUT/${f##*/}" 2>/dev/null && continue
        cp "$f" "$OUT/" 2>/dev/null && changed=1
    done
    [ "$changed" = 1 ] && sync
    return 0
}

# ---------------------------------------------------------------- settings
# settings.txt holds lines like THEME=green and LOGGING=on. Defaults: THEME green,
# FONT SMOOTH, AUTO_NIGHT off (since 2026-11-26), LOGGING on.
setting() {    # setting NAME DEFAULT
    value=$(grep "^$1=" "$SETTINGS" 2>/dev/null | tail -n 1 | cut -d= -f2)
    echo "${value:-$2}"
}
set_setting() {    # set_setting NAME VALUE (RAM copy, and the stick if present)
    grep -v "^$1=" "$SETTINGS" 2>/dev/null > "$SETTINGS.new"
    echo "$1=$2" >> "$SETTINGS.new"
    mv "$SETTINGS.new" "$SETTINGS"
    # Onto the stick without ever leaving it with only a half-written file:
    # write settings.new in full, flush, then rename it over settings.txt.
    # The car's power can go at any moment; whichever file survives is whole.
    stick_present && cp "$SETTINGS" "$DATA/settings.new" && sync &&
        mv "$DATA/settings.new" "$DATA/settings.txt" && sync
}
detail() {    # detail TEXT: logged only while LOGGING is on
    [ "$(setting LOGGING on)" = on ] && log "$*"
}

# ---------------------------------------------------------------- ModeManager
# Same DisplayController call qtapp makes (signature uauasiiu).
seq=1000
dctr() {    # dctr COMMAND [NUMBER]
    seq=$((seq + 1))
    if [ -n "$2" ]; then numbers="array:uint32:$2"; else numbers="array:uint32:"; fi
    if $BB timeout -t 10 -s KILL dbus-send --session --print-reply --reply-timeout=5000 \
        --dest=clarion.sgpf.ModeManager /clarion/sgpf/ModeManager \
        clarion.sgpf.ModeManager.DisplayController.dctr_general_method \
        uint32:$1 $numbers array:string: int32:$$ int32:$$ uint32:$seq >> "$RAMLOG/dctr.txt" 2>&1
    then log "camera command $1 [$2]: ok"
    else log "camera command $1 [$2]: FAILED (see dctr.txt)"; fi
}

# ---------------------------------------------------------------- screens
# Car signals (see signal_watcher) leave flag files that screens react to:
REVERSE_FLAG=/tmp/wrx-reverse   # exists while in reverse with AUTO CAMERA on
REDRAW_FLAG=/tmp/wrx-redraw     # the current screen was closed to redraw it
GO_HOME_FLAG=/tmp/wrx-go-home   # HOME was pressed: menus return to the home screen
WEATHER_FILE=/tmp/wrx-weather.txt   # home screen weather lines (net_loop writes it)
PHONE_FILE=/tmp/wrx-phone.txt       # home screen phone status (phone_watcher writes it)
LIGHTS_FILE=/tmp/wrx-lights     # 1 = headlights on, 0 = off

# The theme to draw with: night while the headlights are on (AUTO NIGHT),
# otherwise the theme picked in the SYSTEM menu.
theme_now() {
    lights=$(cat "$LIGHTS_FILE" 2>/dev/null || setting LAST_LIGHTS 0)
    if [ "$(setting AUTO_NIGHT off)" = on ] && [ "$lights" = 1 ]; then
        echo night
    else
        setting THEME green
    fi
}

ui() {    # ui ARGS...: one wrxui screen; prints its choice, returns its exit code
    while :; do
        while [ -f "$REVERSE_FLAG" ]; do reverse_camera; done
        clock24=0; [ "$(setting CLOCK 12H)" = 24H ] && clock24=1
        font=""; [ "$(setting FONT SMOOTH)" = SMOOTH ] && font="$CODE/fonts/DejaVuSans-Bold.ttf"
        WRXUI_THEME=$(theme_now) WRXUI_TZ_OFFSET=$(setting TZ_OFFSET 0) WRXUI_CLOCK_FIX=$(clock_fix) WRXUI_CLOCK_24H=$clock24 WRXUI_FONT=$font WRXUI_VOLUME=$VOLUME_FILE WRXUI_VOLUME_CMD=$VOLUME_STEP \
            "$UI" "$@" 2>> "$RAMLOG/wrxui.txt"
        result=$?
        # Closed by the signal watcher (reverse, or a theme change): show the
        # same screen again once the camera is done.
        if [ -f "$REDRAW_FLAG" ]; then rm -f "$REDRAW_FLAG"; continue; fi
        if [ -f "$REVERSE_FLAG" ]; then continue; fi
        # HOME (bar button or panel HOME): every menu loop returns to the
        # home screen. Screens run in subshells, so a flag file carries it.
        [ "$result" = 3 ] && touch "$GO_HOME_FLAG"
        return $result
    done
}
going_home() { [ -f "$GO_HOME_FLAG" ]; }

menu() {    # menu SELECTED ITEM...: shows a menu, prints the chosen item's label
    sel=$1; shift
    : > /tmp/wrx-menu.txt
    for item in "$@"; do echo "$item" >> /tmp/wrx-menu.txt; done
    choice=$(ui menu /tmp/wrx-menu.txt "$sel") || return 1
    sed -n "$((choice + 1))p" /tmp/wrx-menu.txt
}

unit_info() {
    {
        echo "UNIT INFO (READ FROM THE RUNNING SYSTEM)"
        echo ""
        echo "KERNEL: $(uname -r) $(uname -m)"
        echo "UPTIME: $(cut -d' ' -f1 /proc/uptime) S"
        grep -E "^(Processor|BogoMIPS|Hardware|Revision)" /proc/cpuinfo
        grep -E "^(MemTotal|MemFree|Cached)" /proc/meminfo
        echo "LOAD: $(cat /proc/loadavg)"
        for z in /sys/class/thermal/thermal_zone*/temp; do
            [ -f "$z" ] && echo "TEMPERATURE: $(( $(cat "$z") / 1000 )) C"
        done
        echo ""
        echo "STORAGE:"
        df -h 2>/dev/null | grep -vE "tmpfs|none"
        echo ""
        echo "USB DEVICES:"
        for d in /sys/bus/usb/devices/*; do
            [ -f "$d/idVendor" ] && echo "  $(cat "$d/idVendor"):$(cat "$d/idProduct") $(cat "$d/product" 2>/dev/null)"
        done
        echo ""
        echo "INPUT DEVICES:"
        for d in /sys/class/input/event*; do echo "  ${d##*/}: $(cat "$d/device/name" 2>/dev/null)"; done
        echo ""
        echo "KERNEL MODULES: $(wc -l < /proc/modules)"
        cut -d' ' -f1 /proc/modules | tr '\n' ' '
        echo ""
        echo ""
        echo "PROCESSES: $(ls -d /proc/[0-9]* | wc -l)"
        echo "D-BUS SERVICES:"
        dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus \
            org.freedesktop.DBus.ListNames 2>/dev/null | grep -o '"[a-zA-Z][^"]*"' | tr -d '"' | sed 's/^/  /'
    } > /tmp/wrx-info.txt 2>&1
    ui text /tmp/wrx-info.txt
}

help_page() {
    cat > /tmp/wrx-help.txt <<'EOF'
WRX MODE HELP

LEAVE WRX MODE: HOLD HOME FOR 2 SECONDS,
OR EXIT TO STOCK (ASKS FIRST). THE HEAD
UNIT RESTARTS (ABOUT 30 SECONDS).
IF ANYTHING GETS STUCK: RESTART THE CAR.

HOME SCREEN (STEERING WHEEL):
  LEFT/RIGHT: PREVIOUS/NEXT SONG
  VOLUME UP/DOWN: VOLUME (HOLD TO REPEAT)
  OK: MENU. TAP SONG LINE: NOW PLAYING

MENUS:
  TAP A TILE, OR:
  WHEEL LEFT/RIGHT: MOVE (PAST THE END:
    NEXT/PREVIOUS PAGE)
  WHEEL VOLUME UP/DOWN: MOVE UP/DOWN
  WHEEL OK: SELECT.  WHEEL BACK: BACK
  PANEL HOME (SHORT PRESS): HOME SCREEN
  BOTTOM BAR: PREV / HOME / NEXT PAGE

REVERSE SHOWS THE BACKUP CAMERA, THEN
RETURNS TO THE SAME SCREEN (DOOM CLOSES).
OFF SWITCH: SYSTEM > AUTO CAMERA.

THEMES: SYSTEM > THEME (DAY, NIGHT, GREEN).
HEADLIGHTS ON SWITCHES TO NIGHT.
OFF SWITCH: SYSTEM > AUTO NIGHT.
LOGS: WRX-ENV/WRX-MODE-LOGS ON THE STICK.

EOF
    echo "WRX ENVIRONMENT: $(cat "$CODE/VERSION" 2>/dev/null || echo DEVELOPMENT)" >> /tmp/wrx-help.txt
    ui text /tmp/wrx-help.txt
}

# The camera shows only through pixels of the colour-key colour; bin/wrxkey
# switches that key on the main graphics layer with the stock library call
# qtapp uses (layer 1 = /dev/fb0, colour 0x000800). Nothing else runs wrxkey.
key() {    # key on|off
    if LD_LIBRARY_PATH=/usr/local/lib "$KEY" "$1" >> "$RAMLOG/wrxkey.txt" 2>&1
    then log "camera: colour key $1: ok"
    else log "camera: colour key $1: FAILED (see wrxkey.txt)"; fi
}

camera() {
    log "camera: on (experimental)"
    dctr 59
    dctr 40 1
    dctr 60 1
    key on
    ui camera
    key off
    dctr 40 0
    log "camera: off"
}

# but it stays up until the signal watcher sees reverse end: "camera auto"
# has no BACK button and ignores keys and taps (the loop just restarts it
# if it ever exits early).
reverse_camera() {
    log "reverse: camera on"
    dctr 59
    dctr 40 1
    dctr 60 1
    key on
    while [ -f "$REVERSE_FLAG" ]; do
        WRXUI_THEME=$(theme_now) "$UI" camera auto 2>> "$RAMLOG/wrxui.txt"
    done
    key off
    dctr 40 0
    log "reverse: camera off"
}

# ---------------------------------------------------------------- car signals
# SystemManager's SensorPitcher sends one D-Bus signal per change, with the
# new value as the first number: spit_rev_change (reverse: 1 in, 0 out) and
# spit_ill_change (headlights: 1 on, 0 off). Recorded on the car 2026-11-21.
# There is no known safe way to ask for the current state, so the last
# headlight state is remembered in settings (LAST_LIGHTS).

# Closes the running wrxui screen (and Doom, which can't be paused), so ui()
# can show the camera or redraw. The menu scripts keep running.
#
# Speed matters here: reverse waits on it. Each process's name is read from
# /proc/PID/comm with the shell's own `read`, so the scan starts no programs.
# (It used to start `tr` once per process to read the full command line,
# which took seconds while VIDEO kept the CPU busy.) The command line is only
# read for our own wrxui screens, and only for a theme change.
# Names: wrxui runs as $UI (/tmp/wrxui.PID); Doom's run.sh runs a copy named
# /tmp/doom.PID. The kernel keeps at most 15 characters of the name.
close_screens() {    # close_screens all|text
    ui_name=${UI##*/}
    for dir in /proc/[0-9]*; do
        read -r name 2>/dev/null < "$dir/comm" || continue
        case "$name" in
            "$ui_name") ;;
            doom.*) [ "$1" = all ] || continue ;;
            *) continue ;;
        esac
        # For a theme change, only menus and text pages are redrawn.
        if [ "$1" = text ]; then
            cmd=$(tr '\0' ' ' < "$dir/cmdline" 2>/dev/null)
            case "$cmd" in "$UI menu "*|"$UI text "*|"$UI home "*) ;; *) continue ;; esac
        fi
        kill "${dir#/proc/}" 2>/dev/null
    done
}

wrx_menu_running() {
    [ -f /tmp/wrx-menu.pid ] && kill -0 "$(cat /tmp/wrx-menu.pid)" 2>/dev/null
}

on_car_signal() {    # on_car_signal reverse|lights VALUE
    # Reverse acts first and logs afterwards: each log line syncs to the
    # stick, which shares the USB link with the video.
    [ "$1" = reverse ] || detail "car signal: $1 $2"
    case "$1" in
        reverse)
            if [ "$2" = 1 ]; then
                if [ "$(setting AUTO_CAMERA on)" = on ] && wrx_menu_running; then
                    touch "$REVERSE_FLAG"
                    close_screens all
                    log "reverse: in"
                fi
            elif [ -f "$REVERSE_FLAG" ]; then
                rm -f "$REVERSE_FLAG"
                close_screens all    # ends the camera screen
                log "reverse: out"
            fi
            detail "car signal: $1 $2" ;;
        lights)
            old=$(theme_now)
            echo "$2" > "$LIGHTS_FILE"
            set_setting LAST_LIGHTS "$2"
            if [ "$(theme_now)" != "$old" ] && [ ! -f "$REVERSE_FLAG" ]; then
                log "lights: $2, theme now $(theme_now)"
                touch "$REDRAW_FLAG"
                close_screens text
            fi ;;
    esac
}

signal_watcher() {
    want=""
    dbus-monitor --session \
        "type='signal',interface='clarion.sgpf.SystemManager.SensorPitcher.Reverse'" \
        "type='signal',interface='clarion.sgpf.SystemManager.SensorPitcher.Illumination'" 2>/dev/null |
    while read -r line; do
        case "$line" in
            *member=spit_rev_change*) want=reverse ;;
            *member=spit_ill_change*) want=lights ;;
            "uint32 "*) if [ -n "$want" ]; then on_car_signal "$want" "${line#uint32 }"; want=""; fi ;;
        esac
    done
}

# VIDEO: the HDMI adapter on the unit's only USB port, so the stick has to come
# out first; WRX mode keeps running from RAM. Loads the stock uvcvideo driver,
# then wrxui waits for the adapter and shows it.

# Pi audio (Android Auto sound): the WRX Pi is plugged in when its USB serial
# number is wrxpi-0001 (as wrxui checks for touch). Then bin/wrxaudio reads
# the Pi's stream from ttyACM1 and plays it to /dev/dsp, all through WRX mode
# (pi_audio_keeper, started by enter_wrx).
pi_present() {
    [ "$(cat /sys/class/tty/ttyACM1/device/../serial 2>/dev/null)" = wrxpi-0001 ]
}
PI_AUDIO_HOLD=/tmp/wrx-pi-audio-hold   # "date +%s" inside: a fast upload has the data line

pi_audio_held() {   # true for up to 5 minutes after an upload asked for the line
    [ -f "$PI_AUDIO_HOLD" ] || return 1
    [ $(( $(date +%s) - $(cat "$PI_AUDIO_HOLD" 2>/dev/null || echo 0) )) -lt 300 ]
}
pi_audio_kill() {   # stops wrxaudio and waits up to 5 s for it to let go of /dev/dsp
    p=$(pidof wrxaudio); [ -n "$p" ] || return 0
    kill -TERM $p
    i=0; while [ -n "$(pidof wrxaudio)" ] && [ $i -lt 5 ]; do sleep 1; i=$((i + 1)); done
}

# With the Pi plugged in, the car stays on its USB audio source for the
# whole of WRX mode, playing the Pi's sound (Android Auto). Every 2 s:
#   Pi present, no MP3, no upload  -> make sure wrxaudio runs
#   an MP3 playing or paused       -> wrxaudio stopped (the MP3 player has
#                                     /dev/dsp; the Pi's sound comes back
#                                     when the MP3s stop)
#   Pi unplugged                   -> wrxaudio stopped, car back on AUX
# The MP3 player's hook also stops wrxaudio when a song starts, and keeps the
# USB source on when the MP3s stop (see music_start).
pi_audio_keeper() {
    on=0
    while [ -d /tmp/wrxmode.lock ]; do
        if pi_present; then
            if music_active || pi_audio_held; then
                if [ -n "$(pidof wrxaudio)" ]; then
                    log "pi audio: pausing for the MP3 player or an upload"
                    pi_audio_kill
                fi
            elif [ -z "$(pidof wrxaudio)" ]; then
                [ $on = 0 ] && log "pi audio: Pi present, switching the car to USB audio"
                [ $on = 1 ] && log "pi audio: wrxaudio not running, starting it again"
                on=1
                sh "$MUSIC_HOOK" start
                "$CODE/bin/wrxaudio" /dev/ttyACM1 /dev/dsp >> "$RAMLOG/audio.txt" 2>&1 &
            fi
        elif [ $on = 1 ]; then
            log "pi audio: Pi unplugged, back to AUX"
            on=0
            pi_audio_kill
            sh "$MUSIC_HOOK" aux
        fi
        sleep 2
    done
}

video() {
    log "video: starting"
    if ! grep -q "^uvcvideo " /proc/modules; then
        if modprobe uvcvideo 2>> "$RAMLOG/video.txt"; then log "video: uvcvideo loaded"
        else log "video: uvcvideo FAILED to load (see video.txt)"; fi
    fi
    # Touch uses the CDC ACM data interface even with the shell disabled.
    if ! grep -q '^cdc_acm ' /proc/modules; then
        "$BB" modprobe cdc-acm 2>> "$RAMLOG/video.txt" ||
            "$BB" insmod /lib/modules/2.6.37/kernel/drivers/usb/class/cdc-acm.ko 2>> "$RAMLOG/video.txt" || :
    fi
    ui video
    log "video: WRX UI exited ($?)"
    grep -E "video|capturing|shown" "$RAMLOG/wrxui.txt" | tail -n 3 | while read -r line; do log "video: $line"; done
    log "video: back to menu"
}

# USB HUB TEST: with WRX mode running from RAM, the owner unplugs the stick and
# plugs in a hub carrying the stick and the HDMI adapter. A live screen (wrxgl
# re-reading a text file) shows when the hub, the stick, its mount and the
# adapter appear, with seconds since the test started, plus USB errors from
# the kernel log. Every first sighting is logged; once the stick is mounted
# again (through the hub) the logs are saved onto it. A tap ends the test.
# Purpose: is the hub compatible, is power enough, and how long does the
# stock USB service take to mount a stick behind a hub (at boot this was
# about 105 s, close to the flashed launcher's 2-minute window).
when() {    # when SECONDS PREFIX: "PREFIX N S", or WAITING if not seen yet
    if [ -n "$1" ]; then echo "$2 $1 S"; else echo "WAITING"; fi
}

usb_hub_test() {
    log "usb hub test: started"
    status=/tmp/wrx-usb.txt
    t0=$(cut -d. -f1 /proc/uptime)
    k0=$(dmesg | wc -l)
    seen_hub=""; seen_stick=""; seen_mount=""; seen_dongle=""; saved=""
    # Whatever is plugged in when the test starts (normally the stick itself)
    # does not count: the test waits until it has been unplugged, then times
    # only what arrives afterwards.
    start_mounts=$(grep '^/dev/sd' /proc/mounts | cut -d' ' -f1 | tr '\n' ' ')
    unplugged=""
    [ -z "$start_mounts" ] && unplugged=0
    echo "USB HUB TEST|STARTING..." > "$status"
    rm -f /tmp/wrxgl.stop
    $BB timeout -t 1800 -s KILL "$GL" ask 1790 "@$status" >> "$RAMLOG/wrxgl.txt" 2>&1 &
    gl=$!
    while kill -0 "$gl" 2>/dev/null; do
        t=$(( $(cut -d. -f1 /proc/uptime) - t0 ))
        hub=""; stick=""; dongle=""
        for d in /sys/bus/usb/devices/[0-9]*-[0-9]*; do
            [ -f "$d/idVendor" ] || continue
            id="$(cat "$d/idVendor"):$(cat "$d/idProduct")"
            [ "$(cat "$d/bDeviceClass" 2>/dev/null)" = 09 ] && hub="$id"
            [ "$id" = 534d:2109 ] && dongle="$id"
            for i in "$d"/*:*/bInterfaceClass; do
                [ "$(cat "$i" 2>/dev/null)" = 08 ] && stick="$id"
            done
        done
        mounts_now=$(grep '^/dev/sd' /proc/mounts | cut -d' ' -f1 | tr '\n' ' ')
        if [ -z "$unplugged" ] && [ -z "$mounts_now" ]; then
            unplugged=$t; log "usb hub test: original stick unplugged at $t s"
        fi
        mount_point=""
        if [ -n "$unplugged" ]; then
            mount_point=$(grep '^/dev/sd' /proc/mounts | head -n 1 | cut -d' ' -f2)
        else
            stick=""; dongle=""   # nothing counts until the original stick is out
        fi
        [ -n "$hub" ] && [ -z "$seen_hub" ] && seen_hub=$t && log "usb hub test: hub $hub seen at $t s"
        [ -n "$stick" ] && [ -z "$seen_stick" ] && seen_stick=$t && log "usb hub test: stick $stick seen at $t s"
        if [ -n "$mount_point" ] && [ -z "$seen_mount" ]; then
            seen_mount=$t
            log "usb hub test: stick mounted at $mount_point at $t s ($((t - ${seen_stick:-$t})) s after it was seen)"
        fi
        [ -n "$dongle" ] && [ -z "$seen_dongle" ] && seen_dongle=$t && log "usb hub test: HDMI adapter seen at $t s"
        # once the stick is back (mounted), save everything onto it
        if [ -n "$mount_point" ] && [ -z "$saved" ] && [ -d "$mount_point/wrx-env" ]; then
            dmesg | tail -n +$((k0 + 1)) > "$RAMLOG/usb-dmesg.txt"
            mkdir -p "$mount_point/wrx-env/wrx-mode-logs/$(basename "$RAMLOG")" &&
                cp "$RAMLOG"/* "$mount_point/wrx-env/wrx-mode-logs/$(basename "$RAMLOG")/" && sync &&
                saved=$t && log "usb hub test: logs saved to the stick at $t s"
        fi
        {
            echo "USB HUB TEST ($t S)"
            if [ -z "$unplugged" ]; then
                echo "1. UNPLUG THE STICK NOW."
            else
                echo "STICK UNPLUGGED AT $unplugged S."
                echo "2. PLUG IN THE HUB WITH THE STICK"
                echo "   AND HDMI ADAPTER."
            fi
            echo " "
            echo "HUB:     $(when "$seen_hub" "SEEN AT")"
            echo "STICK:   $(when "$seen_stick" "SEEN AT")"
            if [ -n "$seen_mount" ] && [ -n "$seen_stick" ]; then
                echo "MOUNTED: AT $seen_mount S ($((seen_mount - seen_stick)) S AFTER SEEN)"
            else
                echo "MOUNTED: $(when "$seen_mount" "AT")"
            fi
            echo "ADAPTER: $(when "$seen_dongle" "SEEN AT")"
            if [ -n "$saved" ]; then echo "LOGS:    SAVED TO STICK"; else echo "LOGS:    NOT SAVED YET"; fi
            echo " "
            echo "USB ERRORS:"
            dmesg | tail -n +$((k0 + 1)) | grep -iE "over-current|overcurrent|cannot|unable|error|fail" |
                tail -n 3 | cut -c 16-60 | tr '[:lower:]' '[:upper:]'
            echo " "
            echo "TAP TO FINISH, THEN TRY VIDEO."
        } > "$status.new"
        mv "$status.new" "$status"
        sleep 1
    done
    dmesg | tail -n +$((k0 + 1)) > "$RAMLOG/usb-dmesg.txt"
    save_logs
    log "usb hub test: finished (unplugged ${unplugged:-never}, hub ${seen_hub:-never}, stick ${seen_stick:-never}, mounted ${seen_mount:-never}, adapter ${seen_dongle:-never})"
}

# USB WAIT: how long the flashed launcher looks for the stick after power-up.
# It is the line TRIES=120 (one look per second, 2 minutes) in the launcher.
# This option switches it between 120 and 300 (5 minutes) in place, without a
# reflash: bin/wrxpatch overwrites just those three digits (same file, same
# size, same disk blocks), then checks the result. Safe with the startup
# snapshot because the launcher's contents are only read after the snapshot
# is taken (see "USB Environment Plan.md"). The original launcher is backed
# up to the stick first (wrx-env/launcher-backup/). The comment in the
# launcher still says "2 minutes"; only the number changes.
usb_wait_value() { grep -o '^TRIES=[0-9]*' "$LAUNCHER" 2>/dev/null | head -n 1 | cut -d= -f2; }
usb_wait_label() {
    case "$(usb_wait_value)" in
        120) echo "2 MIN" ;;
        300) echo "5 MIN" ;;
        *)   echo "?" ;;
    esac
}

usb_wait_toggle() {
    current=$(usb_wait_value)
    case "$current" in
        120) new=300; words="5 MINUTES" ;;
        300) new=120; words="2 MINUTES" ;;
        *)   log "usb wait: launcher not found or unexpected value '$current'; nothing changed"
             echo "THE LAUNCHER WAS NOT FOUND, OR IT HAS AN|UNEXPECTED VALUE ($current). NOTHING CHANGED." | tr '|' '\n' > /tmp/wrx-msg.txt
             ui text /tmp/wrx-msg.txt
             return ;;
    esac
    if ! stick_present; then
        printf 'PLUG IN THE STICK FIRST:\nTHE ORIGINAL LAUNCHER IS BACKED UP TO IT\nBEFORE ANY CHANGE.\n' > /tmp/wrx-msg.txt
        ui text /tmp/wrx-msg.txt
        return
    fi
    answer=$(menu 1 "CHANGE TO $words" "CANCEL") || return
    [ "$answer" = "CHANGE TO $words" ] || return
    mkdir -p "$DATA/launcher-backup"
    if [ ! -f "$DATA/launcher-backup/S99zz_usbenv.psh.original" ]; then
        cp "$LAUNCHER" "$DATA/launcher-backup/S99zz_usbenv.psh.original" && sync &&
            log "usb wait: original launcher backed up to the stick"
    fi
    if "$PATCH" "$LAUNCHER" "TRIES=$current" "TRIES=$new" >> "$RAMLOG/wrxpatch.txt" 2>&1; then
        log "usb wait: launcher changed from TRIES=$current to TRIES=$new"
        printf 'DONE: THE STICK IS NOW LOOKED FOR\nFOR %s AFTER POWER-UP.\n\n%s\n' "$words" "$(tail -n 1 "$RAMLOG/wrxpatch.txt" | cut -c1-120)" > /tmp/wrx-msg.txt
    else
        log "usb wait: change FAILED: $(tail -n 1 "$RAMLOG/wrxpatch.txt")"
        printf 'NOT CHANGED:\n%s\n' "$(tail -n 1 "$RAMLOG/wrxpatch.txt" | cut -c1-120)" > /tmp/wrx-msg.txt
    fi
    save_logs
    ui text /tmp/wrx-msg.txt
}

next_theme() {
    case "$(setting THEME green)" in
        day) echo night ;;
        night) echo green ;;
        *) echo day ;;
    esac
}

# Resource monitor: CPU use over a 1 s sample, memory, and the busiest processes.
cpu_ticks() { awk '/^cpu /{print $2+$3+$4+$5+$6+$7+$8, $5+$6}' /proc/stat; }
resources() {
    {
        echo "RESOURCES (SNAPSHOT, BACK AND REOPEN TO REFRESH)"
        echo ""
        set -- $(cpu_ticks); t1=$1; i1=$2
        sleep 1
        set -- $(cpu_ticks); t2=$1; i2=$2
        dt=$((t2 - t1)); [ "$dt" -gt 0 ] || dt=1
        echo "CPU: $(( 100 * (dt - (i2 - i1)) / dt ))% BUSY   LOAD: $(cut -d' ' -f1-3 /proc/loadavg)"
        awk '/^MemTotal/{t=$2} /^MemFree/{f=$2} /^Buffers/{b=$2} /^Cached/{c=$2}
             END{u=t-f-b-c; printf "RAM: %d MB USED OF %d MB (%d%%), %d MB CACHE
", u/1024, t/1024, 100*u/t, (b+c)/1024}' /proc/meminfo
        for z in /sys/class/thermal/thermal_zone*/temp; do
            [ -f "$z" ] && echo "TEMPERATURE: $(( $(cat "$z") / 1000 )) C"
        done
        echo ""
        echo "STORAGE (USED / SIZE, FREE):"
        # Real storage only: internal flash partitions and the USB stick.
        df -k 2>/dev/null | awk 'NR > 1 && $1 !~ /^(tmpfs|none|rootfs|devtmpfs)$/ && $2 > 0 {
            printf "  %-14s %5.0f / %5.0f MB, %5.0f MB FREE\n", $6, $3/1024, $2/1024, $4/1024 }'
        echo ""
        echo "BIGGEST PROCESSES BY MEMORY (MB  NAME):"
        for d in /proc/[0-9]*; do
            r=$(awk '/^VmRSS/{print $2}' "$d/status" 2>/dev/null)
            [ -n "$r" ] && echo "$r $(cat "$d/comm" 2>/dev/null || awk '/^Name/{print $2}' "$d/status")"
        done | sort -rn | head -12 | awk '{printf "  %5.1f  %s
", $1/1024, $2}'
    } > /tmp/wrx-res.txt 2>&1
    ui text /tmp/wrx-res.txt
}

system_menu() {
    sel=0
    while :; do
        going_home && return
        theme=$(setting THEME green)
        logging=$(setting LOGGING on)
        auto_camera=$(setting AUTO_CAMERA on)
        auto_night=$(setting AUTO_NIGHT off)
        clock=$(setting CLOCK 12H)
        font=$(setting FONT SMOOTH)
        choice=$(menu "$sel" "BUTTON TEST" "TOUCH TEST" "UNIT INFO" "RESOURCES" "LOGS" \
            "LOGGING: $(echo "$logging" | tr a-z A-Z)" "THEME: $(echo "$theme" | tr a-z A-Z)" \
            "AUTO CAMERA: $(echo "$auto_camera" | tr a-z A-Z)" "AUTO NIGHT: $(echo "$auto_night" | tr a-z A-Z)" \
            "CLOCK: $clock" "FONT: $font" "USB HUB TEST" "USB WAIT: $(usb_wait_label)" "HELP" \
            "TIME +1 MIN" "TIME -1 MIN" "BACK") || return
        detail "system menu: $choice"
        case "$choice" in
            "BUTTON TEST") sel=0; ui buttons ;;
            "TOUCH TEST")  sel=1; ui touch ;;
            "UNIT INFO")   sel=2; unit_info ;;
            "RESOURCES")   sel=3; resources ;;
            "LOGS")        sel=4; tail -n 300 "$RAMLOG/log.txt" > /tmp/wrx-log-view.txt; ui text /tmp/wrx-log-view.txt ;;
            LOGGING:*)     sel=5
                           if [ "$logging" = on ]; then set_setting LOGGING off; else set_setting LOGGING on; fi
                           log "logging set to $(setting LOGGING on)" ;;
            THEME:*)       sel=6; set_setting THEME "$(next_theme)"; log "theme set to $(setting THEME green)" ;;
            "AUTO CAMERA:"*) sel=7
                           if [ "$auto_camera" = on ]; then set_setting AUTO_CAMERA off; else set_setting AUTO_CAMERA on; fi
                           log "auto camera set to $(setting AUTO_CAMERA on)" ;;
            "AUTO NIGHT:"*) sel=8
                           if [ "$auto_night" = on ]; then set_setting AUTO_NIGHT off; else set_setting AUTO_NIGHT on; fi
                           log "auto night set to $(setting AUTO_NIGHT off)" ;;
            "CLOCK:"*)     sel=9
                           if [ "$clock" = 24H ]; then set_setting CLOCK 12H; else set_setting CLOCK 24H; fi
                           log "clock set to $(setting CLOCK 12H)" ;;
            "FONT:"*)      sel=10
                           if [ "$font" = SMOOTH ]; then set_setting FONT BLOCK; else set_setting FONT SMOOTH; fi
                           log "font set to $(setting FONT SMOOTH)" ;;
            "USB HUB TEST") sel=11; usb_hub_test ;;
            "USB WAIT:"*)  sel=12; usb_wait_toggle ;;
            "HELP")        sel=13; help_page ;;
            "TIME +1 MIN") sel=14; clock_adjust 60 ;;
            "TIME -1 MIN") sel=15; clock_adjust -60 ;;
            *) return ;;
        esac
    done
}

games_menu() {
    if [ -x "$CODE/games/doom/run.sh" ] || [ -f "$CODE/games/doom/run.sh" ]; then doom="DOOM"; else doom="-DOOM"; fi
    choice=$(menu 0 "$doom" "BACK") || return
    case "$choice" in
        DOOM) log "starting doom"; sh "$CODE/games/doom/run.sh" "$STICK" >> "$RAMLOG/doom.txt" 2>&1; log "doom ended" ;;
    esac
}

# The WRX-mode screens: the home screen (clock, weather, MENU), and the main
# menu under it. BACK or HOME from the main menu returns to the home screen.
# Not built yet (kept for later): NOW PLAYING, FILES, CONNECT.
# ------------------------------------------------------------------ music
# wrxmusic (bin/) plays MP3s from the stick's Music folder in the background.
# Commands go into MUSIC_FIFO, its status comes back in MUSIC_STATUS (see
# wrxmusic.c). MUSIC_HOOK switches the car's audio source: our sound comes
# out of the head unit's digital main channel, which is only heard while the
# source is USB audio (mode 20); AUX (mode 17) is analog. On "start" it
# selects USB audio and stops the stock USB player (it holds the sound
# device; ProcessWatcher is paused in WRX mode, so it stays stopped and the
# stock USB source is broken until the next reboot). On "stop" it goes back
# to AUX. Verified by ear 2026-11-22 with wrxplay.
# Resume: music_saver stores the playing file and position in the settings
# (LAST_FILE, LAST_POS) every 15 s.
MUSIC_FIFO=/tmp/wrx-music.cmd
MUSIC_STATUS=/tmp/wrx-music.txt
MUSIC_HOOK=/tmp/wrx-music-hook.sh
MUSIC_LIST=/tmp/wrx-music-list.txt

music_dir() {   # the stick's music folder (Music, music or MUSIC)
    for d in "$STICK/Music" "$STICK/music" "$STICK/MUSIC"; do
        [ -d "$d" ] && { echo "$d"; return; }
    done
    echo "$STICK/Music"
}

# The car's audio source switch (also used by the Pi's audio, which is all
# WRX mode plays since the MUSIC menu was removed on 2026-11-26).
audio_hook_write() {
    cat > "$MUSIC_HOOK" <<'HOOK'
# wrxmusic hook: start = USB audio source (20) + stop the stock player, stop = AUX (17).
export DBUS_SESSION_BUS_ADDRESS=$(cat /tmp/dbus_session_bus_addr 2>/dev/null)
ams() {
    timeout -t 10 dbus-send --session --print-reply --reply-timeout=5000 \
        --dest=clarion.sgpf.ModeManager /clarion/sgpf/ModeManager \
        clarion.sgpf.ModeManager.AudioModeSwitcher.ams_general_method \
        uint32:1 array:uint32:$1 array:string: int32:$$ int32:$$ uint32:$2 > /dev/null 2>&1
}
pi_present() { [ "$(cat /sys/class/tty/ttyACM1/device/../serial 2>/dev/null)" = wrxpi-0001 ]; }
case "$1" in
    start)
        # An MP3 is starting: the Pi's sound (wrxaudio) lets go of /dev/dsp
        # first. The player opens /dev/dsp after this hook returns.
        p=$(pidof wrxaudio)
        if [ -n "$p" ]; then
            kill -TERM $p
            i=0; while [ -n "$(pidof wrxaudio)" ] && [ $i -lt 5 ]; do sleep 1; i=$((i + 1)); done
        fi
        ams 20 7001
        # The stock player starts on the first switch; wait for it, then stop
        # it. It stays stopped (ProcessWatcher is paused), so later starts
        # this boot skip the wait instead of sitting through all 10 s.
        [ -f /tmp/wrx-usb-stopped ] && { pidof Usb > /dev/null && kill $(pidof Usb); exit 0; }
        i=0
        while [ $i -lt 10 ]; do
            u=$(pidof Usb)
            if [ -n "$u" ]; then kill $u; sleep 1; break; fi
            sleep 1; i=$((i + 1))
        done
        touch /tmp/wrx-usb-stopped ;;
    stop)
        # MP3s stopped. With the Pi plugged in, stay on the USB source: the
        # Pi's sound comes back on it within 2 s (pi_audio_keeper).
        pi_present || ams 17 7002 ;;
    aux)
        ams 17 7002 ;;
esac
HOOK
}

music_start() {    # starts the player once; it stays running
    [ -n "$MUSIC_PID" ] && kill -0 "$MUSIC_PID" 2>/dev/null && return
    audio_hook_write
    rm -f "$MUSIC_FIFO"
    mkfifo "$MUSIC_FIFO"
    WRXMUSIC_LOG=$LOG_FIFO "$CODE/bin/wrxmusic" "$MUSIC_FIFO" "$MUSIC_STATUS" "$MUSIC_HOOK" 2>> "$RAMLOG/music.txt" &
    MUSIC_PID=$!
    log "music player started (pid $MUSIC_PID)"
    # Shuffle is remembered across drives (music_saver keeps SHUFFLE current).
    [ "$(setting SHUFFLE off)" = on ] && echo "shuffle on" > "$MUSIC_FIFO"
}

# (A FIFO with no reader would block the write, so make sure the player runs.)
music_send() { pidof wrxmusic > /dev/null || music_start; echo "$*" > "$MUSIC_FIFO"; }

music_active() { grep -qE "^STATE (PLAYING|PAUSED)" "$MUSIC_STATUS" 2>/dev/null; }

music_play() {    # music_play FILE [SECONDS]
    log "music: play $1 ${2:-0}"
    if [ -n "$2" ]; then music_send "play $1 $2"; else music_send "play $1"; fi
}

# MUSIC_ON remembers whether the driver wants music: on after playing a
# song, off only after STOP or PAUSE (the player's WANTED line). The player
# stopping by itself (as seems to happen at key-off, before the power goes)
# doesn't count. Checked every 3 s, so a STOP just before switching off
# still counts. With MUSIC_ON=on, the next start resumes (music_autoresume).
music_saver() {
    ticks=0
    while [ -d /tmp/wrxmode.lock ]; do
        sleep 3
        [ -f "$MUSIC_STATUS" ] || continue
        if grep -q "^WANTED 1" "$MUSIC_STATUS"; then on=on; else on=off; fi
        [ "$(setting MUSIC_ON off)" = "$on" ] || set_setting MUSIC_ON "$on"
        if grep -q "^STATE PLAYING" "$MUSIC_STATUS"; then playing=1; else playing=0; fi
        ticks=$((ticks + 1))
        [ $((ticks % 5)) = 0 ] || continue          # the rest every 15 s
        case "$(sed -n 's/^SHUFFLE //p' "$MUSIC_STATUS" 2>/dev/null)" in
            1) [ "$(setting SHUFFLE off)" = on ] || set_setting SHUFFLE on ;;
            0) [ "$(setting SHUFFLE off)" = off ] || set_setting SHUFFLE off ;;
        esac
        [ "$playing" = 1 ] || continue
        file=$(sed -n 's/^FILE //p' "$MUSIC_STATUS")
        pos=$(sed -n 's/^POS //p' "$MUSIC_STATUS")
        [ -n "$file" ] || continue
        [ "$file" = "$(setting LAST_FILE "")" ] || set_setting LAST_FILE "$file"
        set_setting LAST_POS "$pos"
    done
}

# At WRX mode start: if music was playing when the car was switched off,
# carry on with the same song from the saved position.
music_autoresume() {
    [ "$(setting MUSIC_ON off)" = on ] || return 1
    file=$(setting LAST_FILE "")
    [ -n "$file" ] && [ -f "$file" ] || { log "music: nothing to resume"; return 1; }
    log "music: resuming $file at $(setting LAST_POS 0) s"
    music_play "$file" "$(setting LAST_POS 0)"
}

now_playing() {
    ui nowplaying "$MUSIC_STATUS" "$MUSIC_FIFO" > /dev/null
}

# Folder browser. Rows: subfolders ("/" in front), then the songs (MP3, FLAC), sorted by
# name and shown without ".mp3". At the top level a RESUME row comes first
# when there's a remembered song. Picking a song plays it and the rest of
# its folder, then shows Now Playing.
music_browse() {    # music_browse DIR
    dir=$1
    root=$(music_dir)
    sel=0
    while :; do
        going_home && return
        : > "$MUSIC_LIST"
        : > "$MUSIC_LIST.paths"
        if music_active; then
            echo "NOW PLAYING: $(sed -n 's/^TITLE //p' "$MUSIC_STATUS")" >> "$MUSIC_LIST"
            echo "@now" >> "$MUSIC_LIST.paths"
        elif [ "$dir" = "$root" ]; then
            last=$(setting LAST_FILE "")
            if [ -n "$last" ] && [ -f "$last" ]; then
                t=${last##*/}
                t=${t%.[mM][pP]3}; echo "RESUME: ${t%.[fF][lL][aA][cC]}" >> "$MUSIC_LIST"
                echo "@resume" >> "$MUSIC_LIST.paths"
            fi
        fi
        # Folders, then songs, into a separate list first: the SHUFFLE row
        # goes on top only when there's something to shuffle.
        : > "$MUSIC_LIST.body"
        : > "$MUSIC_LIST.body.paths"
        ls -1 "$dir" 2>/dev/null | sort -f | while IFS= read -r name; do
            case "$name" in .*) continue ;; esac
            [ -d "$dir/$name" ] && { echo "/$name" >> "$MUSIC_LIST.body"; echo "$dir/$name" >> "$MUSIC_LIST.body.paths"; }
        done
        folders=$(wc -l < "$MUSIC_LIST.body")
        ls -1 "$dir" 2>/dev/null | sort -f | while IFS= read -r name; do
            case "$name" in .*) continue ;; *.[mM][pP]3|*.[fF][lL][aA][cC]) ;; *) continue ;; esac
            t=${name%.[mM][pP]3}; t=${t%.[fF][lL][aA][cC]}
            [ -f "$dir/$name" ] && { echo "$t" >> "$MUSIC_LIST.body"; echo "$dir/$name" >> "$MUSIC_LIST.body.paths"; }
        done
        songs=$(( $(wc -l < "$MUSIC_LIST.body") - folders ))
        # Top level: SHUFFLE ALL (every song in every folder). Inside a
        # folder with songs: SHUFFLE FOLDER (just this folder's songs).
        if [ "$dir" = "$root" ] && [ -s "$MUSIC_LIST.body" ]; then
            echo "SHUFFLE ALL" >> "$MUSIC_LIST"; echo "@shuffleall" >> "$MUSIC_LIST.paths"
        elif [ "$dir" != "$root" ] && [ "$songs" -gt 0 ]; then
            echo "SHUFFLE FOLDER" >> "$MUSIC_LIST"; echo "@shuffledir" >> "$MUSIC_LIST.paths"
        fi
        cat "$MUSIC_LIST.body" >> "$MUSIC_LIST"
        cat "$MUSIC_LIST.body.paths" >> "$MUSIC_LIST.paths"
        if [ ! -s "$MUSIC_LIST" ]; then
            if [ "$dir" = "$root" ]; then echo "NO MUSIC: PUT MP3 FOLDERS IN /Music ON THE STICK" > "$MUSIC_LIST"
            else echo "(NO SONGS OR FOLDERS HERE)" > "$MUSIC_LIST"; fi
            echo "@none" >> "$MUSIC_LIST.paths"
        fi
        choice=$(ui list "$MUSIC_LIST" "$sel") || return
        sel=$choice
        pick=$(sed -n "$((choice + 1))p" "$MUSIC_LIST.paths")
        detail "music browser: $pick"
        case "$pick" in
            @none) ;;
            @now) now_playing ;;
            @shuffleall) log "music: shuffle all"; music_send "shuffleall $root"; now_playing ;;
            @shuffledir) log "music: shuffle $dir"; music_send "shuffledir $dir"; now_playing ;;
            @resume) music_play "$(setting LAST_FILE "")" "$(setting LAST_POS 0)"; now_playing ;;
            *) if [ -d "$pick" ]; then
                   (music_browse "$pick")
               else
                   music_play "$pick"; now_playing
               fi ;;
        esac
    done
}

music() {
    if music_active; then now_playing; fi
    going_home && return
    music_browse "$(music_dir)"
}

# The home screen is the main menu (since 2026-11-26): volume, clock and the
# VIDEO / GAMES / SYSTEM / CAMERA / EXIT buttons on one screen. It prints the
# chosen button's number; the highlight starts on the last one used.
main_menu_loop() {
    sel=0   # VIDEO
    while :; do
        rm -f "$GO_HOME_FLAG"
        choice=$(ui home "$WEATHER_FILE" "" "$sel") || { sleep 1; continue; }   # no phone status
        detail "home: button $choice"
        case "$choice" in
            0) sel=0; video ;;
            1) sel=1; games_menu ;;
            2) sel=2; system_menu ;;
            3) sel=3; camera ;;
            4)
                sel=4
                # A mis-tap would restart the head unit: ask first.
                [ "$(menu 1 "YES: RESTART TO STOCK" "NO: STAY IN WRX MODE")" = "YES: RESTART TO STOCK" ] && leave_wrx ;;
        esac
    done
}

# ---------------------------------------------------------------- phone status
# bt_daemon (Clarion's Bluetooth) broadcasts events on D-Bus as
# org.btappl.service.callback(a(v)): an event number, then its arguments.
# Event 113 = (byte indicator, byte value, uint32 48) carries the phone's
# hands-free indicators, numbered in the standard HFP order. On a phone
# connect (2026-11-22, phone at 41 % and 4 bars) all seven arrived:
#   0 service=1  1 call=0  2 callsetup=0  3 callheld=0  4 signal=4
#   5 roam=0  6 battchg=2   (signal and battery are 0-5)
# Settings can override the battery indicator: BATTERY_IND (default 6),
# BATTERY_MAX (default 5).
# Every event except the steady heartbeats is logged to phone.txt.
phone_watcher() {
    dbus-monitor --session "type='signal',interface='org.btappl.service',member='callback'" 2>/dev/null |
    while read -r line; do
        case "$line" in
            *member=callback*)
                [ -n "$event" ] && phone_event $event
                event="" ;;
            *variant*)
                v=${line##* }
                event="$event $v" ;;
        esac
    done
}

phone_event() {    # phone_event NUMBER ARGS...
    n=$1; shift
    case "$n" in
        30|39|147) return ;;                       # heartbeats, every few seconds
        62) key="62 $1"; val="$2"                  # repeating status slots: log changes only
            eval "old=\${phone_last_$1:-}"
            [ "$old" = "$val" ] && return
            eval "phone_last_$1=\$val" ;;
    esac
    echo "$(cut -d' ' -f1 /proc/uptime)s $(date +%s) event $n $*" >> "$RAMLOG/phone.txt"
    if [ "$n" = 113 ]; then
        eval "phone_ind_$1=$2"
        {
            [ -n "${phone_ind_4:-}" ] && echo "SIGNAL $phone_ind_4 5"
            [ -n "${phone_ind_0:-}" ] && echo "SERVICE $phone_ind_0"
            bi=$(setting BATTERY_IND 6)
            if [ -n "$bi" ]; then
                eval "b=\${phone_ind_$bi:-}"
                [ -n "$b" ] && echo "BATTERY $b $(setting BATTERY_MAX 5)"
            fi
        } > "$PHONE_FILE.new" && mv "$PHONE_FILE.new" "$PHONE_FILE"
    fi
}

# Every car signal SystemManager sends (reverse, lights, parking brake,
# shift, accessory, camera...), for learning what's available on drives.
# ---------------------------------------------------------------- volume
# The car still handles the wheel volume buttons and the knob in WRX mode.
# ModeManager announces each change as the D-Bus signal
# AudioController.actr_change_main_volume_hw([0, LEVEL], [], 0), and
# AudioNetworkController.Audio.audio_get_info() returns the current level as
# the first byte of its byte array (seen 2026-11-22: levels 1-12 while
# testing). VOLUME_FILE holds "VOLUME n" for the home screen.
VOLUME_FILE=/tmp/wrx-volume.txt
volume_now() {
    b=$(timeout -t 8 dbus-send --session --print-reply --dest=clarion.sgpf.AudioNetworkController \
        /clarion/sgpf/AudioNetworkController clarion.sgpf.AudioNetworkController.Audio.audio_get_info 2>/dev/null |
        grep -A1 "array of bytes" | tail -n 1 | awk '{ print $1 }')
    [ -n "$b" ] && printf '%d\n' "0x$b"
}
# Mute: the car ignores the volume knob's push once the stock UI is stopped, so
# wrxui runs VOLUME_STEP mute for it. It toggles audio_set_mute_onoff and remembers the state in
# /tmp/wrx-muted. There is no wheel volume in WRX mode (2026-12-03): the volume
# knob works by itself, and the held-button messages the wheel volume needed
# could overshoot or run away when the head unit lagged (8 -> 40 on 2026-11-22).
VOLUME_STEP=/tmp/wrx-volume-step.sh
cat > "$VOLUME_STEP" <<'STEP'
export DBUS_SESSION_BUS_ADDRESS=$(cat /tmp/dbus_session_bus_addr 2>/dev/null)
MUTED=/tmp/wrx-muted    # exists while we have the car muted
mute_set() {
    timeout -t 5 dbus-send --session --print-reply --dest=clarion.sgpf.AudioNetworkController         /clarion/sgpf/AudioNetworkController clarion.sgpf.AudioNetworkController.Audio.audio_set_mute_onoff         boolean:$1 > /dev/null 2>&1
}
if [ -f "$MUTED" ]; then rm -f "$MUTED"; mute_set false; else : > "$MUTED"; mute_set true; fi
STEP

volume_watcher() {
    v=$(volume_now)
    [ -n "$v" ] && echo "VOLUME $v" > "$VOLUME_FILE"
    dbus-monitor --session "type='signal',member='actr_change_main_volume_hw'" 2>/dev/null |
    while read -r line; do
        case "$line" in
            *actr_change_main_volume_hw*) n=0 ;;
            "uint32 "*) n=$((n + 1)); [ "$n" = 2 ] && echo "VOLUME ${line#uint32 }" > "$VOLUME_FILE" ;;
        esac
    done
}

car_watcher() {
    dbus-monitor --session "type='signal',path='/clarion/sgpf/SystemManager'" 2>/dev/null |
    while read -r line; do
        case "$line" in
            *member=*) [ -n "$sig" ] && echo "$(cut -d' ' -f1 /proc/uptime)s $(date +%s) $sig$vals" >> "$RAMLOG/car.txt"
                       sig=${line##*member=}; vals="" ;;
            *uint32*|*int32*|*byte*|*string*|*boolean*) vals="$vals ${line##* }" ;;
        esac
    done
}

# ---------------------------------------------------------------- internet
# In WRX mode, joins the phone's Bluetooth tethering (PAN) through the
# kernel's own Bluetooth (bin/wrxpan; verified 2026-11-22: ~64 KB/s), sets
# the clock from the internet, and fetches the weather for the home screen.
# The phone: already paired with the car, Bluetooth tethering on. Settings:
#   NET_AUTO on|off, PHONE (Bluetooth address; default: the connected phone),
#   WEATHER_LAT, WEATHER_LON, WEATHER_PLACE, TZ_OFFSET (minutes from UTC).
# Everything here lives in RAM; /etc is on the read-only OS partition, so a
# RAM copy with resolv.conf is bind-mounted over it for name lookups.
PAN=/tmp/wrxpan.$$
net_up() { ifconfig bnep0 2>/dev/null | grep -q "inet addr"; }

net_connect() {
    phone=$(setting PHONE "")
    [ -n "$phone" ] || phone=$("$PAN" list 2>/dev/null | awk '/type=ACL/ {print $1; exit}')
    if [ -z "$phone" ]; then detail "net: no phone connected over Bluetooth"; return 1; fi
    ifconfig bnep0 > /dev/null 2>&1 || "$PAN" connect "$phone" >> "$RAMLOG/net.txt" 2>&1 || return 1
    ifconfig bnep0 up
    $BB timeout -t 25 udhcpc -i bnep0 -n -q -t 5 -s /tmp/wrx-udhcpc.sh >> "$RAMLOG/net.txt" 2>&1 || return 1
    if ! grep -q " /etc " /proc/mounts; then
        rm -rf /tmp/etc-ram && cp -a /etc /tmp/etc-ram && mount -o bind /tmp/etc-ram /etc
    fi
    cp /tmp/resolv.wrx /etc/resolv.conf 2>/dev/null
    log "net: online through $phone ($(ifconfig bnep0 | sed -n 's/.*inet addr:\([0-9.]*\).*/\1/p'))"
}

# Clock before the internet: the head unit's clock keeps running while the
# car is off, but from a wrong base date (~Feb 2000). Each sync saves the
# difference (CLOCK_OFFSET, seconds) and the home screen adds it until this
# boot's own sync, so the time is right from the start. Before the first
# sync ever (or after a battery reset) the head unit's own time shows.
# The difference is measured on "boot time" (clock minus uptime), so the
# seconds ntpd takes don't count.
boot_time() { echo $(( $(date +%s) - $(cut -d. -f1 /proc/uptime) )); }
RAW_BOOT_TIME=$(boot_time)    # before any sync changes the clock

# Manual clock adjust (SYSTEM > TIME +1 MIN / -1 MIN): moves the saved
# offset, which the home screen adds to the head unit's own clock. Also
# settable from the PC over the link: set_setting CLOCK_OFFSET SECONDS.
clock_adjust() {    # clock_adjust SECONDS
    set_setting CLOCK_OFFSET $(( $(setting CLOCK_OFFSET 0) + $1 ))
    log "clock offset now $(setting CLOCK_OFFSET 0) s (adjusted by $1)"
}

clock_fix() {    # seconds for wrxui to add: 0 once this boot has synced
    if [ -f /tmp/wrx-time-synced ]; then echo 0; else setting CLOCK_OFFSET 0; fi
}

time_sync() {
    if $BB timeout -t 20 ntpd -n -q -p pool.ntp.org >> "$RAMLOG/net.txt" 2>&1; then
        touch /tmp/wrx-time-synced
        offset=$(( $(boot_time) - RAW_BOOT_TIME ))
        set_setting CLOCK_OFFSET "$offset"
        log "net: clock set from pool.ntp.org (head unit clock was off by $offset s)"
    fi
}

weather_status() {    # weather_status TEXT: replace the home screen's status line
    [ -f "$WEATHER_FILE" ] || return
    sed -n 1,3p "$WEATHER_FILE" > "$WEATHER_FILE.new" && echo "$1" >> "$WEATHER_FILE.new"
    cmp -s "$WEATHER_FILE.new" "$WEATHER_FILE" || mv "$WEATHER_FILE.new" "$WEATHER_FILE"
}

weather_words() {    # WMO weather code -> words that fit the screen
    case "$1" in
        0) echo "CLEAR" ;; 1) echo "MAINLY CLEAR" ;; 2) echo "PARTLY CLOUDY" ;; 3) echo "OVERCAST" ;;
        45|48) echo "FOG" ;; 51|53|55|56|57) echo "DRIZZLE" ;; 61|63|65) echo "RAIN" ;;
        66|67) echo "FREEZING RAIN" ;; 71|73|75|77) echo "SNOW" ;; 80|81|82) echo "SHOWERS" ;;
        85|86) echo "SNOW SHOWERS" ;; 95|96|99) echo "THUNDERSTORM" ;; *) echo "WEATHER $1" ;;
    esac
}

# Open-Meteo: free, no API key, still serves plain HTTP (busybox wget here
# has no HTTPS).
weather_fetch() {
    lat=$(setting WEATHER_LAT ""); lon=$(setting WEATHER_LON "")
    [ -n "$lat" ] && [ -n "$lon" ] || return 1
    url="http://api.open-meteo.com/v1/forecast?latitude=$lat&longitude=$lon&current_weather=true&timezone=auto"
    $BB timeout -t 20 wget -q -O /tmp/wrx-wx.json "$url" 2>> "$RAMLOG/net.txt" || return 1
    cw=$(sed -n 's/.*"current_weather":{\([^}]*\)}.*/\1/p' /tmp/wrx-wx.json)
    temp=$(echo "$cw" | sed -n 's/.*"temperature":\([-0-9.]*\).*/\1/p')
    code=$(echo "$cw" | sed -n 's/.*"weathercode":\([0-9]*\).*/\1/p')
    at=$(echo "$cw" | sed -n 's/.*"time":"[^"]*T\([0-9:]*\)".*/\1/p')
    [ -n "$temp" ] && [ -n "$code" ] || return 1
    rounded=$(awk "BEGIN { t = $temp; printf \"%d\", (t < 0) ? t - 0.5 : t + 0.5 }")
    # \302\260 is the degree sign in UTF-8; both wrxui fonts draw it.
    printf '%s\302\260C\n%s\n%s\nUPDATED %s\n' "$rounded" "$(weather_words "$code")" \
        "$(setting WEATHER_PLACE LOCAL)" "$at" > "$WEATHER_FILE.new"
    mv "$WEATHER_FILE.new" "$WEATHER_FILE"
    detail "weather: $temp C, code $code, at $at"
}

net_loop() {
    cat "$CODE/bin/wrxpan" > "$PAN" && chmod 755 "$PAN"
    cat > /tmp/wrx-udhcpc.sh <<'UDHCPC'
#!/bin/sh
case "$1" in bound|renew)
    ifconfig $interface $ip netmask ${subnet:-255.255.255.0} up
    route del default 2>/dev/null
    for r in $router; do route add default gw $r dev $interface; done
    : > /tmp/resolv.wrx
    for d in $dns; do echo "nameserver $d" >> /tmp/resolv.wrx; done ;;
esac
UDHCPC
    chmod 755 /tmp/wrx-udhcpc.sh
    last_weather=-100000
    while [ -d /tmp/wrxmode.lock ]; do
        if [ "$(setting NET_AUTO on)" = on ] && wrx_menu_running && ! net_up; then
            net_connect
        fi
        up_s=$(cut -d. -f1 /proc/uptime)
        if net_up; then
            [ -f /tmp/wrx-time-synced ] || time_sync
            if [ $((up_s - last_weather)) -ge 900 ]; then
                weather_fetch && last_weather=$up_s
            fi
        else
            weather_status "NO INTERNET"
        fi
        sleep 30
    done
}

# ---------------------------------------------------------------- modes
enter_wrx() {
    log "entering WRX mode"
    qt=""; pw=""
    for dir in /proc/[0-9]*; do
        cmd=$(tr '\0' ' ' < "$dir/cmdline" 2>/dev/null)
        prog=${cmd%% *}
        [ "${prog##*/}" = qemu-arm ] && { rest=${cmd#* }; prog=${rest%% *}; }   # offline emulator
        case "${prog##*/}" in
            qtapp) qt=${dir#/proc/} ;;
            ProcessWatcher) pw=${dir#/proc/} ;;
        esac
    done
    [ -n "$pw" ] && kill -STOP "$pw" && log "ProcessWatcher paused (pid $pw)"
    if [ -n "$qt" ]; then
        kill "$qt"
        i=0
        while [ -d /proc/$qt ] && [ $i -lt 10 ]; do sleep 1; i=$((i + 1)); done
        [ -d /proc/$qt ] && kill -9 "$qt" && sleep 1
        log "stock UI stopped (pid $qt)"
    else
        log "qtapp not found"
    fi
    main_menu_loop &
    echo $! > /tmp/wrx-menu.pid
    log "menu up"
    # Music: carry on with ours, or else make sure the car is on AUX. (If
    # music was playing at key-off, the car comes back on its USB source and
    # the stock player plays the stick by itself, unseen, until switched off.)
    # With the Pi plugged in, the hook's "stop" leaves the car on USB audio
    # for the Pi's sound instead (pi_audio_keeper).
    # The car stays on AUX: since 2026-11-26 the Pi's sound reaches AUX over
    # Bluetooth (UGREEN receiver). USB audio (pi_audio_keeper, bin/wrxaudio)
    # is no longer started: it stalled when touch used the same line.
    log "switching the car to AUX"
    sh "$MUSIC_HOOK" aux
}

leave_wrx() {
    touch "$DATA/stay-stock-once" 2>/dev/null   # the boot after this one stays stock
    if music_active; then   # back to AUX first, so stock doesn't come up on the USB source
        echo stop > "$MUSIC_FIFO"
        i=0; while music_active && [ $i -lt 15 ]; do sleep 1; i=$((i + 1)); done
    fi
    if pi_present || [ -n "$(pidof wrxaudio)" ]; then   # likewise for the Pi's sound
        log "pi audio: stopping, back to AUX"
        date +%s > "$PI_AUDIO_HOLD"   # so the keeper leaves it off until the reboot
        pi_audio_kill
        sh "$MUSIC_HOOK" aux
    fi
    log "rebooting"
    save_logs
    sync
    $REBOOT
    sleep 30
    log "reboot did not happen after 30 s, forcing it"
    $REBOOT -f
}

# Instant log channel: helpers (wrxmusic) write lines into LOG_FIFO and they
# go straight into log.txt on the stick, flushed at once, like log() itself.
# The side logs (music.txt, ...) only reach the stick every few seconds, too
# late for what happens in the seconds after key-off.
LOG_FIFO=/tmp/wrx-log.fifo
log_listener() {
    # Opened read-write (<>): the FIFO then never reports end-of-file when a
    # writer closes it, so this loop just keeps waiting for the next line.
    while IFS= read -r line; do log "$line"; done <> "$LOG_FIFO"
}

# Key-off record: every D-Bus signal (broadcast), one short line each, in
# the main log at once, so the next key-off shows what the factory system
# does before the power goes (and maybe a usable "switching off" signal).
# The usual chatter is skipped, and it stops after 300 lines per boot.
# Only while LOGGING is on (detail).
bus_watcher() {
    count=0
    dbus-monitor --session "type='signal'" 2>/dev/null |
    while read -r line; do
        case "$line" in
            signal*) ;;
            *) continue ;;
        esac
        member=${line##*member=}
        case "$member" in
            callback|trace|audio_state|rcv_*|phonebtaqtsignal|NameAcquired|tuner_*) continue ;;
        esac
        iface=${line##*interface=}; iface=${iface%%;*}
        count=$((count + 1))
        [ "$count" -le 300 ] || continue
        detail "bus: ${iface##*.}.$member"
        [ "$count" = 300 ] && detail "bus: 300 lines this boot; no more bus lines"
    done
}

# Runs a D-Bus listener again whenever it ends (dbus-monitor can die, for
# example if the bus restarts). Without this, a stopped signal_watcher would
# mean no backup camera on reverse for the rest of the drive.
keep_running() {    # keep_running FUNCTION
    while [ -d /tmp/wrxmode.lock ]; do
        "$1"
        log "$1 ended; restarting it in 2 s"
        sleep 2
    done
}

# ------------------------------------------------------------------ start
cat "$CODE/bin/wrxui" > "$UI" && chmod 755 "$UI"
cat "$CODE/bin/wrxkeys" > "$KEYS" && chmod 755 "$KEYS"
cat "$CODE/bin/wrxkey" > "$KEY" && chmod 755 "$KEY"
cat "$CODE/bin/wrxgl" > "$GL" && chmod 755 "$GL"
cat "$CODE/bin/wrxpatch" > "$PATCH" && chmod 755 "$PATCH"
log "WRX mode watcher started (boot $n, theme $(setting THEME green), logging $(setting LOGGING on)); hold HOME to enter"
if [ -f "$PREV/log.txt" ]; then
    rebooted_at=$(grep " rebooting$" "$PREV/log.txt" | tail -n 1 | cut -d' ' -f2)
    if [ -n "$rebooted_at" ]; then
        log "previous boot asked for a reboot $(( $(date +%s) - rebooted_at )) s ago (wall clock), uptime now $(cut -d' ' -f1 /proc/uptime) s"
    fi
fi

rm -f "$LOG_FIFO"; mkfifo "$LOG_FIFO"
keep_running log_listener &
keep_running bus_watcher &

# Keep the stick's copy of the logs current: every 5 s, save the kernel log
# into the RAM log folder and, if the stick is plugged in, copy the whole RAM
# folder onto it. Lines written while the stick was out (USB HUB TEST, VIDEO
# with the adapter) reach the stick as soon as it is back, by any route, and
# survive the car being switched off.
( while [ -d /tmp/wrxmode.lock ]; do
      sleep 5
      dmesg > "$RAMLOG/dmesg.txt" 2>/dev/null
      mount_unmounted_stick
      save_logs
  done ) &

# Developer link to a Pi over USB serial; idle unless one is plugged in.
# Enable the development shell only on a stick prepared for that purpose.
if [ -f "$DATA/enable-dev-link" ]; then
    sh "$CODE/link.sh" "$RAMLOG/link.txt" &
fi

# Reverse (AUTO CAMERA) and headlights (AUTO NIGHT).
rm -f "$REVERSE_FLAG" "$REDRAW_FLAG" "$LIGHTS_FILE" "$GO_HOME_FLAG"
keep_running signal_watcher &

# Not started since 2026-11-26 (the phone no longer connects to the car's
# Bluetooth): net_loop (Bluetooth internet for clock and weather; the Pi's
# wrx-clock-sync sets the clock now) and phone_watcher (signal and battery
# for the home screen; Android Auto shows them). Both only retried a phone
# that never answers.
rm -f "$PHONE_FILE"
# Drive logging.
car_watcher &
keep_running volume_watcher &

# Music player (idle until a song is picked) and its resume bookmark.
rm -f "$MUSIC_STATUS"
audio_hook_write   # (the MP3 player, music_start, is no longer started)

# Auto-start, unless WRX mode was just left on purpose.
if [ -f "$DATA/stay-stock-once" ]; then
    rm -f "$DATA/stay-stock-once"
    sync
    log "staying stock this boot (WRX mode was left on purpose); hold HOME to enter"
    mode=stock
else
    mode=wrx
    enter_wrx
fi

"$KEYS" "$KEYDEV" 2 | while read -r kind code value; do
    detail "$kind $code $value"
    if [ "$kind" = hold ] && [ "$code" = "$HOME_KEY" ]; then
        if [ "$mode" = stock ]; then
            mode=wrx
            enter_wrx
        else
            log "HOME held in WRX mode"
            leave_wrx
        fi
    fi
done
log "button watcher ended"
rmdir /tmp/wrxmode.lock 2>/dev/null
