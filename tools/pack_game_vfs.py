#!/usr/bin/env python3
"""majistic-nx: pack read-only game files into a single contiguous RXVFS001 container (game_root.vfs).

Reduces 11,309 loose files on Switch FAT32 microSD down to 1 contiguous 512-byte sector-aligned
file (< 4 GB), cutting USB MTP transfer time from ~20 minutes to ~1 minute and eliminating FAT32
directory open() latency while keeping default.xex loose beside game_root.vfs.

Usage:
  python tools/pack_game_vfs.py --game "<extracted-disc-root>" --out "<out-dir>/game_root.vfs"
"""
import argparse
import os
import struct
import sys
import time

MAGIC = b"RXVFS001"
VERSION = 1
HEADER_SIZE = 32
DATA_ALIGN = 4096
ENTRY_ALIGN = 512
LOOSE_TOP = {"default.xex", "default.xexp", "game_root.vfs", "nxeart", "avatarassetpack"}
SKIP_PREFIXES = ("$systemupdate/", "$titleupdate/")


def align_up(val, align):
    rem = val % align
    return val if rem == 0 else val + (align - rem)


def collect_files(game_root):
    entries = []
    for dp, dns, fns in os.walk(game_root, followlinks=True):
        dns.sort()
        for fn in sorted(fns):
            full = os.path.join(dp, fn)
            rel = os.path.relpath(full, game_root).replace("\\", "/")
            low = rel.lower()
            if "/" not in low and low in LOOSE_TOP:
                continue
            if any(low.startswith(p) for p in SKIP_PREFIXES):
                continue
            entries.append((rel, full, os.path.getsize(full)))
    entries.sort(key=lambda e: e[0].lower())
    return entries


def build_vfs(entries, out_path):
    t0 = time.monotonic()
    # 1. Compute TOC size and exact aligned data offsets upfront.
    toc_bytes = sum(24 + len(rel.encode("utf-8")) for rel, _, _ in entries)
    data_offset = align_up(HEADER_SIZE + toc_bytes, DATA_ALIGN)

    laid_out = []
    cur = data_offset
    for rel, full, size in entries:
        laid_out.append((rel, full, cur, size))
        cur = align_up(cur + size, ENTRY_ALIGN)
    total_size = cur
    if total_size >= (1 << 32) - 1:
        sys.exit(f"pack_game_vfs: total size {total_size:,} bytes exceeds FAT32 4 GiB limit!")

    # 2. Build header + TOC buffer.
    header = struct.pack("<8sIIIIQ", MAGIC, VERSION, len(laid_out), toc_bytes, 0, data_offset)
    toc = bytearray()
    for rel, _full, off, size in laid_out:
        pb = rel.encode("utf-8")
        toc += struct.pack("<HHIQQ", len(pb), 0, 0, off, size)
        toc += pb
    assert len(toc) == toc_bytes

    # 3. Stream sequentially to output file.
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    zero_pad = b"\x00" * DATA_ALIGN
    buf_size = 4 * 1024 * 1024
    with open(out_path, "wb") as out:
        out.write(header)
        out.write(toc)
        head_pad = data_offset - (HEADER_SIZE + toc_bytes)
        if head_pad:
            out.write(zero_pad[:head_pad])
        for i, (_rel, full, off, size) in enumerate(laid_out):
            with open(full, "rb") as src:
                rem = size
                while rem > 0:
                    chunk = src.read(min(buf_size, rem))
                    if not chunk:
                        raise IOError(f"Unexpected EOF reading {full}")
                    out.write(chunk)
                    rem -= len(chunk)
            pad = (ENTRY_ALIGN - (size % ENTRY_ALIGN)) % ENTRY_ALIGN
            if pad:
                out.write(zero_pad[:pad])
            if (i + 1) % 2000 == 0:
                print(f"  packed {i + 1}/{len(laid_out)} files...")

    dt = time.monotonic() - t0
    print(
        f"pack_game_vfs: wrote {out_path} ({len(laid_out)} files, TOC {toc_bytes // 1024} KB, "
        f"{total_size / (1024 * 1024):.1f} MB) in {dt:.1f} s"
    )


def main():
    ap = argparse.ArgumentParser(description="Pack game_root files into a single RXVFS001 container.")
    ap.add_argument("--game", required=True, help="Extracted disc folder (containing finalizedXBox360/)")
    ap.add_argument("--out", required=True, help="Output game_root.vfs file path")
    args = ap.parse_args()
    entries = collect_files(os.path.abspath(args.game))
    if not entries:
        sys.exit(f"pack_game_vfs: no game files found under {args.game}")
    build_vfs(entries, args.out)


if __name__ == "__main__":
    main()
