#include "ultra/memory.hpp"
#include "ultra/log.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sys/resource.h>

namespace ultra {

MemoryLedger& MemoryLedger::Instance() {
  static MemoryLedger ledger;
  return ledger;
}

MemoryLedger::~MemoryLedger() {
  // Application reports logical leaks before destruction. Reclaim its owned bytes;
  // clients must keep the ledger alive (JS engines use a shared ledger handle).
  for (const auto& entry : allocations_) std::free(entry.first);
}

void* MemoryLedger::TrackAlloc(size_t size, const char* tag) {
  if (size == 0) size = 1;
  std::lock_guard<std::mutex> lock(mu_);
  const uint64_t budget = budget_.load();
  const uint64_t cur = allocated_bytes_.load();
  if (size > UINT64_MAX - cur || (budget && (cur > budget || size > budget - cur))) return nullptr;
  void* p = std::malloc(size);
  if (!p) return nullptr;
  try {
    allocations_.emplace(p, Entry{size, tag ? tag : "?"});
  } catch (...) {
    std::free(p);
    return nullptr;
  }
  const uint64_t now = cur + size;
  allocated_bytes_.store(now);
  if (now > peak_bytes_.load()) peak_bytes_.store(now);
  alloc_count_.fetch_add(1);
  return p;
}

void MemoryLedger::TrackFree(void* ptr, size_t) {
  if (!ptr) return;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = allocations_.find(ptr);
    if (it == allocations_.end()) return;  // never free an unowned pointer
    allocated_bytes_.fetch_sub(it->second.size);
    allocations_.erase(it);
    free_count_.fetch_add(1);
  }
  std::free(ptr);
}
void* MemoryLedger::RecordMove(void* old_ptr, void* new_ptr) {
  if (!new_ptr) return nullptr;
  std::lock_guard<std::mutex> lock(mu_);
  if (old_ptr == new_ptr) return allocations_.count(old_ptr) ? new_ptr : nullptr;
  if (allocations_.count(new_ptr)) return nullptr;
  auto node = allocations_.extract(old_ptr);
  if (node.empty()) return nullptr;
  node.key() = new_ptr;
  allocations_.insert(std::move(node));
  return new_ptr;
}

MemoryStats MemoryLedger::Snapshot() const {
  std::lock_guard<std::mutex> lock(mu_);
  MemoryStats s;
  s.allocated_bytes = allocated_bytes_.load(std::memory_order_relaxed);
  s.peak_bytes = peak_bytes_.load(std::memory_order_relaxed);
  s.alloc_count = alloc_count_.load(std::memory_order_relaxed);
  s.free_count = free_count_.load(std::memory_order_relaxed);
  s.budget_bytes = budget_.load(std::memory_order_relaxed);
  s.rss_bytes = ProcessRssBytes();
  return s;
}

size_t MemoryLedger::TrackedUsableSize(const void* ptr) const {
  if (!ptr) return 0;
  std::lock_guard<std::mutex> lock(mu_);
  auto it = allocations_.find(const_cast<void*>(ptr));
  return it == allocations_.end() ? 0 : it->second.size;
}

uint64_t MemoryLedger::LiveAllocations() const {
  std::lock_guard<std::mutex> lock(mu_);
  return allocations_.size();
}

void MemoryLedger::ReportLeaksToLog() const {
  std::lock_guard<std::mutex> lock(mu_);
  ULTRA_LOG_ERROR("mem", "LEAK AUDIT: %zu allocation(s) still live (%llu bytes)",
                  allocations_.size(),
                  (unsigned long long)allocated_bytes_.load(std::memory_order_relaxed));
  size_t shown = 0;
  for (const auto& [ptr, entry] : allocations_) {
    if (shown++ >= 8) {
      ULTRA_LOG_ERROR("mem", "  ... and %zu more", allocations_.size() - 8);
      break;
    }
    ULTRA_LOG_ERROR("mem", "  leak %p  size=%zu  tag=%s", ptr, entry.size, entry.tag.c_str());
  }
}

uint64_t ProcessRssBytes() {
#if defined(__linux__)
  std::ifstream f("/proc/self/status");
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("VmRSS:", 0) == 0) {
      const double kb = std::atof(line.c_str() + 6);
      return static_cast<uint64_t>(kb * 1024.0);
    }
  }
#endif
  struct rusage ru{};
  if (getrusage(RUSAGE_SELF, &ru) == 0) return static_cast<uint64_t>(ru.ru_maxrss) * 1024ull;
  return 0;
}

}  // namespace ultra
