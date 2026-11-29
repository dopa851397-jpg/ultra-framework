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

void* MemoryLedger::TrackAlloc(size_t size, const char* tag) {
  const uint64_t budget = budget_.load(std::memory_order_relaxed);
  const uint64_t cur = allocated_bytes_.load(std::memory_order_relaxed);
  if (budget != 0 && cur + size > budget) {
    ULTRA_LOG_WARN("mem", "allocation of %zu bytes rejected — budget %llu exceeded", size, (unsigned long long)budget);
    return nullptr;   // caller (allocator) throws bad_alloc / app handles nullptr
  }
  void* p = std::malloc(size);
  if (!p) return nullptr;
  {
    std::lock_guard<std::mutex> lock(mu_);
    allocations_[p] = Entry{size, tag};
  }
  const uint64_t now = allocated_bytes_.fetch_add(size, std::memory_order_relaxed) + size;
  // high-water mark
  uint64_t peak = peak_bytes_.load(std::memory_order_relaxed);
  while (now > peak && !peak_bytes_.compare_exchange_weak(peak, now, std::memory_order_relaxed)) {}
  alloc_count_.fetch_add(1, std::memory_order_relaxed);
  return p;
}

void MemoryLedger::TrackFree(void* ptr, size_t) {
  if (!ptr) return;
  size_t size = 0;
  {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = allocations_.find(ptr);
    if (it == allocations_.end()) {
      ULTRA_LOG_WARN("mem", "TrackFree of untracked pointer %p — ignored", ptr);
      return;   // never free memory we don't own via this path
    }
    size = it->second.size;
    allocations_.erase(it);
  }
  allocated_bytes_.fetch_sub(size, std::memory_order_relaxed);
  free_count_.fetch_add(1, std::memory_order_relaxed);
  std::free(ptr);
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
    if (shown++ >= 8) { ULTRA_LOG_ERROR("mem", "  ... and %zu more", allocations_.size() - 8); break; }
    ULTRA_LOG_ERROR("mem", "  leak %p  size=%zu  tag=%s", ptr, entry.size, entry.tag ? entry.tag : "?");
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
