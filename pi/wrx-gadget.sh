#!/bin/sh
# WRX Pi USB gadget, on the Pi 4's USB-C port (through the PiKVM power/data
# splitter), for the car's head unit (or a Pi 3 standing in for it):
#
#   uvc.0             USB camera: the Pi's screen (LIVI / Android Auto),
#                     uncompressed YUYV. Fed by wrx-video (GStreamer uvcsink).
#   acm.wrx           serial line 1: the head unit's link.sh command shell
#                     (head unit /dev/ttyACM0)
#   acm.data          serial line 2: raw data, e.g. fast uploads
#                     (head unit /dev/ttyACM1)
#   mass_storage.wrx  the WRX stick: wrx-env + Music, from STICK_IMAGE
#
#   wrx-gadget.sh up | down | status
#
# Order matters:
#   - The camera goes first so it gets interfaces 0 and 1: uvc programs
#     match the interface numbers the kernel passes them (counted from the
#     camera's own first interface) against the device-wide numbers.
#   - The serial lines come before the stick so the command line is ttyACM0
#     on the head unit, as with the tablet.
# The Pi 4's USB device controller has 7 IN endpoints; this set uses all 7
# (camera 2, serial 2 x 2, stick 1). The camera's packets are 2 x 1024 bytes
# per microframe: 3 x 1024 needs more FIFO than the controller has ("No
# suitable fifo found").
#
# Not shared with anything that mounts STICK_IMAGE on the Pi: the head unit
# writes to it (settings, logs). Mount it on the Pi only with the gadget down.
#
# Video mode (WRX_VIDEO_MODE, from /etc/default/wrx-usb via the services):
#   iso  (default) stock isochronous camera. The Clarion's USB host corrupts
#        it at 800x480 (scrambled / green, 2026-11-23 car tests).
#   bulk bulk camera like the MS2109 HDMI grabber and the GadgetFS prototype
#        (wrx-bulk-camera.py), which the Clarion shows cleanly: needs the
#        patched usb_f_uvc (uvc-bulk/, installed in /lib/modules/.../updates)
#        loaded with bulk=1. UVC 1.0, 800x480 YUYV at 15 fps, 16 KiB
#        payloads. The camera then uses 1 IN endpoint, not 2.
set -e

G=/sys/kernel/config/usb_gadget/wrx
STICK_IMAGE=${STICK_IMAGE:-/srv/wrx/stick.img}
# The services pass /etc/default/wrx-usb; read it here too for manual runs.
[ -z "${WRX_VIDEO_MODE:-}" ] && [ -r /etc/default/wrx-usb ] && . /etc/default/wrx-usb
MODE=${WRX_VIDEO_MODE:-iso}
if [ "$MODE" = bulk ]; then
    SIZES="800x480"
    FPS=${WRX_UVC_FPS:-15}
    MAXPACKET=${WRX_UVC_MAX_PACKET:-65536}   # bulk: payload size (car 2026-11-26: 65536 = 13 fps, 16384 = 8 fps)
    BCDUVC=0x0100
else
    SIZES="800x480 640x480 320x240"
    FPS=${WRX_UVC_FPS:-30}
    MAXPACKET=${WRX_UVC_MAX_PACKET:-2048}
    BCDUVC=0x0110
fi
FRAME_INTERVAL=$(( (10000000 + FPS / 2) / FPS ))

# Loads usb_f_uvc in the wanted mode (bulk=1 only exists in the patched
# module). Called with the gadget down, so the module isn't in use.
load_uvc() {
    want=N; [ "$MODE" = bulk ] && want=Y
    have=$(cat /sys/module/usb_f_uvc/parameters/bulk 2>/dev/null || echo none)
    if [ -d /sys/module/usb_f_uvc ] && [ "$have" != "$want" ]; then
        rmmod usb_f_uvc
    fi
    if [ "$want" = Y ]; then
        modprobe usb_f_uvc bulk=1
        [ "$(cat /sys/module/usb_f_uvc/parameters/bulk 2>/dev/null)" = Y ] || {
            echo "wrx-gadget: usb_f_uvc has no bulk mode (patched module not installed?)" >&2
            exit 1
        }
    else
        modprobe usb_f_uvc
    fi
}

