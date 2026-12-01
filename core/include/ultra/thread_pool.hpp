#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
using UltraTaskFn = std::function<void()>;
namespace ultra {
struct CancellationToken {
  std::shared_ptr<const std::atomic<bool>> flag;
  bool Requested() const { return flag && flag->load(std::memory_order_acquire); }
};
struct ThreadPoolStats {
  uint64_t posted = 0, completed = 0;
  size_t workers = 0, queued = 0;
  uint64_t cancelled = 0, rejected = 0, exceptions = 0;
};
class ThreadPool {
 public:
  enum class Priority : int { High = 0, Normal = 1, Low = 2 };
  enum class StopMode { Drain, CancelPending };
  explicit ThreadPool(size_t workers = 0, size_t max_pending = 0);  // 0 queue limit = unlimited
  ~ThreadPool();  // externally owned: do not destroy from a task executing in this pool
  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;
  bool Post(UltraTaskFn task, Priority prio = Priority::Normal);
  void WaitIdle();  // worker call throws logic_error rather than self-deadlocking
  void RequestStop(StopMode mode = StopMode::Drain);  // closes admission, never joins
  void Shutdown(StopMode mode = StopMode::Drain);  // worker call requests only; external call joins
  void Suspend();
  void Resume();
  CancellationToken StopToken() const;
  ThreadPoolStats Stats() const;
  size_t WorkerCount() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace ultra
