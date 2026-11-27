# Lessons and pitfalls

Problems hit on the originating build: what they looked like, what caused
them, and what fixed them. Read this before debugging; most symptoms here
are misleading at first.

## Firmware

- **The first update went to a black screen and left the unit in update
  mode.** That attempt used a reduced package (no bootloader or tuner data)
  through the stock prompt.
  - It's unknown whether the reduced package caused this, or the trouble
    came from something else, such as when the USB was inserted.
  - What finally worked: the complete, correctly targeted 215 package,
    inserted after the update screen appeared. It reached about 16% in
    updater `045`, then 100% in updater `048` on the next boot.
  - Keep the full payload and change only what's documented. Details:
    [Firmware update history](FirmwareUpdateHistory.md).
- **Recovery is still unproven.** The one recovery started from a unit
  already in update mode. Nobody has shown how to reach the updater from a
  normal cold boot of a unit that won't start. Plan as if a failed flash
  means replacing the unit.

## Video

- **The picture scrambled with green flashes.** This is the isochronous UVC
  endpoint on the Clarion's MUSB host. Use the bulk build. Lowering the
  frame rate only hides it.
- **About 5 fps, and the Clarion's CPU at about 90% in VIDEO.** The bulk
  patch had given the Clarion a camera endpoint with 64-byte packets instead
  of the 512 required at high speed.
  - The cause: `usb_ep_autoconfig()` rewrites a bulk descriptor's
    `wMaxPacketSize` to the full-speed 64. The patch handed it the
    high-speed descriptor and didn't restore 512 afterwards.
  - The symptoms: the Clarion logs "invalid maxpacket 64", its
    `ep_81/wMaxPacketSize` reads `0040`, and the `cppi41_dma` interrupt rate
    reaches about 64,000/s.
  - The fix (now in `pi/uvc-bulk/apply-bulk.py`) gave about 13 fps and about
    23,500 interrupts/s.
- **How it was found:** counting interrupts. Compare
  `/proc/interrupts` on the Clarion over a few seconds, with VIDEO open and
  with VIDEO closed. `top` alone misleads; see "CPU blamed on the wrong
  process" below.
- **A rebuilt camera module doesn't take effect.** The gadget script only
  reloads `usb_f_uvc` when switching between bulk and isochronous mode.
  After installing a rebuilt module, stop the services, run
  `rmmod usb_f_uvc`, then start them.
- **VIDEO was black after a cold start.** GStreamer dropped frames as "too
  late". Fix: `sync=false` on the gadget sink.
- **The capture service crash-looped** with "not a capture device". The
  capture used damage-based recording (`wf-recorder` without `--no-damage`)
  and went idle on a static screen. Use `--no-damage` for a steady stream.
- **The UVC function must come first in the gadget.** Otherwise hosts'
  probes stall (interface numbering).
- **Hosts:** Windows' camera stack rejects the gadget camera. Bench-test
  with a Linux host (a second Pi works).

## USB in general

Most of this project's trouble was USB. The Clarion's host side is a MUSB
controller on Linux 2.6.37; the Pi's device side is `dwc2` on a current
kernel.

**Covered elsewhere on this page:**
- isochronous video scrambling;
- the 64-byte packet bug;
- USB audio stalling when touch shared the line;
- the gadget hanging on stop;
- the stick left dirty.

**Others worth knowing:**
- **Endpoint budget.** The composite device (camera, two serial lines,
  stick) uses all 7 of the Pi's IN endpoints. Adding another function means
  removing one.
- **Packet and payload limits.**
  - Isochronous: 2048 bytes worked; 3072 failed with "No suitable fifo".
  - Bulk: the stock configfs limit on `streaming_maxpacket` is 3072. The
    patch raises it to 65536, because there it means the payload size.
- **The camera only appears once something feeds it.** The UVC function
  exists, but the Clarion sees a working camera only after the video service
  opens the gadget's video device.
- **Feeding the camera:** the standard `uvc-gadget` program can't read from
  `v4l2loopback` (no buffer export). Use GStreamer's `uvcsink`.
- **Control-request errors in the prototype.** The standalone GadgetFS bulk
  camera initially exited on `EL2HLT` and `EBUSY` during control reads.
  Handling and retrying them fixed it.
- **The Clarion's kernel logs "Data toggle same as previous" from MUSB**
  steadily, about 16 a minute, with or without video. They didn't line up
  with any visible fault.
- **Not every USB camera works on the Clarion.** A LifeCam webcam failed on
  it, while an MS2109 HDMI capture adapter (bulk, YUYV) worked.
- **Every Pi gadget restart is a full unplug and replug for the Clarion.**
  VIDEO closes, and the developer link needs a new handshake.

## USB audio to the Clarion (abandoned)

