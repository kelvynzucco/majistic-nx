#!/usr/bin/env python3
"""majistic-nx: clean-room Xenos shader container extractor for Majin and the Forsaken Kingdom (PAL 0.0.0.3).

Extracts every full D3D9/Xenos shader container (header + constant table + microcode,
magic 0x102A11xx) into <out>/{vs,ps}_<xxh3_64>.bin, ready for tools/switch_shaders.ps1
and XenosRecomp:
  1. Decrypted executable image (--image out/renut_image.bin): 68 embedded containers.
  2. Game packages (--game <game-data>): HexaEngineXbox.knl and .pak archives under
     finalizedXBox360/ (and direct paths if pointed directly at finalizedXBox360/).
     By default scans the 4 known shader archives (HexaEngineXbox.knl, start.pak,
     eff.pak, static.pak); pass --scan-all to walk every .knl/.pak file in the game tree.
  3. Optional runtime capture folders (--dumps app/out/pc/shader_capture ...): copies
     runtime D3DXCompileShader outputs (Scaleform GFx UI + WMV/XMV shaders compiled from
     embedded HLSL strings in default.xex).

Usage:
  python tools/majin_shader_files.py --image out/renut_image.bin --game "<game-data>" \\
      --dumps app/out/pc/shader_capture --out out/renut_shader_dump [--scan-all]
"""
import argparse
import os
import re
import struct
import sys
import zlib

import xxhash

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import renut_shader_dump as rsd  # noqa: E402

PAK_MAGICS = (b"\x00kap", b"\x00lnk")
KNOWN_REL_PATHS = (
    os.path.join("system", "HexaEngineXbox.knl"),
    os.path.join("KB", "package", "start.pak"),
    os.path.join("KB", "package", "eff.pak"),
    os.path.join("KB", "package", "static.pak"),
)


def extract_containers(data, aligned=False):
    """Find and hash every valid Xenos shader container in a byte buffer."""
    found = {}
    for h in rsd.find_shader_headers(data, aligned=aligned):
        virt, phys = struct.unpack_from(">II", data, h + 4)
        blob = data[h:h + virt + phys]
        if len(blob) != virt + phys:
            continue
        kind = "vs" if struct.unpack_from(">I", data, h)[0] & 1 else "ps"
        name = f"{kind}_{xxhash.xxh3_64_hexdigest(blob)}.bin"
        found[name] = blob
    return found


def decompress_entry(chunk):
    """Decompress a Majin .pak/.knl entry (u32 nblocks, then per-block u32 blk_sz, u32 z_sz, zlib)."""
    if len(chunk) < 8:
        return None
    nblocks = struct.unpack_from(">I", chunk, 0)[0]
    if nblocks == 0:
        # Uncompressed framed payload (e.g. Scaleform CFX or nested .pak): u32 0, u32 payload_len, data.
        plen = struct.unpack_from(">I", chunk, 4)[0]
        return chunk[8:8 + plen] if 8 + plen <= len(chunk) else chunk[8:]
    if nblocks > 1024:
        return None
    off = 4
    parts = []
    for _ in range(nblocks):
        if off + 8 > len(chunk):
            return None
        blk_sz, z_sz = struct.unpack_from(">II", chunk, off)
        if off + 8 + z_sz > len(chunk):
            return None
        parts.append(zlib.decompress(chunk[off + 8:off + 8 + z_sz]))
        off += 4 + blk_sz
    return b"".join(parts)


def scan_archive_bytes(data):
    """Parse a big-endian .pak/.knl buffer and extract all Xenos shader containers inside."""
    if len(data) < 0x90 or data[:4] not in PAK_MAGICS:
        return {}
    tbl_sz, count = struct.unpack_from(">II", data, 0x80)
    if count == 0 or tbl_sz != count * 0x120 or 0x88 + tbl_sz > len(data):
        return {}
    pos = 0x88 + tbl_sz
    shaders = {}
    for i in range(count):
        rec = 0x88 + i * 0x120
        comp_sz, _uncomp_sz, is_comp, _ = struct.unpack_from(">IIII", data, rec + 0x110)
        if pos + comp_sz > len(data):
            break
        chunk = data[pos:pos + comp_sz]
        pos += comp_sz
        if is_comp:
            try:
                payload = decompress_entry(chunk)
            except zlib.error:
                continue
            if not payload:
                continue
        else:
            payload = chunk
        if payload[:4] in PAK_MAGICS:
            shaders.update(scan_archive_bytes(payload))
        elif b"\x10\x2a\x11" in payload or b"\x10\x2a\x10" in payload or b"\x10\x2a\x0e" in payload:
            shaders.update(extract_containers(payload, aligned=False))
    return shaders


