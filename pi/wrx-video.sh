#!/bin/sh
# Feeds the USB camera (uvc.0 of the WRX gadget) from the virtual camera
# /dev/video40, which wf-recorder fills with the Pi's 800x480 screen.
# GStreamer's uvcsink answers the host's camera requests (format, start,
# stop) and streams whatever arrives. Run by wrx-video.service, which
# restarts it whenever it ends (host unplugged, capture restarted, ...).
set -e

# The gadget's video node is the one whose name is the USB device controller.
gadget=""
for d in /sys/class/video4linux/video*; do
    [ "$(cat "$d/name" 2>/dev/null)" = fe980000.usb ] && gadget=/dev/${d##*/}
done
if [ -z "$gadget" ]; then
    echo "wrx-video: no gadget camera node yet (is wrx-gadget up?)" >&2
    exit 1
fi
[ -e /dev/video40 ] || { echo "wrx-video: /dev/video40 missing" >&2; exit 1; }

# Bulk mode (see wrx-gadget.sh): a steady 15 fps, repeating the last screen
# when nothing changes, as the GadgetFS prototype did in the car.
if [ "${WRX_VIDEO_MODE:-iso}" = bulk ]; then
    : "${WRX_UVC_FPS:=15}"
fi
echo "wrx-video: /dev/video40 -> $gadget (${WRX_VIDEO_MODE:-iso}${WRX_UVC_FPS:+, ${WRX_UVC_FPS} fps})"
set --
# WRX_UVC_FPS=off: no videorate; frames go out as wf-recorder produces them.
if [ -n "${WRX_UVC_FPS:-}" ] && [ "$WRX_UVC_FPS" != off ]; then
    set -- videorate ! "video/x-raw,framerate=${WRX_UVC_FPS}/1" !
fi
# v4l2sink::sync=false: send each frame as soon as it arrives. With clock
# sync, after a few stream stop/starts the frames' timestamps lag the
# pipeline clock and the sink drops them as "too late" (black screen / lag
# in the car, 2026-11-23).
exec gst-launch-1.0 -e \
    v4l2src device=/dev/video40 ! \
    video/x-raw,format=YUY2,width=800,height=480 ! \
    "$@" \
    queue leaky=downstream max-size-buffers=2 max-size-bytes=0 max-size-time=0 ! \
    uvcsink v4l2sink::device="$gadget" v4l2sink::sync=false