- **It worked at the menu, then stopped as soon as VIDEO opened.** VIDEO's
  touch code opened the same serial line. Even after one program owned the
  line, bursts of touch messages stalled the Pi's receive side. The
  Clarion's USB host then got stuck retrying the outgoing message and
  stopped collecting incoming audio.
  - Single writes were fine; bursts like a held touch were not.
  - Audio moved to Bluetooth to AUX. See
    [Design decisions](DesignDecisions.md#audio-bluetooth-to-the-aux-input).
- **Diagnosing who stalled:** the Pi's `dwc2` controller shows in debugfs
  whether an IN endpoint still holds data the host never collected (bit 31
  of `DIEPCTL`).
  - During a steady stream it's set most of the time, so on its own it
    proves nothing.
  - Combine it with the receiver's own packet counts.

## Pi audio

- **The music crackled after things had been clean.** After a Bluetooth
  reconnect, PipeWire picked its default output by priority. The echo
  canceller's sink and an old null sink outranked the Bluetooth receiver,
  so the audio went back through the crackling echo canceller.
  - Fix: don't install those configs.
  - Have the reconnect service set the receiver as the default on every
    reconnect.
- **The echo canceller crackled, and the mic failed.** It joined two
  devices with separate clocks (USB mic, Bluetooth speaker); its node error
  counters climbed constantly in `pw-top`. Without it, the audio is clean.
- **Audio "dips" during testing.** Android ducks media for notification
  sounds. Dips that lined up with messages arriving on the phone were that,
  not the car.
- **Bluetooth audio through the built-in adapter crackled.** The built-in
  chip shares its radio with Wi-Fi (including the wireless Android Auto
  hotspot). Use a separate USB Bluetooth adapter.

## Pi Bluetooth and Wi-Fi

- **The built-in Bluetooth/Wi-Fi chip hung.** Wireless Android Auto stopped
  connecting. LIVI logged "no Bluetooth (Authentication Failed)". The
  kernel logged `hci0: Opcode 0x0c03 failed: -110` and Wi-Fi timeouts.
  - Restarting the Bluetooth service didn't help; a Pi reboot (about 40 s)
    did.
  - It happened once, during a lot of service restarts. Watch for it.
- **Restarting PipeWire leaves Android Auto silent.** LIVI loses its audio
  connection. Restart LIVI afterwards: stop all `livi-*` processes,
  including the root `livi-helperd`, then start the display service.
- **LIVI rewrites its config on exit.** Stop all LIVI processes before
  editing `config.json`.

## The developer link and the gadget

- **The command link to the Clarion "never answered".** It had never once
  worked with the Pi (only with the earlier tablet). Things worth knowing:
  - The Clarion's shell prints a prompt before the end marker.
  - `link.sh` must ignore hangups and take over a stale lock left by a
    killed copy.
  - After a gadget restart, send the handshake again.
- **Stopping the gadget hung.** Removing the serial function blocks while
  any program still holds `/dev/ttyGS*` open. Stop the touch service (and
  any audio sender) before the gadget.
- **The stick was "not properly unmounted".** The gadget was restarted while
  a bench host had the virtual stick mounted. Unmount it on the host first,
  and `fsck.vfat -a` the image before editing it on the Pi.
- **`pkill -f PATTERN` over SSH killed the SSH session.** The pattern
  matched the session's own command line. Use `pkill -x NAME`.

## Clarion side

- **CPU blamed on the wrong process.** In VIDEO, `top` showed the stock
  `AudioNetworkController` at about 50%. Pausing it moved the load to
  `PhoneBTA`, and the total didn't change.
  - The cause: on this old kernel, interrupt time is charged to whatever
    task is running. Both services have threads that wake very often.
  - The real cost was USB video interrupts.
  - Don't pause stock services to "save CPU". A pause also produced a brief
    volume dip.
- **Settings toggles stopped working after a blanket text replace.**
  Changing defaults with a global search-and-replace also changed the
  `set_setting` calls inside the toggles. Change defaults where `setting`
  reads them, not by global replace.
- **Never open the framebuffer, TI video devices or VPSS sysfs** on the
  Clarion from your tools. It breaks the reverse camera.
- **Build against the Clarion's own glibc 2.11.** Some functions live in
  other libraries there; for example `clock_gettime` is in librt, so use
  `gettimeofday`. Check that the symbol versions stay at 2.11 or below.

## Known limitations

- **Video:** about 13 fps on the Clarion, not the full 15, with occasional
  skipped frames. The Clarion's CPU is near its limit in VIDEO.
- **Calls:** no echo cancellation, so the far end may hear some echo.
- **Clock:** the WRX home screen applies an offset to the Clarion's clock. Adjust it by hand in SYSTEM. Automatic Pi clock sync remains unverified in the car and is absent from the public setup.
- **Steering wheel:** no volume or track control inside VIDEO.
- **Read-only Pi:** nothing changed while driving is kept. Use writable mode
  for pairings and settings.
- **Recovery:** no cold-boot recovery for an unbootable Clarion.