down() {
    [ -d $G ] || return 0
    echo "" > $G/UDC 2>/dev/null || true
    for f in $G/configs/c.1/*.*; do [ -L "$f" ] && rm -f "$f"; done
    U=$G/functions/uvc.0
    if [ -d $U ]; then
        rm -f $U/control/class/fs/h $U/control/class/ss/h
        rm -f $U/streaming/class/fs/h $U/streaming/class/hs/h $U/streaming/class/ss/h
        rm -f $U/streaming/header/h/u
        rmdir $U/streaming/header/h $U/control/header/h 2>/dev/null || true
        for d in $U/streaming/uncompressed/u/*/; do rmdir "$d" 2>/dev/null || true; done
        rmdir $U/streaming/uncompressed/u 2>/dev/null || true
        rmdir $U
    fi
    for f in acm.wrx acm.data acm.usb0 mass_storage.wrx; do rmdir $G/functions/$f 2>/dev/null || true; done
    rmdir $G/configs/c.1/strings/0x409 $G/configs/c.1 2>/dev/null || true
    rmdir $G/strings/0x409 2>/dev/null || true
    rmdir $G
}

up() {
    modprobe libcomposite
    down
    load_uvc
    mkdir -p $G && cd $G
    echo 0x1d6b > idVendor          # Linux Foundation
    echo 0x0104 > idProduct         # multifunction composite gadget
    echo 0x0100 > bcdDevice
    echo 0x0200 > bcdUSB
    echo 0xEF > bDeviceClass        # composite with interface associations
    echo 0x02 > bDeviceSubClass
    echo 0x01 > bDeviceProtocol
    mkdir -p strings/0x409
    echo wrxpi-0001 > strings/0x409/serialnumber
    echo WRX > strings/0x409/manufacturer
    echo "WRX Pi link" > strings/0x409/product
    mkdir -p configs/c.1/strings/0x409
    echo "camera+serial+data+storage" > configs/c.1/strings/0x409/configuration
    echo 100 > configs/c.1/MaxPower   # the Pi has its own supply

    # Camera.
    U=$G/functions/uvc.0
    mkdir -p $U
    for s in $SIZES; do
        w=${s%x*}; h=${s#*x}
        F=$U/streaming/uncompressed/u/${h}p_$s
        mkdir -p $F
        echo $w > $F/wWidth
        echo $h > $F/wHeight
        echo $((w * h * 2)) > $F/dwMaxVideoFrameBufferSize
        echo "$FRAME_INTERVAL" > $F/dwFrameInterval
        echo "$FRAME_INTERVAL" > $F/dwDefaultFrameInterval
        echo $((w * h * 2 * 8 * FPS)) > $F/dwMaxBitRate
        echo $((w * h * 2 * 8 * FPS)) > $F/dwMinBitRate
    done
    mkdir -p $U/streaming/header/h
    ln -s $U/streaming/uncompressed/u $U/streaming/header/h/u
    ln -s $U/streaming/header/h $U/streaming/class/fs/h
    ln -s $U/streaming/header/h $U/streaming/class/hs/h
    ln -s $U/streaming/header/h $U/streaming/class/ss/h
    mkdir -p $U/control/header/h
    echo $BCDUVC > $U/control/header/h/bcdUVC
    ln -s $U/control/header/h $U/control/class/fs/h
    ln -s $U/control/header/h $U/control/class/ss/h
    echo $MAXPACKET > $U/streaming_maxpacket

    # Serial lines.
    mkdir -p functions/acm.wrx functions/acm.data

    # Stick.
    mkdir -p functions/mass_storage.wrx
    echo 1 > functions/mass_storage.wrx/lun.0/removable
    if [ -f "$STICK_IMAGE" ]; then
        echo "$STICK_IMAGE" > functions/mass_storage.wrx/lun.0/file
    else
        echo "wrx-gadget: $STICK_IMAGE missing, stick left empty" >&2
    fi

    ln -s $G/functions/uvc.0 configs/c.1/
    ln -s $G/functions/acm.wrx configs/c.1/
    ln -s $G/functions/acm.data configs/c.1/
    ln -s $G/functions/mass_storage.wrx configs/c.1/
    ls /sys/class/udc | head -n 1 > UDC
}

status() {
    if [ -d $G ]; then
        echo "gadget: bound to '$(cat $G/UDC)', link $(cat /sys/class/udc/*/state)"
        echo "video mode:     $MODE (usb_f_uvc bulk=$(cat /sys/module/usb_f_uvc/parameters/bulk 2>/dev/null || echo n/a)), $(cat $G/functions/uvc.0/streaming_maxpacket)-byte packets/payloads"
        echo "command serial: /dev/ttyGS$(cat $G/functions/acm.wrx/port_num)"
        echo "data serial:    /dev/ttyGS$(cat $G/functions/acm.data/port_num)"
        echo "stick image:    $(cat $G/functions/mass_storage.wrx/lun.0/file)"
    else
        echo "gadget: down"
    fi
}

case "$1" in
    up) up ;;
    down) down ;;
    status) status ;;
    *) echo "usage: $0 up|down|status"; exit 2 ;;
esac
