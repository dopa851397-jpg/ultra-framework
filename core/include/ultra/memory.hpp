// Ultra Framework — allocation tracking ledger + process memory info.
// Every byte charged is visible; leaks are detected at shutdown, never guessed.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <string>
#include <unordered_map>
#include <mutex>

namespace ultra {

struct MemoryStats {
  uint64_t allocated_bytes = 0;  // live bytes owned by the ledger
  uint64_t peak_bytes = 0;       // high-water mark
  uint64_t alloc_count = 0;
  uint64_t free_count = 0;
  uint64_t budget_bytes = 0;  // 0 = unbounded
  uint64_t rss_bytes = 0;     // process resident set (Linux /proc)
};

class MemoryLedger {
 public:
  MemoryLedger() = default;
  ~MemoryLedger();
  MemoryLedger(const MemoryLedger&) = delete;
  MemoryLedger& operator=(const MemoryLedger&) = delete;
  static MemoryLedger& Instance();  // legacy process ledger; applications own separate ledgers

  void SetBudget(uint64_t bytes) { budget_.store(bytes, std::memory_order_relaxed); }
  uint64_t Budget() const { return budget_.load(std::memory_order_relaxed); }

  void* TrackAlloc(size_t size, const char* tag);
  void TrackFree(void* ptr, size_t size);  // size ignored (tracked in map) — kept for API symmetry
  void* RecordMove(void* old_ptr, void* new_ptr);  // internal helper

  MemoryStats Snapshot() const;
  uint64_t LiveAllocations() const;                 // count of entries in the map
  size_t TrackedUsableSize(const void* ptr) const;  // 0 if unknown
  bool HasLeaks() const { return LiveAllocations() != 0; }
  void ReportLeaksToLog() const;  // logs up to N leak tags

 private:
  struct Entry {
    size_t size;
    std::string tag;
  };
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
  using propagate_on_container_move_assignment = std::true_type;
  using propagate_on_container_swap = std::true_type;
  TrackingAllocator() = default;
  explicit TrackingAllocator(std::shared_ptr<MemoryLedger> ledger) noexcept
      : ledger_(std::move(ledger)) {}
  template <typename U>
  TrackingAllocator(const TrackingAllocator<U>& other) noexcept : ledger_(other.Ledger()) {}
  std::shared_ptr<MemoryLedger> Ledger() const noexcept { return ledger_; }
  MemoryLedger* Owner() const noexcept {
    return ledger_ ? ledger_.get() : &MemoryLedger::Instance();
  }
  T* allocate(std::size_t n) {
    if (n > std::size_t(-1) / sizeof(T)) throw std::bad_array_new_length();
    void* p = Owner()->TrackAlloc(n * sizeof(T), "stl");
    if (!p) throw std::bad_alloc();
    return static_cast<T*>(p);
  }
  void deallocate(T* p, std::size_t) noexcept {
    if (p) Owner()->TrackFree(p, 0);
  }
  template <typename U>
  bool operator==(const TrackingAllocator<U>& other) const noexcept {
    return Owner() == other.Owner();
  }
  template <typename U>
  bool operator!=(const TrackingAllocator<U>& other) const noexcept {
    return !(*this == other);
  }

 private:
  std::shared_ptr<MemoryLedger> ledger_;
};
template <typename T, typename U>
struct rebind_alloc {
  using other = TrackingAllocator<U>;
};

uint64_t ProcessRssBytes();

}  // namespace ultra
