// Ultra Framework — cooperative worker pool for off-loop tasks
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
using UltraTaskFn = std::function<void()>;

namespace ultra {

struct ThreadPoolStats {
  uint64_t posted = 0;
  uint64_t completed = 0;
  size_t workers = 0;
  size_t queued = 0;
};

class ThreadPool {
 public:
  enum class Priority : int { High = 0, Normal = 1, Low = 2 };

  explicit ThreadPool(size_t workers = 0);   // 0 => hardware concurrency (min 1)
  ~ThreadPool();                             // drains pending work, joins workers

  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;

  void Post(UltraTaskFn task, Priority prio = Priority::Normal);
  void WaitIdle();                 // block until queue drains and workers finish
  void Shutdown();                 // stop accepting work; drain; join
  ThreadPoolStats Stats() const;
  size_t WorkerCount() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ultra
