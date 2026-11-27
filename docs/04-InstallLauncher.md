# 04 — Install the Clarion launcher

> [!WARNING]
> **WORK IN PROGRESS. USE A HEAD UNIT YOU ARE PREPARED TO REPLACE.**
>
> If the unit stops booting, there is no verified recovery procedure. Only proceed if you are willing and able to replace it.

> [!CAUTION]
> **The originating unit got stuck in update mode while moving from 210 to 215.** The full 215 package completed after the USB was inserted at the already-running updater screen. The insertion sequence for the later successful 216 flash was unrecorded. Read [Firmware update history](FirmwareUpdateHistory.md) before flashing.

## Starting software

The originating unit followed **210 → 215 → 216**. Version 215 was the full, region-targeted stock payload. This launcher step covers **215 → 216** only.

- **210:** Stop before installing the launcher. Read the [215 update history](FirmwareUpdateHistory.md#what-happened-in-order) for the route observed on the originating unit. Verify 215 on the head unit before continuing here.
- **215:** Continue once the exact hardware match and the offline checks are confirmed.
- **216:** If the launcher is already installed, go to [first-boot verification](05-VerifyFirstBoot.md).
- **Any other or unknown version:** Stop before flashing. This guide has no verified path from that starting version.

## Prerequisites

Read [Recovery](Recovery.md) and [Firmware update history](FirmwareUpdateHistory.md). Confirm the exact model and starting software. Complete the offline firmware checks and the Pi bench checks. The operator must accept the replacement risk and control the flash. Arrange stable power for the duration.

## Inputs

The verified **firmware-update USB** from step 02. Leave the Pi and its runtime stick disconnected for the firmware update.

## Steps

1. Confirm the head unit reports 215. Boot normally and use the stock update prompt for the checked 216 package. Read the prompt and version before accepting. This is the documented stock method. The exact sequence used for the originating 216 flash was unrecorded.
2. Follow the stock update process. Keep power stable and follow the updater's instructions about the USB stick. If the displayed sequence differs, record the exact screen and consult [Recovery](Recovery.md) before improvising.
3. Record the exact version and any error shown. After successful completion, boot with the update USB removed.
4. Confirm the factory UI, radio, and reverse camera before connecting the Pi.

## Expected result

The updater reaches completion, the factory interface starts, and the software screen reports 216. The radio and reverse camera work. The launcher can now wait for `wrx-env/start.sh` on mounted USB media.

## If verification fails

Stop the guide at the first failed check. Separate an updater prompt, a running updater, and a unit that cannot boot. A successful 215 recovery from an already-running updater does not establish a recovery path for a bricked head unit.
