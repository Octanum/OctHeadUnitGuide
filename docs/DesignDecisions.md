# Design decisions

Why the build looks the way it does, what was tried instead, and why those
alternatives lost. Evidence comes from the originating build (one Canadian
2017 WRX, Clarion `PF3695AB` / `CV752CL`). Treat it as that build's
experience, not as proof for other hardware.

## The overall shape: a Pi presenting a USB device

**Chosen:** the Clarion keeps its factory bootloader, kernel, updater and
interface. One small launcher added to the OS (build 216) looks for
`wrx-env/start.sh` on USB media at startup. A Raspberry Pi 4 plugs into the
Clarion's USB port and pretends to be one combined USB device:

- a camera carrying the Pi's screen (Android Auto from LIVI);
- two serial lines (a developer command shell, and touch messages);
- a USB stick holding `wrx-env`.

**Why:**

- **The firmware change stays as small as possible.** This is the only
  head unit, and no cold-boot recovery has been demonstrated. A single
  added startup script means a boot without the stick is a factory boot.
- **Everything else can change without reflashing.** WRX mode and its tools
  live on the stick, and the Pi's side is ordinary Linux.
- **The Clarion's 2011-era CPU can't run Android Auto itself.** The Pi does
  the heavy work. The Clarion only displays frames and passes touches back.

**Alternatives:**

- **Modifying the stock Qt interface.** Higher risk, every change needs a
  flash, and the offline emulator never rendered the stock UI.
- **Flashing more of the system.** Rejected for the same recovery reason.

## How the project got to the Pi

1. **A USB HDMI capture adapter (MS2109) plugged into the Clarion,** showing
   a phone or another device's HDMI output. It worked at 720×480 YUYV, about
   15.6 fps. That proved the Clarion could display a USB camera stream. But
   it meant unplugging the WRX stick, and touch could not reach the source.
2. **An Android tablet as the companion USB device** (developer link over
   Wi-Fi). It proved the stick, serial link and launcher design. It was
   dropped for the Pi, which can run Android Auto and present a camera.
3. **A Raspberry Pi 4 composite USB device,** the current design.

## Video: bulk UVC, raw YUYV, 800×480

**Chosen:** a UVC camera with a **bulk** video endpoint, sending
uncompressed 800×480 YUYV at 15 fps in 64 KB payloads. This needs a patched
`usb_f_uvc` kernel module on the Pi (`pi/uvc-bulk/`).

**Why bulk:** the Pi's stock UVC gadget uses an *isochronous* endpoint. On
the Clarion's old USB host controller (MUSB, Linux 2.6.37) that stream
scrambled:

- wrapped rows and pieces of other frames;
- green flashes;
- the Pi logged UVC request errors (`-61`).

Lower frame rates and smaller packets reduced it but never removed it (5 fps
still corrupted). The HDMI adapter that worked used a bulk endpoint, and a
bulk prototype on the Pi was clean at once.

**Why raw YUYV and not MJPEG:**

- MJPEG would need software JPEG decoding on the Clarion's CPU, which was
  expected to be too slow.
- The MJPEG experiment opened a camera and drew zero frames.
- Raw YUYV is converted to RGB in a GPU shader, which the Clarion handles
  easily.

**Why 800×480:**

- It's the Clarion screen's native size, so no scaling is needed.
- At 720×480 the picture was clean but slightly off in proportion.

**Why 64 KB payloads:** they were measured in the car.

| Payload | Frame rate |
| --- | --- |
| 16 KB | about 8 fps |
| 64 KB | about 13 fps |

64 KB is the most the patch allows.

**Why 15 fps and not lower:**

- The Clarion displays about 13 fps.
- 10 fps was tried, to free head-unit CPU. It looked less fluid and didn't
  fix anything it was meant to fix.

## Audio: a USB sound card into the AUX input

