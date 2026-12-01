#include "ultra/thread_pool.hpp"
#include "ultra/log.hpp"
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>
#include <stdexcept>
namespace ultra {
namespace {
thread_local const void* current_pool = nullptr;
}
struct ThreadPool::Impl {
  mutable std::mutex mu;
  std::mutex join_mu;
  std::condition_variable cv;
  std::map<int, std::deque<UltraTaskFn>> queues;
  std::vector<std::thread> workers;
  std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
  ThreadPoolStats stats;
  size_t active = 0, max_pending = 0;
  bool stopping = false, suspended = false;
  void WorkerLoop() {
    current_pool = this;
    for (;;) {
      UltraTaskFn task;
      {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [&] { return stopping || (!suspended && stats.queued > 0); });
        if (stopping && stats.queued == 0) {
          --stats.workers;
          cv.notify_all();
          current_pool = nullptr;
          return;
        }
        for (auto& [prio, q] : queues)
          if (!q.empty()) {
            task = std::move(q.front());
            q.pop_front();
            break;
          }
        --stats.queued;
        ++active;
      }
      bool failed = false;
      try {
        task();
      } catch (...) {
        failed = true;
        ULTRA_LOG_ERROR("pool", "task exception (contained)");
      }
      // Destroy task captures before advertising idle, outside the mutex.
      task = {};
      {
        std::lock_guard<std::mutex> lock(mu);
        --active;
        ++stats.completed;
        stats.exceptions += failed;
      }
      cv.notify_all();
    }
  }
};
ThreadPool::ThreadPool(size_t workers, size_t max_pending) : impl_(std::make_unique<Impl>()) {
  size_t n = workers ? workers : std::max(1u, std::thread::hardware_concurrency());
  n = std::min<size_t>(n, 16);
  impl_->max_pending = max_pending;
  impl_->workers.reserve(n);
  try {
    for (size_t i = 0; i < n; ++i) {
      std::lock_guard<std::mutex> lock(impl_->mu);
      impl_->workers.emplace_back([this] { impl_->WorkerLoop(); });
      ++impl_->stats.workers;
    }
  } catch (...) {
    Shutdown(StopMode::CancelPending);
    throw;
  }
}
ThreadPool::~ThreadPool() { Shutdown(); }
bool ThreadPool::Post(UltraTaskFn task, Priority prio) {
  if (!task) return false;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->stopping || static_cast<int>(prio) < 0 || static_cast<int>(prio) > 2 ||
        (impl_->max_pending && impl_->stats.queued >= impl_->max_pending)) {
      ++impl_->stats.rejected;
      return false;
    }
    impl_->queues[static_cast<int>(prio)].push_back(std::move(task));
    ++impl_->stats.posted;
    ++impl_->stats.queued;
  }
  impl_->cv.notify_one();
  return true;
}
void ThreadPool::WaitIdle() {
  if (current_pool == impl_.get()) throw std::logic_error("WaitIdle from pool worker");
  std::unique_lock<std::mutex> lock(impl_->mu);
  impl_->cv.wait(lock, [&] { return impl_->stats.queued == 0 && impl_->active == 0; });
}
void ThreadPool::RequestStop(StopMode mode) {
  std::map<int, std::deque<UltraTaskFn>> dropped;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->stopping = true;
    impl_->suspended = false;
    impl_->stop->store(true, std::memory_order_release);
    if (mode == StopMode::CancelPending) {
      dropped.swap(impl_->queues);
      impl_->stats.cancelled += impl_->stats.queued;
      impl_->stats.queued = 0;
    }
  }
  impl_->cv.notify_all();
}
void ThreadPool::Shutdown(StopMode mode) {
  RequestStop(mode);
  if (current_pool == impl_.get()) return;
  std::lock_guard<std::mutex> join(impl_->join_mu);
  for (auto& t : impl_->workers)
    if (t.joinable()) t.join();
  impl_->workers.clear();
}
void ThreadPool::Suspend() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  if (!impl_->stopping) impl_->suspended = true;
}
void ThreadPool::Resume() {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->suspended = false;
  }
  impl_->cv.notify_all();
}
CancellationToken ThreadPool::StopToken() const { return {impl_->stop}; }
ThreadPoolStats ThreadPool::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->stats;
}
size_t ThreadPool::WorkerCount() const { return Stats().workers; }
}  // namespace ultra
