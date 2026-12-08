/**
 * @file        filesystem/devices/vfs_pack_device.cpp
 * @brief       Read-only single-file VFS container device (RXVFS001) using pooled FileHandles (no mmap).
 */

#include <rex/filesystem/devices/vfs_pack_device.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

#include <rex/filesystem/devices/host_path_file.h>
#include <rex/filesystem/file.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/string.h>

namespace rex::filesystem {

namespace {

constexpr char kPackMagic[8] = {'R', 'X', 'V', 'F', 'S', '0', '0', '1'};
constexpr uint32_t kPackVersion = 1;
constexpr size_t kHeaderBytes = 32;
// 1970-01-01 in Windows FILETIME (100 ns ticks since 1601-01-01)
constexpr uint64_t kEpochFileTime = 116444736000000000ULL;

inline uint16_t ReadLE16(const uint8_t* p) {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

inline uint32_t ReadLE32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

inline uint64_t ReadLE64(const uint8_t* p) {
  return uint64_t(ReadLE32(p)) | (uint64_t(ReadLE32(p + 4)) << 32);
}

class VfsPackFile final : public File {
 public:
  VfsPackFile(uint32_t file_access, VfsPackEntry* entry, VfsPackDevice* device,
              uint64_t pack_offset, uint64_t file_size, std::filesystem::path loose_host_path,
              uint32_t cache_id);
  ~VfsPackFile() override = default;

  void Destroy() override { delete this; }

  X_STATUS ReadSync(std::span<uint8_t> buffer, size_t byte_offset, size_t* out_bytes_read) override;
  X_STATUS WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                     size_t* out_bytes_written) override {
    (void)buffer;
    (void)byte_offset;
    if (out_bytes_written) *out_bytes_written = 0;
    return X_STATUS_ACCESS_DENIED;
  }
  X_STATUS SetLength(size_t length) override {
    (void)length;
    return X_STATUS_ACCESS_DENIED;
  }

 private:
  bool ReadRaw(size_t byte_offset, void* dst, size_t len, size_t* out_read);

  VfsPackDevice* device_ = nullptr;
  uint64_t pack_offset_ = 0;
  uint64_t file_size_ = 0;
  std::filesystem::path loose_host_path_;
  std::unique_ptr<FileHandle> loose_handle_;
  uint32_t cache_id_ = 0;

  // Lightweight 64 KB read-ahead window for small sequential header/index reads.
  static constexpr size_t kWindowBytes = 64 * 1024;
  std::vector<uint8_t> window_;
  size_t window_start_ = 0;
  size_t window_len_ = 0;
};

}  // namespace

class VfsPackEntry final : public Entry {
 public:
  VfsPackEntry(VfsPackDevice* device, Entry* parent, const std::string_view path,
               bool is_dir, uint64_t pack_offset, uint64_t file_size,
               std::filesystem::path loose_host_path = {})
      : Entry(device, parent, path),
        pack_device_(device),
        pack_offset_(pack_offset),
        loose_host_path_(std::move(loose_host_path)) {
    attributes_ = is_dir ? (kFileAttributeDirectory | kFileAttributeReadOnly)
                         : (kFileAttributeNormal | kFileAttributeReadOnly);
    size_ = static_cast<size_t>(file_size);
    allocation_size_ = is_dir ? 0 : rex::round_up(size_, size_t(2048));
    create_timestamp_ = kEpochFileTime;
    access_timestamp_ = kEpochFileTime;
    write_timestamp_ = kEpochFileTime;
  }

  ~VfsPackEntry() override = default;

  VfsPackEntry* AddChild(std::unique_ptr<VfsPackEntry> child) {
    VfsPackEntry* raw = child.get();
    children_.push_back(std::move(child));
    return raw;
  }

  X_STATUS Open(uint32_t desired_access, File** out_file) override {
    if (desired_access &
        (FileAccess::kFileWriteData | FileAccess::kFileAppendData | FileAccess::kGenericWrite)) {
      return X_STATUS_ACCESS_DENIED;
    }
    if (attributes_ & kFileAttributeDirectory) {
      *out_file = new VfsPackFile(desired_access, this, pack_device_, 0, 0, {}, 0);
      return X_STATUS_SUCCESS;
    }
    const uint32_t cache_id = SharedRangeCacheId(path_);
    *out_file = new VfsPackFile(desired_access, this, pack_device_, pack_offset_,
                                uint64_t(size_), loose_host_path_, cache_id);
    return X_STATUS_SUCCESS;
  }

