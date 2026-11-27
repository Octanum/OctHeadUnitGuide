# Troubleshooting and recovery

> [!WARNING]
> **There is no verified cold-boot recovery path for an unbootable Clarion.** Use a unit you are prepared to replace.

| Observed state | Next check |
| --- | --- |
| Clarion boots normally, WRX never opens | Check that the runtime virtual USB is mounted and exposes `wrx-env/start.sh`. Check the Pi gadget and video services. |
| WRX boots, VIDEO is black | Verify that Android Auto is projecting into LIVI and that the Pi's bulk YUYV stream is active. The MJPEG experiment opened a camera and drew zero frames. Use the tested raw configuration. |
| Need the factory interface | Shut the car off, detach the runtime USB/Pi, then boot normally. Factory mode does not remove the installed launcher. |
| Unit boots straight to "The update process will now be started" every time | The update flag is set until an update completes. See [Firmware update history](FirmwareUpdateHistory.md). During the originating 215 recovery, the complete 215 package worked when the USB was inserted after this screen appeared. The insertion sequence for the later 216 flash was unrecorded. |
| Stock updater is already running | Record the exact version, error and progress. The complete, correctly targeted version 215 payload previously completed under updater 048 from an already-running recovery state. That is the extent of the observed result. |
| Clarion cannot boot or reach an update prompt | Stop this guide. A reliable recovery trigger from this state was never demonstrated. Seek repair help or replace the unit. |

**Restoring factory firmware and booting into the factory interface are separate procedures.** The USB launcher depends on normal startup. Removing the runtime USB bypasses WRX mode on a functioning system. Reflashing an earlier package on an unbootable unit is outside the verified procedure.

Keep normal troubleshooting read-only where possible. Use a newly sanitized excerpt if sharing logs, screenshots, or device output in a public issue.
