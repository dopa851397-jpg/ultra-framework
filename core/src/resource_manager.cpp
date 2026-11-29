#include "ultra/resource_manager.hpp"
#include "ultra/log.hpp"
#include "ultra/memory.hpp"
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <sys/stat.h>

namespace ultra {

struct ResourceManager::Impl {
  mutable std::mutex mu;
  std::unordered_map<uint64_t, Resource> resources;
  uint64_t next_id = 1;
  uint64_t budget = 64ull * 1024 * 1024;
  uint64_t peak_bytes = 0;
  uint64_t total_loads = 0, total_rejections = 0;

  uint64_t LiveBytesLocked() const {
    uint64_t b = 0;
    for (const auto& [_, r] : resources) b += r.bytes.size();
    return b;
  }
};

ResourceManager::ResourceManager(uint64_t budget_bytes) : impl_(std::make_unique<Impl>()) {
  impl_->budget = budget_bytes;
}
ResourceManager::~ResourceManager() = default;

ResourceLoadResult ResourceManager::LoadFile(const std::string& path, ResourceKind kind) {
  struct stat st{};
  if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
    return {false, "not a regular file or missing: " + path, 0};
  }
  const uint64_t size = st.st_size;
  std::ifstream f(path, std::ios::binary);
  if (!f) return {false, "open failed: " + path, 0};
  std::vector<uint8_t> bytes(size);
  if (size != 0) f.read(reinterpret_cast<char*>(bytes.data()), size);
  if (!f && size != 0) return {false, "read failed: " + path, 0};
  return Register(path, std::move(bytes), kind);
}

ResourceLoadResult ResourceManager::Register(const std::string& name,
                                             std::vector<uint8_t> bytes,
                                             ResourceKind kind) {
  const uint64_t size = bytes.size();
  std::lock_guard<std::mutex> lock(impl_->mu);
  const uint64_t live = impl_->LiveBytesLocked();
  if (impl_->budget != 0 && live + size > impl_->budget) {
    ++impl_->total_rejections;
    ULTRA_LOG_WARN("res", "register '%s' (%llu B) rejected — budget exceeded (live=%llu B, budget=%llu B)",
                   name.c_str(), (unsigned long long)size,
                   (unsigned long long)live, (unsigned long long)impl_->budget);
    return {false, "resource budget exceeded", 0};
  }
  ++impl_->total_loads;
  Resource r;
  r.id = impl_->next_id++;
  r.path = name;
  r.kind = kind;
  r.bytes = std::move(bytes);
  impl_->resources.emplace(r.id, std::move(r));
  const uint64_t now = live + size;
  if (now > impl_->peak_bytes) impl_->peak_bytes = now;
  return {true, {}, r.id};
}

const Resource* ResourceManager::Get(uint64_t id) const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto it = impl_->resources.find(id);
  return it == impl_->resources.end() ? nullptr : &it->second;
}

uint64_t ResourceManager::Bytes(uint64_t id) const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto it = impl_->resources.find(id);
  return it == impl_->resources.end() ? 0 : it->second.bytes.size();
}

bool ResourceManager::Release(uint64_t id) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->resources.erase(id) != 0;
}

void ResourceManager::ReleaseAll() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->resources.clear();
}

ResourceStats ResourceManager::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  ResourceStats s;
  s.live_count = impl_->resources.size();
  s.live_bytes = impl_->LiveBytesLocked();
  s.peak_bytes = impl_->peak_bytes;
  s.total_loads = impl_->total_loads;
  s.total_rejections = impl_->total_rejections;
  return s;
}

}  // namespace ultra
