#!/bin/sh
# Builds and installs the WRX bulk-capable usb_f_uvc for the running kernel.
# Run on the Pi from this folder:   sh build.sh [install]
#
# 1. Downloads the stock UVC gadget sources for the running kernel from the
#    Raspberry Pi kernel tree, at the commit named in the kernel package's
#    changelog (Raspberry Pi OS ships it there).
# 2. Applies apply-bulk.py (bulk=1 module parameter; bulk=0 is stock).
# 3. Builds out of tree against /lib/modules/$(uname -r)/build.
# 4. With "install": copies it to /lib/modules/$(uname -r)/updates/, which
#    modprobe prefers over the stock module, and runs depmod.
#
# Undo: sudo rm /lib/modules/$(uname -r)/updates/usb_f_uvc.ko && sudo depmod
# After a kernel update, run this again (the module is per kernel version).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
kver=$(uname -r)
work=${WORK:-$HOME/uvc-bulk-build}

flavor=${kver#*+}                      # rpt-rpi-v8
changelog=/usr/share/doc/linux-image-$kver/changelog.Debian.gz
commit=$(zcat "$changelog" | sed -n 's/.*Linux commit: \([0-9a-f]\{40\}\).*/\1/p' | head -n 1)
[ -n "$commit" ] || { echo "no kernel commit in $changelog" >&2; exit 1; }
echo "kernel $kver, source commit $commit ($flavor)"

base=https://raw.githubusercontent.com/raspberrypi/linux/$commit/drivers/usb/gadget/function
rm -rf "$work"
mkdir -p "$work"
for f in f_uvc.c f_uvc.h uvc.h u_uvc.h uvc_queue.c uvc_queue.h uvc_v4l2.c uvc_v4l2.h \
         uvc_video.c uvc_video.h uvc_configfs.c uvc_configfs.h uvc_trace.c uvc_trace.h; do
    curl -fsSL "$base/$f" -o "$work/$f"
done
cat > "$work/Kbuild" <<'EOF'
obj-m := usb_f_uvc.o
usb_f_uvc-y := f_uvc.o uvc_queue.o uvc_v4l2.o uvc_video.o uvc_configfs.o uvc_trace.o
CFLAGS_uvc_trace.o := -I$(src)
EOF
python3 "$here/apply-bulk.py" "$work"
make -C "/lib/modules/$kver/build" M="$work" modules
/usr/sbin/modinfo "$work/usb_f_uvc.ko" | grep -E '^(vermagic|parm)'

if [ "${1:-}" = install ]; then
    sudo install -D -m 644 "$work/usb_f_uvc.ko" "/lib/modules/$kver/updates/usb_f_uvc.ko"
    sudo depmod -a "$kver"
    echo "installed: $(/usr/sbin/modinfo -n usb_f_uvc)"
fi
