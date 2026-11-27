# 02 — Prepare the firmware offline

## Prerequisites

Complete [hardware identification](01-IdentifyHardware.md). Work on local copies and keep the original archive intact. Use Bash for the Docker example.

## Inputs

- Original U.S. Subaru `86201VA680` package for Clarion `CV682UL`, containing the full version 215 payload. Page 4 of [Subaru service bulletin 15-199-16R](https://static.nhtsa.gov/odi/tsbs/2020/MC-10171930-0001.pdf) identifies the package. Obtain it from a trusted source and confirm its provenance before repacking.
- Extract the original archive to `.local/firmware/86201VA680/`. That directory must directly contain `UPDATE/`, `product.inf`, and `SU13XXXX.048`.
- The [launcher](../launcher/S99zz_usbenv.psh) and [repack scripts](../repack/).

## Steps

1. Run `python3 repack/prepare-base.py .local/firmware/86201VA680 16220702-preflight` from the repo root. On this package, the region byte is `0x20` in the U.S. ID `16200702` and `0x22` in the tested Canadian ID `16220702`. The helper creates both nested directories under the Canadian ID and changes byte `0x14` of the inner binary manifest from `20` to `22`. The four-byte model field starts at offset `0x12` and is little-endian. It keeps the root manifest, updater, and every file under `PROG/` byte-for-byte. The manifest-generation utilities and CSV shipped next to the source `product.inf` stay out of the update stick. Do not extrapolate other country codes.
2. Generate and verify the OS filesystem change. The build inserts `/etc/rcS.d/S99zz_usbenv.psh` and names the resulting image `S216NSSB.216`. The historical launcher comment about flashing predates the successful test.

   ```bash
   mkdir -p repack/out
   docker run --rm \
     --mount "type=bind,source=$PWD,target=/hu,readonly" \
     --mount "type=bind,source=$PWD/repack/out,target=/out" \
     debian:bookworm sh -c 'apt-get update -qq &&
       apt-get install -y python3 e2fsprogs &&
       sh /hu/repack/build-image.sh &&
       bash /hu/repack/verify-image.sh'
   python3 repack/make-package.py
   ```

3. Inspect the assembled folder `16220702-usbenv/`. The working update stick has the folder's **contents** at its FAT32 root.

   ```text
   product.inf
   SU13XXXX.048
   UPDATE/16220702/FFFFFFFF/16220702/product.inf
   UPDATE/16220702/FFFFFFFF/PROG/S216NSSB.216
   UPDATE/16220702/FFFFFFFF/PROG/<other original payloads>
   ```

4. After copying the update package to the identified USB stick, run `sha256sum -c /path/to/16220702-usbenv.sha256` from the USB root, substituting the local path to the generated manifest. This verifies that the USB matches the locally built package. Authenticating the downloaded archive requires separate evidence, such as an official source or a trusted reference hash.

## Expected result

The repack verification finds one added startup file in the OS. The assembled package replaces the OS image and updates its filename in the inner manifest. The copied USB passes every SHA-256 check. The historical complete package had 15 files.

## If verification fails

Keep the USB out of the head unit. Check extraction depth, part number, byte-for-byte integrity, and the inner manifest location. In the originating work, an update attempted with a reduced package (components omitted) went to a black screen. Whether the reduced package caused that is unknown; see [Firmware update history](FirmwareUpdateHistory.md). Preserve the full input payload and investigate mismatches offline.
