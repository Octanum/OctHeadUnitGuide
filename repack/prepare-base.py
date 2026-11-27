"""Prepare the complete 215 package for the tested Canadian PF3695AB."""

import argparse
import shutil
from pathlib import Path


US_ID = "16200702"
CANADIAN_ID = "16220702"
BRANCH = "FFFFFFFF"
MODEL_ID_OFFSET = 0x12
US_MODEL_BYTES = bytes.fromhex("02 07 20 16")
CANADIAN_MODEL_BYTES = bytes.fromhex("02 07 22 16")


def prepare(source: Path, target: Path) -> None:
    source = source.resolve()
    target = target.resolve()

    if source == target or source in target.parents:
        raise ValueError("Choose a new output directory outside the original package.")
    if target.exists():
        raise FileExistsError(f"Output directory already exists: {target}")

    branch = source / "UPDATE" / US_ID / BRANCH
    programs = branch / "PROG"
    inner_manifest = branch / US_ID / "product.inf"
    root_files = ("product.inf", "SU13XXXX.048")
    required_files = (
        *(source / name for name in root_files),
        inner_manifest,
        programs / "S216NSSB.215",
        programs / "SB13XXSB.030",
        programs / "DN13N6SB.002",
    )
    for path in required_files:
        if not path.is_file():
            raise FileNotFoundError(f"Required input missing: {path.relative_to(source)}")

    manifest = bytearray(inner_manifest.read_bytes())
    model_span = slice(MODEL_ID_OFFSET, MODEL_ID_OFFSET + len(US_MODEL_BYTES))
    if len(manifest) != 1024 or manifest[:4] != b"PINF":
        raise ValueError("Expected the tested 1,024-byte PINF manifest layout.")
    if manifest[model_span] != US_MODEL_BYTES:
        raise ValueError("The model ID in the inner manifest does not match the U.S. package.")
    manifest[model_span] = CANADIAN_MODEL_BYTES

    new_branch = target / "UPDATE" / CANADIAN_ID / BRANCH
    new_manifest_dir = new_branch / CANADIAN_ID
    new_manifest_dir.mkdir(parents=True)
    for name in root_files:
        shutil.copyfile(source / name, target / name)
    shutil.copytree(programs, new_branch / "PROG")
    (new_manifest_dir / "product.inf").write_bytes(manifest)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Extracted full U.S. 215 package")
    parser.add_argument("target", type=Path, help="New Canadian-targeted output folder")
    args = parser.parse_args()
    try:
        prepare(args.source, args.target)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Prepared {args.target}")


if __name__ == "__main__":
    main()
