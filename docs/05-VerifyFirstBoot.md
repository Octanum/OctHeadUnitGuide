# 05 — Verify first boot and protect the Pi SD card

## Prerequisites

Firmware update complete. Factory UI and reverse camera verified. Pi bench checks complete. Begin with the vehicle parked.

## Inputs

The Pi and its runtime USB image, phone paired to LIVI, the tested AUX path, and the [read-only unit files](../pi/read-only/).

## Steps

1. Connect the Pi through the splitter. Boot and verify that WRX mode opens from the runtime image, then open VIDEO. Test touch, sound, and return to the WRX menu.
2. Parked, verify the reverse-camera handoff and verify factory mode with the Pi detached on a later boot. Test **Exit to Stock** with the Pi attached and powered. The runtime stick must accept the one-time flag across a Clarion reboot.
3. With the Clarion detached from USB, keep a trusted template at `/srv/wrx/stick-256m.img`. Install the two units in `pi/read-only/` into `/etc/systemd/system/` and the gadget drop-in under `/etc/systemd/system/wrx-gadget.service.d/`. Set `STICK_IMAGE=/run/wrxstick/stick.img` in `/etc/default/wrx-usb`.
4. Stop `wrx-touch` and `wrx-video`, then stop `wrx-gadget`. Reload systemd, start `wrx-gadget`, `wrx-video`, and `wrx-touch`, and confirm the gadget points to the RAM copy. With the head unit detached, compare it to the template using `cmp`. Set up the Raspberry Pi OS overlay and boot-partition write protection using the options supported by the installed `raspi-config`, then reboot. The originating Pi used `raspi-config nonint enable_bootro` and `raspi-config nonint enable_overlayfs` from writable mode.
5. After reboot, verify both physical SD partitions have the `ro` mount option. Confirm `/run/wrxstick` is `tmpfs`, the gadget LUN points to `/run/wrxstick/stick.img` with `ro=0`, and the services start again. Test several parked, realistic key-off and cold-start cycles. Changes to the virtual stick and root overlay disappear when the Pi loses power.

## Expected result

WRX starts repeatedly in the car. Video, touch, AUX audio, and menu exit work. The tested raw feeder offers 15 fps and the originating Clarion measured roughly 13 fps. The Pi's physical SD mounts are read-only and the virtual stick stays writable in RAM.

## If verification fails

Identify whether the Pi booted, the Clarion mounted the virtual stick, and Android Auto projected. Those are separate checks. With the Pi detached and the Clarion rebooted, verify the factory interface. Use [Recovery](Recovery.md) for firmware and [step 03](03-PrepareRuntimeUSB.md) for Pi and USB problems.