 private:
  VfsPackDevice* pack_device_ = nullptr;
  uint64_t pack_offset_ = 0;
  std::filesystem::path loose_host_path_;
};

VfsPackFile::VfsPackFile(uint32_t file_access, VfsPackEntry* entry, VfsPackDevice* device,
                         uint64_t pack_offset, uint64_t file_size,
                         std::filesystem::path loose_host_path, uint32_t cache_id)
    : File(file_access, entry),
      device_(device),
      pack_offset_(pack_offset),
      file_size_(file_size),
      loose_host_path_(std::move(loose_host_path)),
      cache_id_(cache_id) {}

bool VfsPackFile::ReadRaw(size_t byte_offset, void* dst, size_t len, size_t* out_read) {
  if (!loose_host_path_.empty()) {
    if (!loose_handle_) {
      loose_handle_ = FileHandle::OpenExisting(loose_host_path_, FileAccess::kFileReadData);
      if (!loose_handle_) {
        if (out_read) *out_read = 0;
        return false;
      }
    }
    return loose_handle_->Read(byte_offset, dst, len, out_read);
  }
  return device_->ReadPackBytes(pack_offset_ + byte_offset, dst, len, out_read);
}

X_STATUS VfsPackFile::ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                               size_t* out_bytes_read) {
  if (out_bytes_read) {
    *out_bytes_read = 0;
  }
  if (entry_->attributes() & kFileAttributeDirectory) {
    return X_STATUS_INVALID_HANDLE;
  }
  if (byte_offset >= file_size_) {
    return X_STATUS_END_OF_FILE;
  }
  const size_t avail = static_cast<size_t>(file_size_ - byte_offset);
  const size_t request = std::min(buffer.size(), avail);
  if (request == 0) {
    return X_STATUS_SUCCESS;
  }

  // 1. Exact-range shared RAM cache (matches HostPathFile's masseffect_io_ranges_mb / min_kb).
  const bool eligible_range = cache_id_ != 0 && SharedRangeCacheEligible(request);
  if (eligible_range) {
    if (SharedRangeCacheLookup(cache_id_, byte_offset, request, buffer.subspan(0, request),
                               out_bytes_read)) {
      return X_STATUS_SUCCESS;
    }
  }

  // 2. Small-read window (<= 16 KB) avoids repeated tiny SD trips on headers/indices.
  if (!eligible_range && request <= kWindowBytes / 4) {
    if (window_len_ > 0 && byte_offset >= window_start_ &&
        byte_offset + request <= window_start_ + window_len_) {
      std::memcpy(buffer.data(), window_.data() + (byte_offset - window_start_), request);
      if (out_bytes_read) *out_bytes_read = request;
      return X_STATUS_SUCCESS;
    }
    if (window_.size() < kWindowBytes) {
      window_.resize(kWindowBytes);
    }
    const size_t to_fill = std::min(kWindowBytes, avail);
    size_t filled = 0;
    if (ReadRaw(byte_offset, window_.data(), to_fill, &filled) && filled >= request) {
      window_start_ = byte_offset;
      window_len_ = filled;
      std::memcpy(buffer.data(), window_.data(), request);
      if (out_bytes_read) *out_bytes_read = request;
      return X_STATUS_SUCCESS;
    }
    window_len_ = 0;
  }

  // 3. Direct chunked read from the pooled pack handle.
  size_t got = 0;
  if (!ReadRaw(byte_offset, buffer.data(), request, &got)) {
    return X_STATUS_END_OF_FILE;
  }
  if (out_bytes_read) {
    *out_bytes_read = got;
  }
  if (eligible_range && got > 0) {
    SharedRangeCacheStore(cache_id_, byte_offset, request, buffer.data(), got);
  }
  return X_STATUS_SUCCESS;
}

VfsPackDevice::VfsPackDevice(const std::string_view mount_path,
                             const std::filesystem::path& host_root,
                             const std::filesystem::path& pack_path)
    : Device(mount_path),
      name_("RXVFS"),
      host_root_(host_root),
      pack_path_(pack_path) {}

VfsPackDevice::~VfsPackDevice() = default;

