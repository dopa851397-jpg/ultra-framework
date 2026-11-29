#include "ultra/event_loop.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <queue>
#include <vector>

namespace ultra {

struct EventLoop::Impl {
  struct DelayedTask {
    TimePoint due;
    uint64_t seq;
    Task task;
    bool operator>(const DelayedTask& o) const {
      if (due != o.due) return due > o.due;
      return seq > o.seq;
    }
  };

  mutable std::mutex mu;
  std::condition_variable cv;
  std::deque<Task> immediate;
  std::priority_queue<DelayedTask, std::vector<DelayedTask>, std::greater<DelayedTask>> delayed;
  std::atomic<bool> quit{false};
  uint64_t seq = 0;
  uint64_t tasks_processed = 0, timers_fired = 0, max_pending = 0;
  uint64_t max_turns = 100000;
  std::function<size_t()> microtask_hook;  // اختياري — يُسجَّل عبر SetMicrotaskHook

  void PushPendingLocked() {
    const size_t n = immediate.size() + delayed.size();
    if (n > max_pending) max_pending = n;
  }
};

EventLoop::EventLoop() : impl_(std::make_unique<Impl>()) {}
EventLoop::~EventLoop() = default;

void EventLoop::Post(Task task) {
  if (!task) return;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->immediate.push_back(std::move(task));
    impl_->PushPendingLocked();
  }
  impl_->cv.notify_all();
}

void EventLoop::PostDelayed(Task task, uint64_t delay_ms) {
  if (!task) return;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->delayed.push(Impl::DelayedTask{Clock::now() + std::chrono::milliseconds(delay_ms), impl_->seq++, std::move(task)});
    impl_->PushPendingLocked();
  }
  impl_->cv.notify_all();
}

void EventLoop::Quit() { impl_->quit.store(true, std::memory_order_relaxed); impl_->cv.notify_all(); }
void EventLoop::SetMaxTurns(uint64_t turns) { impl_->max_turns = turns; }
void EventLoop::SetMicrotaskHook(std::function<size_t()> hook) {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->microtask_hook = std::move(hook);
}
bool EventLoop::Running() const { return !impl_->quit.load(std::memory_order_relaxed); }

void EventLoop::Run() {
  uint64_t turns = 0;
  uint64_t idle_rounds = 0;
  auto drain_microtasks = [this]() -> size_t {
    std::function<size_t()> hook;
    {
      std::lock_guard<std::mutex> lock(impl_->mu);
      hook = impl_->microtask_hook;
    }
    if (!hook) return 0;
    try {
      return hook();
    } catch (...) {
      ULTRA_LOG_ERROR("loop", "microtask hook threw — تجاهل الاستثناء ومتابعة الخمول");
      return 0;
    }
  };
  while (turns++ < impl_->max_turns && !impl_->quit.load(std::memory_order_relaxed)) {
    Task to_run;
    bool ran_timer = false;
    bool is_idle_empty = false;
    {
      std::unique_lock<std::mutex> lock(impl_->mu);
      const auto now = Clock::now();
      if (!impl_->delayed.empty() && impl_->delayed.top().due <= now) {
        to_run = std::move(const_cast<Impl::DelayedTask&>(impl_->delayed.top()).task);
        impl_->delayed.pop();
        ran_timer = true;
        ++impl_->timers_fired;
      } else if (!impl_->immediate.empty()) {
        to_run = std::move(impl_->immediate.front());
        impl_->immediate.pop_front();
      } else {
        // idle: exit when nothing remains after a short grace period.
        // ملاحظة حرجة: تصريف الـ microtasks يستدعي JS اعتباطيًا والذي قد يعيد النداء
        // على loop->Post (قفل غير تعاودي) — لذا التصريف يجب أن يكون خارج القفل دائمًا.
        if (impl_->delayed.empty()) {
          is_idle_empty = true;   // نُصرّف خارج القفل أدناه
        } else {
          const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(impl_->delayed.top().due - now);
          impl_->cv.wait_for(lock, wait > std::chrono::milliseconds(50) ? std::chrono::milliseconds(50) : wait);
          continue;
        }
      }
    }
    if (is_idle_empty) {
      // خارج impl_->mu — JS حر في مناداة Post/Quit هنا
      const size_t ran = drain_microtasks();
      if (ran > 0) { idle_rounds = 0; continue; }
      if (++idle_rounds >= 100) return;        // ~100ms of quiescence => loop ends
      std::unique_lock<std::mutex> lock(impl_->mu);
      impl_->cv.wait_for(lock, std::chrono::milliseconds(1));
      continue;
    }
    if (to_run) {
      idle_rounds = 0;
      try { to_run(); } catch (const std::exception& e) {
        ULTRA_LOG_ERROR("loop", "uncaught exception in task: %s", e.what());
      } catch (...) {
        ULTRA_LOG_ERROR("loop", "uncaught non-std exception in task");
      }
      ++impl_->tasks_processed;
      if (ran_timer) { /* counted already */ }
      drain_microtasks();
    }
  }
}

EventLoopStats EventLoop::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  EventLoopStats s;
  s.tasks_processed = impl_->tasks_processed;
  s.timers_fired = impl_->timers_fired;
  s.max_pending = impl_->max_pending;
  return s;
}

}  // namespace ultra
