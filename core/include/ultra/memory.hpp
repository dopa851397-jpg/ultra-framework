// Ultra Framework — allocation tracking ledger + process memory info.
// Every byte charged is visible; leaks are detected at shutdown, never guessed.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <unordered_map>
#include <mutex>

namespace ultra {

struct MemoryStats {
  uint64_t allocated_bytes = 0;   // live bytes owned by the ledger
  uint64_t peak_bytes = 0;        // high-water mark
  uint64_t alloc_count = 0;
  uint64_t free_count = 0;
  uint64_t budget_bytes = 0;      // 0 = unbounded
  uint64_t rss_bytes = 0;         // process resident set (Linux /proc)
};

class MemoryLedger {
 public:
  static MemoryLedger& Instance();

  void SetBudget(uint64_t bytes) { budget_.store(bytes, std::memory_order_relaxed); }
  uint64_t Budget() const { return budget_.load(std::memory_order_relaxed); }

  void* TrackAlloc(size_t size, const char* tag);
  void TrackFree(void* ptr, size_t size);   // size ignored (tracked in map) — kept for API symmetry
  void* RecordMove(void* old_ptr, void* new_ptr);  // internal helper

  MemoryStats Snapshot() const;
  uint64_t LiveAllocations() const;         // count of entries in the map
  size_t TrackedUsableSize(const void* ptr) const;   // 0 if unknown
  bool HasLeaks() const { return !allocations_.empty(); }
  void ReportLeaksToLog() const;            // logs up to N leak tags

 private:
  MemoryLedger() = default;
  struct Entry { size_t size; const char* tag; };
  mutable std::mutex mu_;
  std::unordered_map<void*, Entry> allocations_;
  std::atomic<uint64_t> allocated_bytes_{0}, peak_bytes_{0};
  std::atomic<uint64_t> alloc_count_{0}, free_count_{0};
  std::atomic<uint64_t> budget_{0};
};

// STL-compatible allocator that charges the ledger.
template <typename T>
class TrackingAllocator {
 public:
  using value_type = T;
  TrackingAllocator() = default;
  template <typename U> TrackingAllocator(const TrackingAllocator<U>&) noexcept {}

  T* allocate(std::size_t n) {
    if (n > std::size_t(-1) / sizeof(T)) throw std::bad_array_new_length();
    void* p = MemoryLedger::Instance().TrackAlloc(n * sizeof(T), "stl");
    if (!p) throw std::bad_alloc();
    return static_cast<T*>(p);
  }
  void deallocate(T* p, std::size_t) noexcept {
    if (p) MemoryLedger::Instance().TrackFree(p, sizeof(T));
  }
  template <typename U> bool operator==(const TrackingAllocator<U>&) const { return true; }
  template <typename U> bool operator!=(const TrackingAllocator<U>&) const { return false; }
};
template <typename T, typename U> struct rebind_alloc { using other = TrackingAllocator<U>; };

uint64_t ProcessRssBytes();

}  // namespace ultra
