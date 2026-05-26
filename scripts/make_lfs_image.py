#!/usr/bin/env python3
"""
make_lfs_image.py — Build a LittleFS disk image for the /disk partition.

Packs one or more host files (or whole directories) into a LittleFS image
whose geometry (block size, block count, prog size, etc.) must match the
fstab node in the board overlay.

Requires:
    pip install littlefs-python

Usage
-----
    # Pack individual files
    python scripts/make_lfs_image.py \\
        --block-size  4096  \\
        --block-count 2048  \\
        --output      disk.img \\
        docs/index.html:/disk/www/index.html

    # Pack a whole directory (recursively)
    python scripts/make_lfs_image.py \\
        --block-size  4096  \\
        --block-count 2048  \\
        --output      disk.img \\
        --dir         www:/disk/www

Each positional argument is  <host-path>:<lfs-path>.
Each --dir argument is       <host-dir>:<lfs-dir>  (packed recursively).

Board geometry quick-reference
-------------------------------
  frdm_mcxn947  W25Q64 (8 MB QSPI)  : --block-size 4096 --block-count 2048
  rp2350_eth    RP2350 internal flash: --block-size 4096 --block-count <n>
                  (n = storage_partition_size_bytes / 4096)
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--block-size",  type=int, default=4096,
                        help="LFS block size in bytes (= flash erase-block-size)")
    parser.add_argument("--block-count", type=int, required=True,
                        help="Number of blocks (= partition_size / block_size)")
    parser.add_argument("--read-size",   type=int, default=1,
                        help="LFS read size in bytes (= flash read-block-size, usually 1)")
    parser.add_argument("--prog-size",   type=int, default=256,
                        help="LFS prog size in bytes (= flash write-block-size)")
    parser.add_argument("--cache-size",  type=int, default=256,
                        help="LFS cache size in bytes")
    parser.add_argument("--lookahead",   type=int, default=256,
                        help="LFS lookahead size in bytes")
    parser.add_argument("--output", "-o", type=Path, required=True,
                        help="Output image file path")
    parser.add_argument("--dir", action="append", default=[],
                        metavar="HOST_DIR:LFS_DIR",
                        help="Directory to pack recursively: host/dir:/lfs/dir "
                             "(may be given multiple times)")
    parser.add_argument("files", nargs="*",
                        metavar="HOST_PATH:LFS_PATH",
                        help="Individual files to pack: host/path:/lfs/path")

    args = parser.parse_args()

    if not args.files and not args.dir:
        print("ERROR: supply at least one file or --dir argument", file=sys.stderr)
        return 1

    # ---- Import littlefs-python ----
    try:
        import littlefs
    except ImportError:
        print(
            "ERROR: littlefs-python is not installed.\n"
            "       Install it with:  pip install littlefs-python",
            file=sys.stderr,
        )
        return 1

    # ---- Create filesystem ----
    fs = littlefs.LittleFS(
        block_size=args.block_size,
        block_count=args.block_count,
        read_size=args.read_size,
        prog_size=args.prog_size,
        cache_size=args.cache_size,
        lookahead_size=args.lookahead,
        name_max=255,
    )

    def lfs_write(host_path: Path, lfs_path: str) -> None:
        """Write one file into the LFS image, creating parent dirs as needed."""
        parent = lfs_path.rsplit("/", 1)[0]
        if parent and parent != "/":
            try:
                fs.makedirs(parent, exist_ok=True)
            except Exception:
                pass  # directory may already exist
        data = host_path.read_bytes()
        with fs.open(lfs_path, "wb") as f:
            f.write(data)
        print(f"  {host_path} → {lfs_path}  ({len(data):,} bytes)")

    # ---- Pack individual files ----
    for spec in args.files:
        if ":" not in spec:
            print(f"ERROR: argument must be HOST:LFS, got: {spec!r}",
                  file=sys.stderr)
            return 1

        host_str, lfs_path = spec.split(":", 1)
        host_path = Path(host_str)

        if not host_path.exists():
            print(f"ERROR: source file not found: {host_path}", file=sys.stderr)
            return 1

        lfs_write(host_path, lfs_path)

    # ---- Pack directories ----
    for spec in args.dir:
        if ":" not in spec:
            print(f"ERROR: --dir argument must be HOST_DIR:LFS_DIR, got: {spec!r}",
                  file=sys.stderr)
            return 1

        host_str, lfs_dir = spec.split(":", 1)
        host_dir = Path(host_str)

        if not host_dir.is_dir():
            print(f"ERROR: source directory not found: {host_dir}", file=sys.stderr)
            return 1

        for host_file in sorted(host_dir.rglob("*")):
            if not host_file.is_file():
                continue
            rel = host_file.relative_to(host_dir)
            lfs_path = lfs_dir.rstrip("/") + "/" + rel.as_posix()
            lfs_write(host_file, lfs_path)

    # ---- Write image ----
    args.output.parent.mkdir(parents=True, exist_ok=True)
    image_bytes = bytes(fs.context.buffer)
    args.output.write_bytes(image_bytes)

    total_bytes = args.block_size * args.block_count
    print(
        f"  LFS image → {args.output}  "
        f"({len(image_bytes):,} bytes, "
        f"{args.block_count} × {args.block_size}-byte blocks, "
        f"{total_bytes // 1024} KB total)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
