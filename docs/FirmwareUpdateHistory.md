# Firmware update history

> [!WARNING]
> Updating this head unit was **not** straightforward on the originating build.
> The expected path went to a black screen, and the unit was stuck in update
> mode until a different sequence worked. Read this before flashing.

This records exactly what happened on the originating unit: a Canadian 2017
WRX, Clarion `PF3695AB` / `CV752CL`, Subaru part `86201VA750`, starting from
software version 210. It's one unit's experience, not a tested procedure for
other units.

## The package

- **Source:** Subaru's U.S. `86201VA680` package for the 2017 WRX Clarion
  `CV682UL`, containing the full version 215 payload. No verified package
  for the Canadian `86201VA750` was available.
- **The stock U.S. package was refused** with "No program found in the USB
  memory". The updater compares the unit's internal model ID with the inner
  `product.inf`, and the region byte differs: `0x20` for U.S., `0x22` for
  Canada.
- **The change:** `16200702` became `16220702` in both nested directory names
  and in the inner manifest. Everything else (the root `product.inf`, the
  updater `SU13XXXX.048`, every program payload) stayed byte-for-byte U.S.
  See [step 02](02-PrepareFirmware.md).
- **Verification:** before each use, every file on the USB was checked
  against the prepared copy by SHA-256.

## What happened, in order

1. **Preflight with the full package.** With the normal interface running,
   the unit offered to start the update. This shows the changed model ID
   matched. **Later** was chosen, so nothing was written.
2. **The stock prompt, with a reduced package.** To limit risk, a reduced
   package left out the bootloader (`SB13XXSB.030`) and the DSP/tuner
   parameters (`DN13N6SB.002`). Accepting the stock prompt restarted the unit
   to a **backlit black screen**: no progress bar, no completion message.
3. **Stuck in update mode.** Every boot now showed "The update process will
   now be started" with updater **Ver. 045**.
   - With no USB inserted, it reported **E-00-01** (the updater's media
     check).
   - With the reduced USB **already inserted at boot**, it went to a
     **black screen**.
   - The USB's files still matched their checksums, and nothing new had been
     written to the stick.
4. **The full package, inserted after the update screen appeared.** The unit
   booted with the USB **out**. Once the Ver. 045 update screen was showing,
   the full-package USB went in. Progress reached about **16%**, and then
   the update ended there by itself: the screen went black again. Power was
   **not** cut during the update.
5. **The same USB, the same method, on the next boot.** The update screen now
   showed **Ver. 048**. With the USB inserted once the screen was visible,
   the update reached **100%**. The unit started normally and reported
   **Software Ver. 215**; the radio and reverse camera worked.

Later, the WRX launcher build (216: stock 215 plus one startup file) was
flashed and has run on every boot since. The records don't say which
insertion method that flash used. If you flash 216, note it for others.

## What this does and doesn't show

- **The U.S. payload with only the region ID changed works on this Canadian
  unit.** The complete package is what finally installed, so use it.
- **The reduced package's role is unknown.** The problems began during the
  reduced-package attempt, but that doesn't prove it caused them.
  - It may have caused them: its missing bootloader and DSP/tuner components
    could explain the black screens.
  - Or it may have been fine, with the trouble coming from how the USB was
    inserted, the update-mode state, or something else.

  Nobody knows which. Don't read the history as "the reduced package broke
  it", or as "the reduced package was harmless".
- **Late USB insertion succeeded during the 215 recovery.** The unit was already in update mode, and the full 215 package completed under updater 048. The recorded stock-prompt and USB-in-at-boot failures used the reduced package. The outcome of a stock-prompt install with the full 215 package remains unknown.
- **The 216 insertion sequence was unrecorded.** [Step 04](04-InstallLauncher.md) describes the stock method for 215 → 216. The late-insertion result applies to the observed 215 recovery.
- **The 16% stop is unexplained.** One clue: the updater was Ver. 045 before
  that attempt and Ver. 048 after it. That suggests the first run updated
  **the updater itself** before stopping, and the next run completed with the
  new updater. This is an inference, not verified.
- **Expect the possibility of an update that stops partway and goes black.**
  Here, the next boot carried on and completed. Subaru's procedure says to
  keep power and the USB connected until completion, and that was done.

## Why the unit kept booting into the updater

From static analysis of the stock bootloader and update library (nothing was
run on the car to test this):

- When an update starts from the normal interface, the OS sets a flag in
  flash and restarts. The bootloader sees the flag and boots the updater
  instead of the normal system.
- The flag stays set until an update **completes**. That's why every boot in
  steps 3–5 went straight to the update screen.
- **There is no user-accessible way to reach the updater from a cold boot:**
  no button combination, and no USB stick at power-on. The bootloader's
  other entry points are a serial console and board strap pins, both of
  which need the unit opened.
- The bootloader falls back to a backup kernel if the main one fails its
  check. That probably covers a broken kernel. It does **not** cover a broken
  root filesystem or interface, and nothing this guide changes is in the
  kernel.

**The consequence:** if a flash breaks the normal system *before* the update
flag is set, nothing known can bring the unit back without opening it. That's
why this guide asks for a unit you're prepared to replace, keeps the firmware
change to one added file, and keeps the factory updater and boot chain
untouched.

## References

- [Subaru reprogramming bulletin (NHTSA copy)](https://static.nhtsa.gov/odi/tsbs/2020/MC-10171930-0001.pdf): the applicability table on page 4, and the instruction to keep power and the USB connected on page 13.
- [Clarion PF3695AB parts list](https://www.pacparts.com/images/reference/930/PF3695AB.pdf)
- Obtain the U.S. `86201VA680` package from a trusted source. The SHA-256 manifest from [step 02](02-PrepareFirmware.md) verifies the USB copy against the locally prepared package.