VfsPackEntry* VfsPackDevice::EnsureDirectory(VfsPackEntry* root, const std::string_view dir_path) {
  VfsPackEntry* cur = root;
  size_t pos = 0;
  while (pos < dir_path.size()) {
    size_t slash = dir_path.find('/', pos);
    if (slash == std::string_view::npos) {
      slash = dir_path.size();
    }
    const std::string_view part = dir_path.substr(pos, slash - pos);
    pos = slash + 1;
    if (part.empty()) {
      continue;
    }
    Entry* existing = cur->GetChild(part);
    if (existing) {
      cur = static_cast<VfsPackEntry*>(existing);
    } else {
      const std::string child_path =
          cur->path().empty() ? std::string(part) : (cur->path() + "\\" + std::string(part));
      cur = cur->AddChild(std::make_unique<VfsPackEntry>(this, cur, child_path, true, 0, 0));
    }
  }
  return cur;
}

void VfsPackDevice::RegisterLooseHostFile(VfsPackEntry* root, const std::string& name,
                                          const std::filesystem::path& host_path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(host_path, ec)) {
    return;
  }
  if (root->GetChild(name) != nullptr) {
    return;
  }
  const uint64_t fsize = std::filesystem::file_size(host_path, ec);
  if (ec) {
    return;
  }
  root->AddChild(std::make_unique<VfsPackEntry>(this, root, name, false, 0, fsize, host_path));
}

bool VfsPackDevice::Initialize() {
  const auto t0 = std::chrono::steady_clock::now();
  std::error_code ec;
  if (!std::filesystem::is_regular_file(pack_path_, ec)) {
    REXFS_ERROR("VfsPackDevice: pack file not found: {}", pack_path_.string());
    return false;
  }
  pack_file_size_ = std::filesystem::file_size(pack_path_, ec);
  if (ec || pack_file_size_ < kHeaderBytes) {
    REXFS_ERROR("VfsPackDevice: pack file too small: {}", pack_path_.string());
    return false;
  }

  active_handles_ = 0;
  for (size_t i = 0; i < kHandlePoolSize; ++i) {
    auto h = FileHandle::OpenExisting(pack_path_, FileAccess::kFileReadData);
    if (!h) {
      break;
    }
    handle_pool_[active_handles_++].handle = std::move(h);
  }
  if (active_handles_ == 0) {
    REXFS_ERROR("VfsPackDevice: could not open pack file: {}", pack_path_.string());
    return false;
  }

  uint8_t header[kHeaderBytes];
  size_t got = 0;
  if (!ReadPackBytes(0, header, kHeaderBytes, &got) || got != kHeaderBytes) {
    REXFS_ERROR("VfsPackDevice: failed to read header from {}", pack_path_.string());
    return false;
  }
  if (std::memcmp(header, kPackMagic, sizeof(kPackMagic)) != 0) {
    REXFS_ERROR("VfsPackDevice: bad magic in {}", pack_path_.string());
    return false;
  }
  const uint32_t version = ReadLE32(header + 8);
  const uint32_t count = ReadLE32(header + 12);
  const uint32_t toc_bytes = ReadLE32(header + 16);
  const uint64_t data_offset = ReadLE64(header + 24);
  if (version != kPackVersion || count == 0 || kHeaderBytes + toc_bytes > data_offset ||
      data_offset > pack_file_size_) {
    REXFS_ERROR("VfsPackDevice: invalid header (ver={}, count={}, toc={}, data_off={}, file_sz={})",
                version, count, toc_bytes, data_offset, pack_file_size_);
    return false;
  }

  std::vector<uint8_t> toc(toc_bytes);
  if (!ReadPackBytes(kHeaderBytes, toc.data(), toc_bytes, &got) || got != toc_bytes) {
    REXFS_ERROR("VfsPackDevice: failed to read TOC ({} bytes)", toc_bytes);
    return false;
  }

  auto root = std::make_unique<VfsPackEntry>(this, nullptr, "", true, 0, 0);
  VfsPackEntry* root_raw = root.get();

  // Cache last parent directory to accelerate building the tree (entries are sorted by path).
  std::string last_dir_key;
  VfsPackEntry* last_dir_entry = root_raw;

  size_t off = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (off + 24 > toc_bytes) {
      REXFS_ERROR("VfsPackDevice: truncated TOC at entry {}/{}", i, count);
      return false;
    }
    const uint16_t path_len = ReadLE16(toc.data() + off);
    const uint64_t entry_offset = ReadLE64(toc.data() + off + 8);
    const uint64_t entry_size = ReadLE64(toc.data() + off + 16);
    off += 24;
    if (path_len == 0 || off + path_len > toc_bytes ||
        entry_offset < data_offset || entry_offset + entry_size > pack_file_size_) {
      REXFS_ERROR("VfsPackDevice: corrupt TOC entry {}/{}", i, count);
      return false;
    }
    const std::string_view rel(reinterpret_cast<const char*>(toc.data() + off), path_len);
    off += path_len;

    const size_t slash = rel.rfind('/');
    VfsPackEntry* parent = root_raw;
    std::string_view fname = rel;
    if (slash != std::string_view::npos) {
      const std::string_view dir_sv = rel.substr(0, slash);
      fname = rel.substr(slash + 1);
      if (dir_sv == last_dir_key) {
        parent = last_dir_entry;
      } else {
        parent = EnsureDirectory(root_raw, dir_sv);
        last_dir_key.assign(dir_sv);
        last_dir_entry = parent;
      }
    }
    const std::string full_guest_path =
        parent->path().empty() ? std::string(fname) : (parent->path() + "\\" + std::string(fname));
    parent->AddChild(std::make_unique<VfsPackEntry>(this, parent, full_guest_path, false,
                                                    entry_offset, entry_size));
  }

  // Expose loose default.xex / default.xexp sitting beside game_root.vfs if not already packed.
  RegisterLooseHostFile(root_raw, "default.xex", host_root_ / "default.xex");
  RegisterLooseHostFile(root_raw, "default.xexp", host_root_ / "default.xexp");

  file_count_ = count;
  root_entry_ = std::move(root);

  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
          .count();
  REXLOG_INFO("[vfs] VfsPackDevice mounted {} ({} files, {:.1f} MB, {} handles, TOC {} KB in {} ms)",
              pack_path_.string(), file_count_, double(pack_file_size_) / (1024.0 * 1024.0),
              active_handles_, toc_bytes / 1024, ms);
  return true;
}

