# 03 — Prepare the Pi and runtime USB

## Prerequisites

Confirm the target in [step 01](01-IdentifyHardware.md). Configure the Pi while Raspberry Pi OS is writable. Keep its USB data cable disconnected from the Clarion during bench setup.

## Inputs

- Pi 4 running Raspberry Pi OS Lite 64-bit, working LIVI installation, Sway, wf-recorder, PipeWire/WirePlumber, seatd, v4l2loopback, GStreamer's `uvcsink`, Python evdev, and kernel headers that match the running kernel.
- [Pi source](../pi/), [runtime scripts](../usb-stick/wrx-env/), and [head-unit build source](../probe-src/).
- The locally prepared 215 package from [step 02](02-PrepareFirmware.md), including the stock libraries used at build time.

## Steps

1. Enable Pi USB peripheral mode with `dtoverlay=dwc2,dr_mode=peripheral` in the applicable section of `/boot/firmware/config.txt`. Connect the splitter power and data sides as documented in step 01.
2. Install LIVI at `~/LIVI/LIVI.AppImage` for the display account. Set up the phone pairing in LIVI. Run `python3 pi/livi-config.py` with LIVI stopped. Let the display account access the seatd socket and enable lingering for its systemd user services.
3. Cross-build the head-unit tools in a Debian Bookworm container. The build scripts expect the repo mounted at `/hu` and write generated binaries inside `usb-stick/wrx-env/bin/`. Keep the firmware and output local. Run `sh /hu/probe-src/build-gl.sh`, `sh /hu/probe-src/build-keys.sh`, `sh /hu/probe-src/build-key.sh`, and `sh /hu/probe-src/build-patch.sh`. Confirm that the ARM executables use `/lib/ld-linux.so.3` and require glibc symbol versions no later than 2.11.
4. Build the Pi's patched bulk UVC module with `sh pi/uvc-bulk/build.sh install` on the Pi. It builds against the running kernel. Rebuild and verify it after changing that kernel.
5. Install the Pi's service files per the table below. Put `WRX_VIDEO_MODE=bulk` and `WRX_UVC_MAX_PACKET=65536` in `/etc/default/wrx-usb`. Bulk video defaults to 800×480 YUYV at 15 fps. Preserve the camera, serial, data, storage function order in the gadget script.
6. Create a **256 MiB image with an MBR and one FAT32 partition labelled `WRX`**. Put `wrx-env/` at the partition root with `start.sh`, `wrx-mode.sh`, `link.sh`, the compiled `bin/`, and a `games/` directory. Fonts and game assets are optional and separately sourced. Use `/srv/wrx/stick-256m.img` as the image on the Pi and set `STICK_IMAGE=/srv/wrx/stick-256m.img` during bench testing. The developer shell is opt-in in the public draft. Keep the `enable-dev-link` marker absent for normal use.
7. Bench test USB enumeration, mounting, and video capture on a second Linux host. Unmount the virtual stick on the host and detach it before editing the image from the Pi.
8. For the tested audio design, plug the USB sound card into the Pi and a plain AUX cord from it into the car's AUX input. It becomes the default output by itself when it is the only USB sound card; install `51-wrx-wired-audio.conf` so it starts at full volume. The Pi's built-in Bluetooth stays for the phone. For the older Bluetooth design, pair a Bluetooth AUX receiver to a dedicated USB Bluetooth adapter; if enabling `wrx-bt-audio.service`, configure the receiver and adapter locally via `~/.config/wrx/bt-audio.env` using [the example](../pi/bt-audio.example.env). Leave that local file out of Git.

| Source under `pi/` | Destination on Pi |
| --- | --- |
| `wrx-gadget.sh`, `wrx-video.sh`, `wrx-touch.py` | `/usr/local/sbin/` |
| `wrx-gadget.service`, `wrx-video.service`, `wrx-touch.service` | `/etc/systemd/system/` |
| `v4l2loopback.conf` | `/etc/modprobe.d/` |
| `99-wrx-video.rules` | `/etc/udev/rules.d/` |
| `sway-headless` | `~/.config/sway/headless` |
| `wrx-capture.sh`, `wrx-bt-audio.sh` | `~/.local/bin/` |
| `wrx-display.service`, `wrx-bt-audio.service` | `~/.config/systemd/user/` |
| `50-wrx-bluez-headless.conf`, `51-wrx-wired-audio.conf` | `~/.config/wireplumber/wireplumber.conf.d/` |
| `60-wrx-echo-cancel.conf` | `~/.config/pipewire/pipewire.conf.d/` |

Arrange for `v4l2loopback` to load at boot. Reload systemd in both scopes and enable the selected system and user services. Pair the phone and configure network credentials locally before enabling a read-only root.

## Expected result

The bench host enumerates the gadget, mounts the FAT32 image, and receives the 800×480 bulk stream. On the Pi, the Sway capture feeds `/dev/video40` and the display, gadget, video, and touch services run.

## If verification fails

Check `journalctl -u wrx-gadget -u wrx-video -b` and `journalctl --user -u wrx-display -b`. Check for `/dev/video40`, splitter wiring, the kernel/module version, and the bulk mode setting. Verify the bench before using the car as the USB test host.
