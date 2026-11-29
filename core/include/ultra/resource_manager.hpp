// Ultra Framework — resource registry with size budgets and memory-ledger accounting.
// Owns loaded bytes; releases them deterministically; reports everything it holds.
#pragma once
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
  std::vector<uint8_t> bytes;   // owned
  std::string content_hash;     // sha-256 hex if computed, else empty
};

struct ResourceLoadResult {
  bool ok = false;
  std::string error;            // empty on success
  uint64_t id = 0;              // id of the registered resource (valid when ok)
};

struct ResourceStats {
  uint64_t live_count = 0;
  uint64_t peak_bytes = 0;
  uint64_t live_bytes = 0;
  uint64_t total_loads = 0;
  uint64_t total_rejections = 0;  // budget-exceeded
};

class ResourceManager {
 public:
  explicit ResourceManager(uint64_t budget_bytes = 64ull * 1024 * 1024);
  ~ResourceManager();

  ResourceLoadResult LoadFile(const std::string& path, ResourceKind kind = ResourceKind::kBinary);
  ResourceLoadResult Register(const std::string& name,
                              std::vector<uint8_t> bytes,
                              ResourceKind kind = ResourceKind::kBinary);
  const Resource* Get(uint64_t id) const;    // nullptr if released/unknown
  uint64_t Bytes(uint64_t id) const;
  bool Release(uint64_t id);                 // returns false if unknown
  void ReleaseAll();
  ResourceStats Stats() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ultra