bool VfsPackDevice::ReadPackBytes(uint64_t pack_offset, void* out_buf, size_t length,
                                  size_t* out_read) {
  if (out_read) *out_read = 0;
  if (active_handles_ == 0 || pack_offset >= pack_file_size_) {
    return false;
  }
  const size_t clamped =
      static_cast<size_t>(std::min<uint64_t>(length, pack_file_size_ - pack_offset));
  if (clamped == 0) {
    return true;
  }

  // Acquire a free handle slot without blocking other concurrent readers.
  const uint32_t start = next_slot_.fetch_add(1, std::memory_order_relaxed) % uint32_t(active_handles_);
  size_t chosen = start;
  std::unique_lock<std::mutex> lock;
  for (size_t attempt = 0; attempt < active_handles_; ++attempt) {
    const size_t idx = (start + attempt) % active_handles_;
    std::unique_lock<std::mutex> try_l(handle_pool_[idx].mutex, std::try_to_lock);
    if (try_l.owns_lock()) {
      chosen = idx;
      lock = std::move(try_l);
      break;
    }
  }
  if (!lock.owns_lock()) {
    lock = std::unique_lock<std::mutex>(handle_pool_[chosen].mutex);
  }

  FileHandle* fh = handle_pool_[chosen].handle.get();
  const size_t chunk_cap = SharedIoChunkBytes();
  uint8_t* dst = static_cast<uint8_t*>(out_buf);
  size_t total = 0;
  while (total < clamped) {
    const size_t want = chunk_cap > 0 ? std::min(chunk_cap, clamped - total) : (clamped - total);
    size_t piece = 0;
    if (!fh->Read(pack_offset + total, dst + total, want, &piece)) {
      if (total == 0) return false;
      break;
    }
    if (piece == 0) {
      break;
    }
    total += piece;
  }
  if (out_read) *out_read = total;
  return total > 0;
}

void VfsPackDevice::Dump(string::StringBuffer* string_buffer) {
  auto global_lock = global_critical_region_.Acquire();
  string_buffer->AppendFormat("{}: {} files, {} bytes ({})\n", mount_path(), file_count_,
                              pack_file_size_, pack_path_.string());
}

Entry* VfsPackDevice::ResolvePath(const std::string_view path) {
  if (!root_entry_) {
    return nullptr;
  }
  return root_entry_->ResolvePath(path);
}

}  // namespace rex::filesystem