**Chosen (since 2026-12-02):** the Pi plays Android Auto's sound to a USB
sound card (an Anker USB-C to 3.5 mm adapter) and a plain AUX cord into the
car's AUX input. WRX mode keeps the car on AUX. The Pi's built-in Bluetooth
is only for the phone.

- **Volume:** the card starts at 40% by default in PipeWire, which sounded far
  too quiet. `pi/51-wrx-wired-audio.conf` sets
  `device.routes.default-sink-volume = 1.0`, so a new sound card starts at
  100%. Control loudness with the car's volume knob.
- **Default output:** the card is the only USB sink, so it becomes the default
  by itself. Don't install extra sinks that outrank it.
- **Not every adapter has a mic input.** One unit of the same adapter model had
  a microphone input and another had playback only. Check with `lsusb` and
  `wpctl status` before relying on it.

**Why it replaced Bluetooth to AUX:** the earlier design used a UGREEN CM309
Bluetooth receiver through a dedicated USB Bluetooth adapter. It worked, but:

- a second Bluetooth adapter can swap the adapter numbers (`hci0`/`hci1`) at
  boot, and LIVI's `btAdapter` setting is by number, so wireless Android Auto
  stopped connecting until the number was fixed;
- the audio path had one more device that could drop or crackle;
- a wired card needs no pairing, no reconnect handling and no keeper service.

The Bluetooth route is still in the repository (`wrx-bt-audio.*`), not enabled.

**Alternatives tried:**

1. **USB audio to the Clarion** (the Pi streams PCM over a serial line; a
   small player on the Clarion writes it to `/dev/dsp`). It worked at the
   menu: full rate, low delay, no drops. But whenever touch messages used the
   same serial line, the Clarion stopped collecting the incoming audio.
   - First with two programs opening the line.
   - Then even with one program owning it: bursts of touch writes stopped
     the Pi's receive side, and the Clarion's USB controller then starved the
     audio.

   Abandoned. It also made the Clarion's busy CPU do the audio work.
2. **Bluetooth through the Pi's built-in adapter.** It crackled. The built-in
   chip shares one radio between Wi-Fi (also used for wireless Android Auto)
   and Bluetooth.
3. **The Pi's 3.5 mm jack.** Not used. It's PWM-based, so hissy and quiet,
   and it would pick up engine whine on car power.
4. **The car's own Bluetooth.** Not used. The Clarion would decode the
   audio on a CPU that's already near its limit in VIDEO, through stock
   software that showed signs of strain.

**Why AUX is a good end point:** the Clarion's CPU never touches the audio.
A wired USB sound card can pick up engine whine through a ground loop. Watch
for it, and fix it with a ground-loop isolator. (A Bluetooth receiver
powered from the car and wired to AUX can have the same problem.)

## Microphone: a USB webcam mic with echo cancellation on the mic only

**Chosen:** the webcam's microphone goes through a PipeWire WebRTC echo
canceller (`pi/60-wrx-echo-cancel.conf`, noise suppression and automatic gain
on) to LIVI's calls and Assistant.

