"""Fill in the size and checksum fields of a Clarion update image.
Usage: python seal_image.py INPUT OUTPUT
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from clarion_image import seal  # noqa: E402

source, destination = sys.argv[1], sys.argv[2]
with open(source, "rb") as f:
    sealed = seal(f.read())
with open(destination, "wb") as f:
    f.write(sealed)
