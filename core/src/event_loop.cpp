#include "ultra/event_loop.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <queue>
#include <vector>
#include <stdexcept>
#include <unordered_map>
namespace ultra {
struct EventLoop::Impl {
  struct Delayed {
    TimePoint due;
    uint64_t seq;
    Task task;
    bool cancelled = false;
  };
  struct Later {
    bool operator()(const std::shared_ptr<Delayed>& a,
                    const std::shared_ptr<Delayed>& b) const noexcept {
      return a->due == b->due ? a->seq > b->seq : a->due > b->due;
    }
  };
  mutable std::mutex mu;
  std::condition_variable cv;
  std::deque<Task> immediate;
  using Timers =
      std::priority_queue<std::shared_ptr<Delayed>, std::vector<std::shared_ptr<Delayed>>, Later>;
  Timers delayed;
  std::unordered_map<uint64_t, std::shared_ptr<Delayed>> timer_ids;
  void Prune() {
    while (!delayed.empty() && delayed.top()->cancelled) delayed.pop();
  }
  void Compact() {
    Prune();
    if (delayed.size() <= timer_ids.size() + 1024) return;
    std::vector<std::shared_ptr<Delayed>> nodes;
    nodes.reserve(timer_ids.size());
    for (const auto& entry : timer_ids) nodes.push_back(entry.second);
    Timers fresh(Later{}, std::move(nodes));
    delayed.swap(fresh);
  }
  bool closed = false, running = false, suspended = false;
  uint64_t seq = 0, max_turns = 100000, hook_id = 0;
  size_t max_queue = 0;
  EventLoopStats stats;
  std::function<size_t()> microtasks;
  std::function<bool()> stop_predicate;
  size_t Pending() const { return immediate.size() + timer_ids.size(); }
};
EventLoop::EventLoop(size_t limit) : impl_(std::make_shared<Impl>()) { impl_->max_queue = limit; }
EventLoop::~EventLoop() { Quit(); }
std::weak_ptr<void> EventLoop::Lifetime() const { return impl_; }
std::function<bool(Task)> EventLoop::Poster() const {
  std::weak_ptr<Impl> weak = impl_;
  return [weak](Task task) {
    auto p = weak.lock();
    if (!p || !task) return false;
    {
      std::lock_guard<std::mutex> lock(p->mu);
      if (p->closed || (p->max_queue && p->Pending() >= p->max_queue)) {
        ++p->stats.rejected;
        return false;
      }
      p->immediate.push_back(std::move(task));
      p->stats.max_pending = std::max<uint64_t>(p->stats.max_pending, p->Pending());
    }
    p->cv.notify_one();
    return true;
  };
}
bool EventLoop::Post(Task task) {
  if (!task) return false;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->closed || (impl_->max_queue && impl_->Pending() >= impl_->max_queue)) {
      ++impl_->stats.rejected;
      return false;
    }
    impl_->immediate.push_back(std::move(task));
    impl_->stats.max_pending = std::max<uint64_t>(impl_->stats.max_pending, impl_->Pending());
  }
  impl_->cv.notify_one();
  return true;
}
bool EventLoop::PostDelayed(Task task, uint64_t ms) { return Schedule(std::move(task), ms) != 0; }
uint64_t EventLoop::Schedule(Task task, uint64_t ms) {
  if (!task || ms > 31536000000ull) return 0;
  uint64_t id;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->closed || impl_->seq == UINT64_MAX ||
        (impl_->max_queue && impl_->Pending() >= impl_->max_queue)) {
      ++impl_->stats.rejected;
      return 0;
    }
    impl_->Compact();
    id = ++impl_->seq;
    auto node = std::make_shared<Impl::Delayed>(
        Impl::Delayed{Clock::now() + std::chrono::milliseconds(ms), id, std::move(task), false});
    impl_->timer_ids.emplace(id, node);
    try {
      impl_->delayed.push(node);
    } catch (...) {
      impl_->timer_ids.erase(id);
      throw;
    }
    impl_->stats.max_pending = std::max<uint64_t>(impl_->stats.max_pending, impl_->Pending());
  }
  impl_->cv.notify_one();
  return id;
}
bool EventLoop::CancelTimer(uint64_t id) {
  Task dropped;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    auto it = impl_->timer_ids.find(id);
    if (it == impl_->timer_ids.end()) return false;
    it->second->cancelled = true;
    dropped.swap(it->second->task);
    impl_->timer_ids.erase(it);
    ++impl_->stats.cancelled;
  }
  impl_->cv.notify_all();
  return true;
}
void EventLoop::Quit() {
  std::deque<Task> immediate;
  decltype(impl_->delayed) delayed;
  decltype(impl_->timer_ids) ids;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->closed = true;
    impl_->suspended = false;
    impl_->stats.cancelled += impl_->Pending();
    immediate.swap(impl_->immediate);
    delayed.swap(impl_->delayed);
    ids.swap(impl_->timer_ids);
  }
  impl_->cv.notify_all();
}
void EventLoop::Suspend() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  if (!impl_->closed) impl_->suspended = true;
}
void EventLoop::Resume() {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->suspended = false;
  }
  impl_->cv.notify_all();
}
void EventLoop::SetMaxTurns(uint64_t turns) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->max_turns = turns;
}
uint64_t EventLoop::SetMicrotaskHook(std::function<size_t()> hook) {
  std::function<size_t()> old;
  uint64_t id;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    old.swap(impl_->microtasks);
    impl_->microtasks = std::move(hook);
    id = ++impl_->hook_id;
  }
  return id;
}
void EventLoop::ClearMicrotaskHook(uint64_t id) {
  std::function<size_t()> old;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (id == impl_->hook_id) {
      old.swap(impl_->microtasks);
      ++impl_->hook_id;
    }
  }
}
void EventLoop::SetStopPredicate(std::function<bool()> p) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->stop_predicate = std::move(p);
}
bool EventLoop::Running() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->running;
}
bool EventLoop::Closed() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->closed;
}
void EventLoop::Run() {
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->running) throw std::logic_error("EventLoop already running");
    if (impl_->closed) return;
    impl_->running = true;
  }
  struct Guard {
    Impl* p;
    ~Guard() {
      std::lock_guard<std::mutex> l(p->mu);
      p->running = false;
      p->cv.notify_all();
    }
  } guard{impl_.get()};
  uint64_t turns = 0;
  auto idle_since = Clock::now();
  for (;;) {
    Task task;
    std::function<size_t()> hook;
    std::function<bool()> stop;
    bool paused = false;
    {
      std::unique_lock<std::mutex> lock(impl_->mu);
      if (impl_->closed || turns >= impl_->max_turns) return;
      impl_->Prune();
      stop = impl_->stop_predicate;
      paused = impl_->suspended;
      if (!paused) {
        auto now = Clock::now();
        if (!impl_->delayed.empty() && impl_->delayed.top()->due <= now) {
          auto node = impl_->delayed.top();
          task = std::move(node->task);
          impl_->timer_ids.erase(node->seq);
          impl_->delayed.pop();
          ++impl_->stats.timers_fired;
        } else if (!impl_->immediate.empty()) {
          task = std::move(impl_->immediate.front());
          impl_->immediate.pop_front();
        }
        hook = impl_->microtasks;
      }
    }
    if (stop && stop()) {
      Quit();
      return;
    }
    bool error = false;
    size_t micro_count = 0;
    if (task) {
      try {
        task();
      } catch (...) {
        error = true;
        ULTRA_LOG_ERROR("loop", "task exception (contained)");
      }
      task = {};
      ++turns;
      {
        std::lock_guard<std::mutex> lock(impl_->mu);
        ++impl_->stats.tasks_processed;
        impl_->stats.exceptions += error;
      }
      idle_since = Clock::now();
    }
    // Check state again: task may have closed or suspended the loop.
    {
      std::lock_guard<std::mutex> lock(impl_->mu);
      if (impl_->closed) return;
      if (impl_->suspended) hook = {};
    }
    if (hook) try {
        micro_count = hook();
      } catch (...) {
        std::lock_guard<std::mutex> lock(impl_->mu);
        ++impl_->stats.exceptions;
      }
    if (micro_count) {
      idle_since = Clock::now();
      ++turns;
      continue;
    }
    std::unique_lock<std::mutex> lock(impl_->mu);
    if (impl_->closed) return;
    if (impl_->suspended) {
      idle_since = Clock::now();
      impl_->cv.wait_for(lock, std::chrono::milliseconds(20));
      continue;
    }
    if (!impl_->immediate.empty()) continue;
    impl_->Prune();
    auto now = Clock::now();
    auto deadline = now + std::chrono::milliseconds(20);
    if (impl_->delayed.empty()) {
      if (now - idle_since >= std::chrono::milliseconds(100)) return;
      deadline = std::min(deadline, idle_since + std::chrono::milliseconds(100));
    } else {
      idle_since = now;
      deadline = std::min(deadline, impl_->delayed.top()->due);
    }
    impl_->cv.wait_until(lock, deadline);
  }
}
EventLoopStats EventLoop::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->stats;
}
}  // namespace ultra
