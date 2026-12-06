#include "ultra/resource_manager.hpp"
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <limits>
namespace ultra {
namespace {
std::atomic<uint64_t> next_resource{1};
struct Budget {
  std::atomic<uint64_t> retained{0};
};
struct LeasedResource : Resource {
  std::shared_ptr<Budget> budget;
  LeasedResource(uint64_t id, std::string path, ResourceKind kind, std::vector<uint8_t> bytes,
                 std::shared_ptr<Budget> b)
      : Resource{id, std::move(path), kind, std::move(bytes), {}}, budget(std::move(b)) {
    budget->retained.fetch_add(this->bytes.size());
  }
  ~LeasedResource() { budget->retained.fetch_sub(bytes.size()); }
};
bool ValidKind(ResourceKind k) {
  return k == ResourceKind::kBinary || k == ResourceKind::kText || k == ResourceKind::kImage ||
         k == ResourceKind::kFont || k == ResourceKind::kOther;
}
}  // namespace
struct ResourceManager::Impl {
  mutable std::mutex mu;
  std::unordered_map<uint64_t, std::shared_ptr<const Resource>> resources;
  std::shared_ptr<Budget> accounting = std::make_shared<Budget>();
  std::shared_ptr<FileService> files;
  uint64_t budget, peak = 0, loads = 0, rejections = 0;
  bool closed = false;
  bool Fits(uint64_t size) const {
    auto live = accounting->retained.load();
    return size <= UINT64_MAX - live && (!budget || (live <= budget && size <= budget - live));
  }
  ResourceLoadResult Reject(const char* reason) {
    ++rejections;
    return {false, reason, 0};
  }
  ResourceLoadResult Insert(const std::string& name, std::vector<uint8_t> bytes,
                            ResourceKind kind) {
    if (closed) return Reject("resource manager closed");
    if (name.empty() || name.size() > 4096 || name.find('\0') != std::string::npos ||
        !ValidKind(kind))
      return Reject("invalid resource identifier/kind");
    if (!Fits(bytes.size())) return Reject("resource budget exceeded (includes reader leases)");
    try {
      auto id = next_resource.fetch_add(1);
      if (!id) return Reject("resource id exhausted");
      auto resource =
          std::make_shared<LeasedResource>(id, name, kind, std::move(bytes), accounting);
      resources.emplace(id, std::move(resource));
      ++loads;
      peak = std::max(peak, accounting->retained.load());
      return {true, {}, id};
    } catch (const std::bad_alloc&) {
      return Reject("allocation failed");
    }
  }
};
ResourceManager::ResourceManager(uint64_t budget, std::shared_ptr<FileService> files)
    : impl_(std::make_unique<Impl>()) {
  impl_->budget = budget;
  impl_->files = std::move(files);
}
ResourceManager::~ResourceManager() { Close(); }
ResourceLoadResult ResourceManager::LoadFile(const std::string& path, ResourceKind kind) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  if (impl_->closed) return impl_->Reject("resource manager closed");
  if (!impl_->files) return impl_->Reject("no authorized file service");
  if (!ValidKind(kind)) return impl_->Reject("invalid resource kind");
  uint64_t live = impl_->accounting->retained.load();
  uint64_t remaining =
      impl_->budget ? (live > impl_->budget ? 0 : impl_->budget - live) : 256ull * 1024 * 1024;
  // A single untrusted file is always bounded, even for an unlimited registry.
  remaining = std::min<uint64_t>(remaining, 256ull * 1024 * 1024);
  std::vector<uint8_t> bytes;
  std::string error;
  if (!impl_->files->Read(path, remaining, &bytes, &error)) {
    ++impl_->rejections;
    return {false, error, 0};
  }
  return impl_->Insert(path, std::move(bytes), kind);
}
ResourceLoadResult ResourceManager::Register(const std::string& name, std::vector<uint8_t> bytes,
                                             ResourceKind kind) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->Insert(name, std::move(bytes), kind);
}
std::shared_ptr<const Resource> ResourceManager::Get(uint64_t id) const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto it = impl_->resources.find(id);
  return it == impl_->resources.end() ? nullptr : it->second;
}
uint64_t ResourceManager::Bytes(uint64_t id) const {
  auto lease = Get(id);
  return lease ? lease->bytes.size() : 0;
}
bool ResourceManager::Release(uint64_t id) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->resources.erase(id) != 0;
}
void ResourceManager::ReleaseAll() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->resources.clear();
}
void ResourceManager::Close() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->closed = true;
  impl_->resources.clear();
}
ResourceStats ResourceManager::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return {impl_->resources.size(), impl_->peak, impl_->accounting->retained.load(), impl_->loads,
          impl_->rejections};
}
}  // namespace ultra
