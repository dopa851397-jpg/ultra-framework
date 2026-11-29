// Ultra Framework — deterministic single-threaded event loop with delayed tasks
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace ultra {

using Task = std::function<void()>;

struct EventLoopStats {
  uint64_t tasks_processed = 0;
  uint64_t timers_fired = 0;
  uint64_t max_pending = 0;
};

class EventLoop {
 public:
  EventLoop();
  ~EventLoop();
  EventLoop(const EventLoop&) = delete;
  EventLoop& operator=(const EventLoop&) = delete;

  void Post(Task task);              // runs on the loop thread's next turn
  void PostDelayed(Task task, uint64_t delay_ms);
  void Run();                        // pumps until Quit() and no tasks remain (or cap)
  void Quit();                       // request stop; Run() returns after queues drain
  void SetMaxTurns(uint64_t turns);  // safety cap for headless CI (default 100000)
  // خطاف تصريف المهام الصغرى (JS microtasks): يستدعيه الـ loop عند الخمول وفي كل دورة.
  // يُرجع عدد المهام المنفذة؛ 0 ⇒ خمول حقيقي. يُسجَّل من طبقة JS (webrt/Blink-adapter لاحقًا)
  // — الـ loop نفسه لا يعرف محرك JS (لا تبعيات صاعدة). آخر تسجيل يفوز؛ nullptr يلغي.
  void SetMicrotaskHook(std::function<size_t()> hook);

  EventLoopStats Stats() const;
  bool Running() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ultra
