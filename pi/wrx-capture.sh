#!/bin/sh
# Captures the invisible Sway screen (HEADLESS-1, 800x480) into the virtual
# camera /dev/video40 as YUYV. Started by Sway (see sway-headless); restarts
# wf-recorder if it ever exits. WRX_CAPTURE_FPS sets the rate (default 15, matching the bulk camera's 15 fps).
while :; do
    # --no-damage: a frame every 1/RATE s even when nothing changes, so the
    # virtual camera is always live (the USB feeder can always open it) and
    # the timing is steady (no videorate needed). Without it, wf-recorder
    # only writes on screen changes.
    wf-recorder --no-damage -o HEADLESS-1 -c rawvideo -m v4l2 -x yuyv422 -r "${WRX_CAPTURE_FPS:-15}" -y -f /dev/video40
    echo "wrx-capture: wf-recorder ended ($?), restarting in 2 s" >&2
    sleep 2
done