def resolve_content_root(game_root):
    """Accept either the disc/game-data root or finalizedXBox360 directly."""
    sub = os.path.join(game_root, "finalizedXBox360")
    return sub if os.path.isdir(sub) else game_root


def collect_archive_paths(content_root, scan_all):
    if not scan_all:
        paths = []
        for rel in KNOWN_REL_PATHS:
            p = os.path.join(content_root, rel)
            if os.path.isfile(p):
                paths.append(p)
        return paths
    paths = []
    for root, _dirs, files in os.walk(content_root):
        for name in sorted(files):
            if os.path.splitext(name)[1].lower() in (".knl", ".pak"):
                paths.append(os.path.join(root, name))
    return paths


def write_new(out_dir, shaders):
    written = 0
    for name, blob in sorted(shaders.items()):
        path = os.path.join(out_dir, name)
        if not os.path.exists(path):
            with open(path, "wb") as f:
                f.write(blob)
            written += 1
    return written


def main():
    ap = argparse.ArgumentParser(description="Clean-room Xenos shader container extractor for Majin (PAL 0.0.0.3)")
    ap.add_argument("--image", required=True, help="Decrypted executable image (out/renut_image.bin)")
    ap.add_argument("--game", required=True, help="Majin game-data root (or finalizedXBox360 folder)")
    ap.add_argument("--dumps", nargs="*", default=[], help="Optional runtime shader_capture directories")
    ap.add_argument("--out", required=True, help="Output directory (out/renut_shader_dump)")
    ap.add_argument("--scan-all", action="store_true", help="Scan every .knl/.pak file in the game tree")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    all_static = {}

    # 1. Executable image
    with open(args.image, "rb") as f:
        img_shaders = extract_containers(f.read(), aligned=True)
    all_static.update(img_shaders)
    print(f"majin_shader_files: image ({args.image}): {len(img_shaders)} containers")

    # 2. Game .knl/.pak archives
    content_root = resolve_content_root(args.game)
    archives = collect_archive_paths(content_root, args.scan_all)
    if not archives:
        sys.exit(f"majin_shader_files: no .knl/.pak archives found under {content_root}")
    for path in archives:
        with open(path, "rb") as f:
            found = scan_archive_bytes(f.read())
        if found:
            before = len(all_static)
            all_static.update(found)
            rel = os.path.relpath(path, content_root)
            print(f"majin_shader_files: {rel}: {len(found)} containers (+{len(all_static) - before} unique)")

    written_static = write_new(args.out, all_static)

    # 3. Runtime D3DXCompileShader captures (Scaleform GFx UI + WMV/XMV shaders)
    runtime_only = {}
    for folder in args.dumps:
        if not os.path.isdir(folder):
            continue
        for name in sorted(os.listdir(folder)):
            if re.fullmatch(r"(vs|ps)_[0-9a-f]{16}\.bin", name) and name not in all_static:
                with open(os.path.join(folder, name), "rb") as f:
                    runtime_only[name] = f.read()
    written_rt = write_new(args.out, runtime_only)

    total = len([n for n in os.listdir(args.out) if n.endswith(".bin")])
    vs_n = len([n for n in os.listdir(args.out) if n.startswith("vs_") and n.endswith(".bin")])
    ps_n = len([n for n in os.listdir(args.out) if n.startswith("ps_") and n.endswith(".bin")])
    print(
        f"majin_shader_files: done — {len(all_static)} static containers ({written_static} new), "
        f"{len(runtime_only)} runtime-compiled ({written_rt} new), "
        f"total {total} ({vs_n} VS, {ps_n} PS) in {args.out}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
