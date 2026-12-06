// Immutable resource leases: release removes registry visibility, not a reader's lifetime.
#pragma once
#include "ultra/file_service.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
namespace ultra {
enum class ResourceKind : uint8_t { kBinary = 0, kText = 1, kImage = 2, kFont = 3, kOther = 255 };
struct Resource {
  uint64_t id = 0;
  std::string path;
  ResourceKind kind = ResourceKind::kBinary;
  std::vector<uint8_t> bytes;
  std::string content_hash;
};
struct ResourceLoadResult {
  bool ok = false;
  std::string error;
  uint64_t id = 0;
};
struct ResourceStats {
  uint64_t live_count = 0, peak_bytes = 0, live_bytes = 0, total_loads = 0, total_rejections = 0;
  // live_bytes includes outstanding reader leases even after Release/Close.
};
class ResourceManager {
 public:
  explicit ResourceManager(uint64_t budget_bytes = 64ull * 1024 * 1024,
                           std::shared_ptr<FileService> files = {});
  ~ResourceManager();
  ResourceLoadResult LoadFile(const std::string& relative,
                              ResourceKind kind = ResourceKind::kBinary);
  ResourceLoadResult Register(const std::string& name, std::vector<uint8_t> bytes,
                              ResourceKind kind = ResourceKind::kBinary);
  std::shared_ptr<const Resource> Get(
      uint64_t id) const;  // ABI v1 source migration: keep the lease, not .get()
  uint64_t Bytes(uint64_t id) const;
  bool Release(uint64_t id);
  void ReleaseAll();
  void Close();  // permanent admission barrier
  ResourceStats Stats() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace ultra
