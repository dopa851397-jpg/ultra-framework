#include "ultra/thread_pool.hpp"
#include "ultra/log.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace ultra {

struct ThreadPool::Impl {
  mutable std::mutex mu;
  std::condition_variable cv;
  std::map<int, std::deque<UltraTaskFn>> queues;   // keyed by Priority
  std::vector<std::thread> workers;
  std::atomic<uint64_t> posted{0}, completed{0};
  bool stopping = false;

  size_t QueueSize() const {
    size_t n = 0;
    for (const auto& [_, q] : queues) n += q.size();
    return n;
  }
  bool QueuesEmpty() const {
    for (const auto& [_, q] : queues) if (!q.empty()) return false;
    return true;
  }
  void WorkerLoop() {
    for (;;) {
      UltraTaskFn task;
      {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [&] { return stopping || !QueuesEmpty(); });
        if (stopping && QueuesEmpty()) return;
        for (auto& [prio, q] : queues) {   // map is ordered by priority key
          if (!q.empty()) { task = std::move(q.front()); q.pop_front(); break; }
        }
        if (!task) { if (stopping) return; continue; }
      }
      try { task(); } catch (const std::exception& e) {
        ULTRA_LOG_ERROR("pool", "uncaught exception in task: %s", e.what());
      } catch (...) {
        ULTRA_LOG_ERROR("pool", "uncaught non-std exception in task");
      }
      completed.fetch_add(1, std::memory_order_relaxed);
      cv.notify_all();   // release WaitIdle waiters
    }
  }
};

ThreadPool::ThreadPool(size_t workers) {
  impl_ = std::make_unique<Impl>();
  size_t n = workers ? workers : std::max(1u, std::thread::hardware_concurrency());
  if (n > 16) n = 16;   // keep parity with Ultra scheduler guidance (v1 cap)
  impl_->workers.reserve(n);
  for (size_t i = 0; i < n; ++i) impl_->workers.emplace_back([this] { impl_->WorkerLoop(); });
}

ThreadPool::~ThreadPool() { Shutdown(); }

void ThreadPool::Post(UltraTaskFn task, Priority prio) {
  if (!task) return;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->queues[static_cast<int>(prio)].push_back(std::move(task));
  }
  impl_->posted.fetch_add(1, std::memory_order_relaxed);
  impl_->cv.notify_one();
}

void ThreadPool::WaitIdle() {
  std::unique_lock<std::mutex> lock(impl_->mu);
  impl_->cv.wait(lock, [&] { return impl_->QueuesEmpty() && impl_->completed.load() >= impl_->posted.load(); });
}

void ThreadPool::Shutdown() {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->stopping) return;
    impl_->stopping = true;
  }
  impl_->cv.notify_all();
  for (auto& t : impl_->workers) if (t.joinable()) t.join();
  impl_->workers.clear();
}

ThreadPoolStats ThreadPool::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  ThreadPoolStats s;
  s.posted = impl_->posted.load();
  s.completed = impl_->completed.load();
  s.workers = impl_->workers.size();
  s.queued = impl_->QueueSize();
  return s;
}

size_t ThreadPool::WorkerCount() const { return impl_->workers.size(); }

}  // namespace ultra
