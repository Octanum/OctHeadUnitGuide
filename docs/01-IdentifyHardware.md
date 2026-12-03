# 01 — Identify hardware

## Prerequisites

Read the replacement warning in the [README](../README.md) and [Recovery](Recovery.md). Have a FAT32-capable USB stick dedicated to firmware preparation, and a computer with Python 3 and Docker or an equivalent Debian environment.

## Inputs

| Item | Recorded on the originating build |
| --- | --- |
| Vehicle | Canadian 2017 Subaru WRX |
| Head unit | 6.2-inch Clarion; unit code `PF3695AB`; faceplate `CV752CL` |
| Subaru part | `86201VA750` |
| Software | Started at 210, reached 215 with the full region-targeted stock payload, then installed launcher build 216 |
| Companion | Raspberry Pi 4; Raspberry Pi OS Lite 64-bit; tested kernel `6.18.60+rpt-rpi-v8` |
| Pi to Clarion | PiKVM USB-C power/data splitter; Clarion on the data side; regulated 5 V / 3 A supply on the power side |
| Tested audio | USB-C to 3.5 mm sound card (Anker A8195) and a plain AUX cord into the Clarion AUX; LifeCam VX-800 microphone. Earlier build: Bluetooth receiver (UGREEN CM309) through a dedicated USB Bluetooth adapter |

## Steps

1. Record the physical part number, faceplate and unit codes, and software version shown by the unit. Keep unique identifiers private.
2. Verify that the factory UI, radio, and reverse camera work before making changes.
3. Identify the two USB roles. The physical firmware-update stick holds the update package. The Pi presents a separate runtime stick with `wrx-env/start.sh`.
4. Plan the Pi power connection and keep the firmware-update stick unplugged until the flashing guide calls for it.

## Expected result

The reader can identify their unit, report the starting software version, and name which storage device belongs to each role.

## If verification fails

Stop preparation for flashing. The tested mapping covers the exact unit above. Similar model years, faces, and connectors are insufficient evidence of compatibility.
