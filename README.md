# OctHeadUnitGuide

> [!WARNING]
> **WORK IN PROGRESS. USE A HEAD UNIT YOU ARE PREPARED TO REPLACE.**
>
> This project flashes modified firmware. A failed flash can leave the head unit unusable. There is no verified recovery procedure for a unit that stops booting. Proceed only if you are willing and able to replace it.

**Use an AI coding assistant for guidance.** Open this repository in your assistant and ask it to read [AGENTS.md](AGENTS.md). Give it the head-unit model, Subaru part number, current software version, and the computer you will use to prepare the files. Begin with identification and have the assistant verify each result with you before moving forward.

## Setup order

1. [Identify the hardware](docs/01-IdentifyHardware.md)
2. [Prepare the firmware](docs/02-PrepareFirmware.md)
3. [Prepare the Pi and runtime USB](docs/03-PrepareRuntimeUSB.md)
4. [Install the Clarion launcher](docs/04-InstallLauncher.md)
5. [Verify first boot and configure read-only operation](docs/05-VerifyFirstBoot.md)

Read [Troubleshooting and recovery](docs/Recovery.md) before preparing to flash.

This independent guide documents wireless Android Auto on a factory Clarion display. The originating build used a Canadian 2017 WRX, Clarion `PF3695AB` / `CV752CL`, Subaru part `86201VA750`, and a Raspberry Pi 4. It displayed 800×480 raw video at about 13 fps, supported touch, and used wired audio (a USB sound card into the AUX input). This public draft uses the tested design. Its sanitized source and setup instructions still need independent verification.

<p align="center">
  <img src="docs/images/clarion-doom.jpg" width="640" alt="The factory Clarion display in the WRX dashboard running Doom from WRX mode">
</p>
<p align="center"><sub>The stock Clarion in the car, running Doom from WRX mode.</sub></p>

## Is this worth doing?

Honestly, this was mostly an interesting project. It works, but it isn't
polished:
- the video is about 13 fps;
- in VIDEO only the track buttons and the volume knob's mute push work; wheel volume was removed;
- call echo cancellation is basic (the mic only; see the design notes);
- the firmware step carries real risk.

The same money could just as easily go to replacing the head unit, or to a
standalone Android Auto display. What this approach keeps is the factory
look and fit, and a working stock unit underneath. Weigh that against the
cost of your time, and against how well the setup holds up long-term:
- **Durability compared with the alternatives.** An aftermarket head unit
  or a cheap Android Auto display is third-party hardware too, and quality
  varies a lot. Cheap displays in particular can struggle with heat and cold.
  This setup keeps the factory screen, but adds its own consumer parts: the
  Pi, its SD card, USB adapters, a USB sound card, a splitter and cables.
  None of them is made for a car, and any one failing takes the setup down.
  Nobody knows yet whether it outlasts a purpose-built aftermarket unit or a
  budget display, or does worse.
- **Custom software you have to maintain yourself.**

## Beyond this head unit

The design isn't really specific to the WRX or this Clarion:
- a small launcher added to the stock system;
- a Raspberry Pi presenting itself as a USB camera, serial lines and a
  USB stick;
- the stock unit displaying the camera stream and passing touches back.

Many factory head units run embedded Linux with a USB host port and a
standard USB camera (UVC) driver, and the same approach may work on them.

What changes from unit to unit:
- how to get a launcher onto the system (the firmware step);
- which USB drivers the unit's kernel has;
- how its USB controller copes with streaming. This Clarion needed bulk
  instead of isochronous video.

Treat other units as unverified until someone tests them.
[Design decisions](docs/DesignDecisions.md) and
[Lessons and pitfalls](docs/LessonsAndPitfalls.md) describe what to look out
for.

This is a public repository. Examples use placeholders for personal and device-specific information. The vendor firmware is obtained separately. The U.S. `86201VA680` update package for `CV682UL` is listed on page 4 of [Subaru service bulletin 15-199-16R](https://static.nhtsa.gov/odi/tsbs/2020/MC-10171930-0001.pdf). Prefer official Subaru or dealer sources and follow [step 02](docs/02-PrepareFirmware.md) to check the source and keep the files in ignored local paths.

## Reference notes

[Design decisions](docs/DesignDecisions.md) explains the choices and alternatives.
[Lessons and pitfalls](docs/LessonsAndPitfalls.md) covers known failures, fixes, and limitations.
[Firmware update history](docs/FirmwareUpdateHistory.md) records what happened on the originating unit.

## License

MIT, see [LICENSE](LICENSE). The kernel patch in `pi/uvc-bulk/` is GPL-2.0, like the driver it modifies. Vendor firmware and libraries are not included or covered.
