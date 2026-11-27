"""Header checksum used by Clarion update images (S116, S216, SU13 ...).

Layout of the 512-byte header, at offset 0x80:
    0x80  u32  0xFFFFFFFF
    0x84  u32  checksum
    0x88  u32  total file size in bytes, header included
The checksum is the 32-bit sum of every little-endian 32-bit word in the whole
file, with the checksum and size fields treated as zero and the end padded
with zero bytes to a multiple of 4. This matches the routine the stock
bootloader runs (SB13XXSB.030 at 0x8FA91A10).
"""
import struct
import sys

CHECKSUM_OFFSET = 0x84
SIZE_OFFSET = 0x88


def compute_checksum(data):
    buffer = bytearray(data)
    buffer[CHECKSUM_OFFSET:CHECKSUM_OFFSET + 4] = b"\0\0\0\0"
    buffer[SIZE_OFFSET:SIZE_OFFSET + 4] = b"\0\0\0\0"
    buffer += b"\0" * (-len(buffer) % 4)
    words = struct.unpack("<%dI" % (len(buffer) // 4), buffer)
    return sum(words) & 0xFFFFFFFF


def read_header(data):
    return struct.unpack_from("<II", data, CHECKSUM_OFFSET)  # (checksum, size)


def seal(data):
    """Return data with its size and checksum fields filled in."""
    buffer = bytearray(data)
    struct.pack_into("<I", buffer, SIZE_OFFSET, len(buffer))
    struct.pack_into("<I", buffer, CHECKSUM_OFFSET, compute_checksum(buffer))
    return bytes(buffer)


if __name__ == "__main__":
    for path in sys.argv[1:]:
        data = open(path, "rb").read()
        stored, size = read_header(data)
        computed = compute_checksum(data)
        status = "OK" if stored == computed and size == len(data) else "MISMATCH"
        print(f"{status}  stored={stored:08x} computed={computed:08x} "
              f"size={size} actual={len(data)}  {path}")
