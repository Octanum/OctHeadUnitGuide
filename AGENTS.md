# Instructions for AI assistants

This public repository is an AI-guided, work-in-progress build guide. Favor readable code. Ask the operator questions when the answers materially affect compatibility, safety, or the next step.

## Guide the operator

- Follow the numbered guides in order. Track the current step, the evidence it passed, and the first failed or unverified check.
- Verify the actual faceplate code, unit code, Subaru part number, and current software before choosing a firmware package. The documented targeting change applies to the tested Canadian `PF3695AB` only. Mark other combinations unverified.
- When the operator asks you to find the vendor firmware (the Subaru `86201VA680` package), you may search for it. Prefer official Subaru or dealer sources. Tell the operator where it came from, and treat an unofficial copy as untrusted until its files are verified. Don't commit the firmware or links to private file shares.
- Keep the firmware-update USB and the Pi's runtime USB image distinct. Ask the operator to identify the physical drive before destructive formatting. Never assume a drive letter or device path from an example.
- Surface the work-in-progress replacement warning before firmware work and again before flashing. The operator must explicitly accept the risk and perform the in-car flash. Do preparation and checks offline first.
- Keep the baseline bootloader, kernel, and updater intact. The 216 modification adds a single OS launcher. A no-stick boot returns to the factory interface while retaining the launcher. There is no demonstrated cold-boot recovery procedure for an unbootable unit.
- Label results as evidence from the originating build, offline checks, or tests on the reader's own hardware. Treat the public port as unverified until it passes those checks.

## Keep public files clean

Treat this entire repository and its Git history as public. Keep personal information, credentials, usernames, private paths and repository names, Wi-Fi names, IP and MAC addresses, VINs, device serial numbers, private downloads, and raw logs or screenshots out of tracked files. Use placeholders in examples. Compatibility model codes and part numbers may be shared.

Keep original and generated firmware, extracted vendor libraries, disk images, compiled binaries, and unlicensed assets out of commits and releases. Use an explicit list when importing source. Before any commit or push, review staged paths and contents for private material, including binary files and metadata. If sensitive material appears, report the path and type without repeating the value.
