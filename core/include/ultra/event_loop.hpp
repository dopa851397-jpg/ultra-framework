#pragma once
#include <cstdint>
#include <functional>
#include <memory>
namespace ultra {
using Task = std::function<void()>;
struct EventLoopStats {
  uint64_t tasks_processed = 0, timers_fired = 0, max_pending = 0;
  uint64_t cancelled = 0, rejected = 0, exceptions = 0;
};
class EventLoop {
 public:
  explicit EventLoop(size_t max_pending = 0);
  ~EventLoop();  // destroy only after Run has returned (Application ensures ordering)
  EventLoop(const EventLoop&) = delete;
  EventLoop& operator=(const EventLoop&) = delete;
  bool Post(Task task);
  std::function<bool(Task)> Poster() const;  // safe weak endpoint for asynchronous producers
  std::weak_ptr<void> Lifetime() const;
  bool PostDelayed(Task task, uint64_t delay_ms);
  uint64_t Schedule(Task task, uint64_t delay_ms);  // 0 = rejected; cancellable monotonic timer id
  bool CancelTimer(uint64_t id);
  void Run();   // one runner; idle return permits a later Run, Quit permanently closes admission
  void Quit();  // cancel pending tasks/timers; active callback completes, captures released outside
                // locks
  void Suspend();  // in-flight callback may finish; wall-clock timers become due during suspension
  void Resume();
  void SetMaxTurns(uint64_t turns);
  uint64_t SetMicrotaskHook(std::function<size_t()> hook);
  void ClearMicrotaskHook(uint64_t registration);
  void SetStopPredicate(
      std::function<bool()> predicate);  // called outside lock, never in signal context
  EventLoopStats Stats() const;
  bool Running() const;
  bool Closed() const;

 private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
};
}  // namespace ultra
