/**
 * @file        rex/filesystem/devices/vfs_pack_device.h
 * @brief       Read-only single-file VFS container device (RXVFS001) using pooled FileHandles (no mmap).
 *
 * Designed for Switch microSD / FAT32 deployments with thousands of small game assets:
 * packs all read-only game files into a single contiguous <4 GB container (`game_root.vfs`)
 * while keeping `default.xex` alongside it in `game_root/`.
 */
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#include <rex/filesystem.h>
#include <rex/filesystem/device.h>

namespace rex::filesystem {

class VfsPackEntry;

class VfsPackDevice : public Device {
 public:
  static constexpr size_t kHandlePoolSize = 4;

  VfsPackDevice(const std::string_view mount_path,
                const std::filesystem::path& host_root,
                const std::filesystem::path& pack_path);
  ~VfsPackDevice() override;

  bool Initialize() override;
  bool is_read_only() const override { return true; }

  void Dump(string::StringBuffer* string_buffer) override;
  Entry* ResolvePath(const std::string_view path) override;

  const std::string& name() const override { return name_; }
  uint32_t attributes() const override { return 0; }
  uint32_t component_name_max_length() const override { return 255; }

  uint32_t total_allocation_units() const override {
    return uint32_t((pack_file_size_ / bytes_per_sector()) / sectors_per_allocation_unit()) + 1;
  }
  uint32_t available_allocation_units() const override { return 0; }
  uint32_t sectors_per_allocation_unit() const override { return 1; }
  uint32_t bytes_per_sector() const override { return 2048; }

  // Thread-safe chunked read from the pooled pack handles at an absolute offset in game_root.vfs.
  bool ReadPackBytes(uint64_t pack_offset, void* out_buf, size_t length, size_t* out_read);

 private:
  struct HandleSlot {
    std::mutex mutex;
    std::unique_ptr<FileHandle> handle;
  };

  VfsPackEntry* EnsureDirectory(VfsPackEntry* root, const std::string_view dir_path);
  void RegisterLooseHostFile(VfsPackEntry* root, const std::string& name,
                             const std::filesystem::path& host_path);

  std::string name_;
  std::filesystem::path host_root_;
  std::filesystem::path pack_path_;
  uint64_t pack_file_size_ = 0;
  uint32_t file_count_ = 0;
  std::unique_ptr<Entry> root_entry_;

  std::array<HandleSlot, kHandlePoolSize> handle_pool_;
  size_t active_handles_ = 0;
  std::atomic<uint32_t> next_slot_{0};
};

}  // namespace rex::filesystem