**Monitor mode, not normal mode:** the canceller needs to know what is being
played. The module can sit in the playback path (normal mode, with a virtual
sink feeding the sound card) or listen to a copy (`monitor.mode = true`,
using the sound card's monitor as the reference).

- **Normal mode** glitched the music: about 98 underruns in a few minutes on
  the canceller's playback leg, even with both devices on USB clocks. Part of
  that may have been the Pi's CPU being pinned at the time (see "The Pi's
  USB thread spun at 97%" in the Lessons page), so it could deserve another
  try.
- **Monitor mode** leaves the music untouched. If the canceller struggles,
  only the mic (what the caller hears) suffers. This is the tested setting.
- The delay between playback and the echo reaching the mic (sound card, cord,
  amp, speakers, cabin) is unknown in both modes; the canceller has to find
  it. Normal mode doesn't know it better.

A call test with the canceller on in monitor mode gave no complaints, but no
measurement of echo was made.

## Touch: messages on a serial line

The Clarion's VIDEO screen reads its own touchscreen and sends
`WRX-TOUCH` lines to the Pi over the data serial line. A Pi service turns
them into a virtual touchscreen that Android Auto (LIVI in a headless Sway
session) receives. This direction (Clarion to Pi) proved reliable. It's the
reverse direction, alongside it, that caused the USB-audio trouble above.

## The WRX menu and home screen

- **The home screen is the main menu:** the clock (with seconds) and
  volume, then VIDEO, GAMES, SYSTEM, CAMERA and EXIT buttons. VIDEO is first
  and the default.
- **Removed as the setup moved to Android Auto:**
  - the weather;
  - the MP3 player and MUSIC menu;
  - the phone signal/battery corner and the Bluetooth internet loop. The
    phone no longer connects to the car itself.
- **Buttons in VIDEO (since 2026-12-03):**
  - Wheel previous/next track change the Android Auto track. The head unit
    writes `WRX-KEY NEXT` or `WRX-KEY PREV` to the data serial line, and
    `wrx-touch` presses LIVI's next/previous keys. They were removed on
    2026-11-26 (they didn't get through); the Pi side tested fine from the
    head unit's shell, and they work now.
  - **Wheel volume is removed everywhere in WRX mode.** The volume knob works
    by itself on every screen, and the wheel version had two problems: the
    car repeats a "held" volume key until a release message arrives, so a
    late release on the busy head unit overshot (a lost release once ran the
    volume from 8 to 40), and in VIDEO one press moved the volume by 2
    although the head unit sent one request.
  - **Pushing the volume knob (key 116, "power") toggles mute** on the home
    screen and in VIDEO, through `audio_set_mute_onoff`. The car itself does
    nothing on a short push.
  - The wheel's mute/OK button is Select in menus and does nothing in VIDEO.
    Back leaves VIDEO.

## The clock: an offset, never the Clarion's real clock

- The Clarion's clock keeps counting while the car is off, but from a wrong
  base date (around 2000). WRX mode adds a saved offset (`CLOCK_OFFSET`)
  for its home screen.
- The SYSTEM menu has ±1 minute buttons for manual adjustment.
- The originating build had an experimental Pi sync service that used the developer link. The service was observed running, and its effect on the Clarion clock in the car remains unverified. The public guide omits that Pi service and leaves the developer link disabled by default.

**Why not set the Clarion's real clock:**

- Stock software might reset it, or react badly to a 26-year jump.
- File system "last mounted in the future" checks could stall a boot.
- No cold-boot recovery exists.

The offset never touches stock state.

## The Pi's SD card: read-only with a RAM stick

The Pi's power is cut at every key-off.

**Why not a battery:** a power bank can't live in a car that sees about −30
to +30 °C. Lithium cells must not charge below 0 °C. A supercapacitor UPS
board was considered and is optional.

**What was done instead:**

- The Pi's root and boot partitions run read-only (Raspberry Pi OS overlay).
- The virtual stick is copied from a 256 MB template into RAM at boot, so the
  Clarion can still write its logs and settings during a drive.
- Those writes vanish at power-off. That's accepted.

**Why the stick is 256 MB:** a large image on the overlay would be copied
whole into RAM on its first write. The original 12 GB music image would have
exhausted the Pi 4's 2 GB.

**Changes that must persist** (a new phone pairing, LIVI settings) are made
with read-only mode switched off, then switched back on.

## Hardware choices

- **Raspberry Pi 4 (2 GB).** A Pi Zero 2 W was considered and rejected:
  - one USB port, needed for the gadget, leaving none for the Wi-Fi adapter,
    sound card or mic;
  - 2.4 GHz-only Wi-Fi, while wireless Android Auto needs 5 GHz;
  - 512 MB RAM.
- **A separate 5 GHz USB Wi-Fi adapter** for the wireless Android Auto
  hotspot. Built-in Wi-Fi stays free.
- **A USB-C power/data splitter,** so the Pi takes power from a supply and
  data from the Clarion.
