// majistic-nx: streaming RXVFS001 single-file read-only VFS container (game_root.vfs).
// Matches sdk/src/filesystem/devices/vfs_pack_device.cpp and tools/pack_game_vfs.py byte-for-byte.
//
// Binary layout (little-endian):
//   Header (32 B):
//     0..7:   "RXVFS001"
//     8..11:  u32 version = 1
//     12..15: u32 file_count
//     16..19: u32 toc_bytes
//     20..23: u32 reserved = 0
//     24..31: u64 data_offset = alignUp(32 + toc_bytes, 4096)
//   TOC (toc_bytes at offset 32, sorted case-insensitively by forward-slash relative path):
//     per entry: u16 path_len, u16 flags (0), u32 reserved (0), u64 data_offset, u64 file_size, utf8 path[path_len]
//   Data (starting at data_offset):
//     each entry's raw bytes padded with zeros to a 512-byte boundary.
//
// Packing 11,309 loose files into one contiguous < 4 GiB container reduces USB/SD transfer time from
// ~20 minutes to ~1 minute and eliminates FAT32 per-file open() latency without buffering the container in RAM.

const MAGIC = 'RXVFS001';
const VERSION = 1;
const HEADER_SIZE = 32;
const DATA_ALIGN = 4096;
const ENTRY_ALIGN = 512;
const LOOSE_TOP = new Set(['default.xex', 'default.xexp', 'game_root.vfs']);

const alignUp = (val, align) => {
  const rem = val % align;
  return rem === 0 ? val : val + (align - rem);
};

export function isLooseTop(path) {
  const norm = path.replace(/\\/g, '/').toLowerCase();
  return !norm.includes('/') && LOOSE_TOP.has(norm);
}

export function planVfsPack(files) {
  const encoder = new TextEncoder();
  const entries = files.map((file) => {
    const rel = file.path.replace(/\\/g, '/');
    return { file, rel, low: rel.toLowerCase(), pathBytes: encoder.encode(rel), size: file.size, offset: 0 };
  });
  entries.sort((a, b) => (a.low < b.low ? -1 : a.low > b.low ? 1 : 0));

  let tocBytes = 0;
  for (const e of entries) {
    if (e.pathBytes.length > 0xffff) throw new Error(`vfs_pack: path too long: ${e.rel}`);
    tocBytes += 24 + e.pathBytes.length;
  }
  const dataOffset = alignUp(HEADER_SIZE + tocBytes, DATA_ALIGN);

  let cur = dataOffset;
  for (const e of entries) {
    e.offset = cur;
    cur = alignUp(cur + e.size, ENTRY_ALIGN);
  }
  const totalSize = cur;
  if (totalSize >= 0xffffffff) {
    throw new Error(`vfs_pack: total size ${totalSize} bytes exceeds 4 GiB FAT32/ZIP limit`);
  }

  const headerAndToc = new Uint8Array(dataOffset);
  const view = new DataView(headerAndToc.buffer);
  headerAndToc.set(encoder.encode(MAGIC), 0);
  view.setUint32(8, VERSION, true);
  view.setUint32(12, entries.length, true);
  view.setUint32(16, tocBytes, true);
  view.setUint32(20, 0, true);
  view.setBigUint64(24, BigInt(dataOffset), true);

  let at = HEADER_SIZE;
  for (const e of entries) {
    view.setUint16(at, e.pathBytes.length, true);
    view.setUint16(at + 2, 0, true);
    view.setUint32(at + 4, 0, true);
    view.setBigUint64(at + 8, BigInt(e.offset), true);
    view.setBigUint64(at + 16, BigInt(e.size), true);
    headerAndToc.set(e.pathBytes, at + 24);
    at += 24 + e.pathBytes.length;
  }

  return { entries, tocBytes, dataOffset, totalSize, headerAndToc };
}

export async function* streamVfsPack(plan, { chunkSize = 8 << 20, onRaw = null } = {}) {
  yield plan.headerAndToc;
  const zeroPad = new Uint8Array(ENTRY_ALIGN);
  for (const e of plan.entries) {
    for (let at = 0; at < e.size; at += chunkSize) {
      const len = Math.min(chunkSize, e.size - at);
      const buf = await e.file.read(at, len);
      if (buf.length !== len) {
        throw new Error(`vfs_pack: short read on ${e.rel} (${buf.length} != ${len})`);
      }
      if (onRaw) onRaw(buf.length);
      yield buf;
    }
    const pad = (ENTRY_ALIGN - (e.size % ENTRY_ALIGN)) % ENTRY_ALIGN;
    if (pad > 0) yield zeroPad.subarray(0, pad);
  }
}
