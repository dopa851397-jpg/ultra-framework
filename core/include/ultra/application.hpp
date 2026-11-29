// Ultra Framework — Application lifecycle orchestration
// Phases: Created → Initializing → Initialized → Running → ShuttingDown → Stopped.
// Every phase transition is logged; shutdown audits memory for leaks (returns 2 if any).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "ultra/event_loop.hpp"
#include "ultra/memory.hpp"
#include "ultra/resource_manager.hpp"
#include "ultra/thread_pool.hpp"
#include "ultra/app_window.hpp"   // IAppWindow — النافذة المُعتِمة للوضع windowed
#include "ucl/ucl.hpp"   // UCL integration — decision authority for capabilities

namespace ultra {

enum class AppPhase { kCreated, kInitializing, kInitialized, kRunning, kShuttingDown, kStopped, kFailed };
const char* ToString(AppPhase phase);

struct ApplicationOptions {
  std::string app_id = "ultra.app";
  bool headless = false;                 // true => no window, dump artifacts to disk
  std::string renderer_root;             // my-web-renderer checkout (env ULTRA_RENDERER_ROOT)
  uint32_t worker_threads = 0;           // 0 => auto
  uint64_t memory_budget_bytes = 0;      // 0 => unlimited
  uint64_t resource_budget_bytes = 64ull * 1024 * 1024;
  std::string frame_out = "ultra-frame.ppm";
  std::string report_out = "ultra-report.json";
  std::string ucl_report_out = "ultra-ucl-report.json";
  // الوضع windowed: headless يجب أن يبقى false. window_factory تُنشئ IAppWindow
  // (تنفَّذ في طبقة النافذة — upal_ultra — لا في النواة). غياب الـ factory = فشل صريح.
  bool windowed = false;
  std::function<std::unique_ptr<IAppWindow>()> window_factory;
  uint32_t window_width = 960;
  uint32_t window_height = 640;
  std::string window_title = "Ultra App";
  uint32_t frame_interval_ms = 16;   // ~60 إطار/ث يُنشر كـ delayed task في الحلقة
};

struct AppContext {
  MemoryLedger& ledger;
  EventLoop& loop;
  ThreadPool& pool;
  ResourceManager& resources;
  const ultra::ucl::CapabilitySnapshot& capabilities;
  const ultra::ucl::BackendDecision& backend;
  IAppWindow* window = nullptr;   // صالح فقط في الوضع windowed (مملوك من Application)
};

class Application {
 public:
  Application();
  ~Application();
  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  // Initializes core subsystems, probes UCL, prepares the context.
  // Returns false on failure (error logged); object must be Shutdown()ed regardless.
  bool Initialize(const ApplicationOptions& options);

  // نافذة صالحة فقط بعد Initialize في الوضع windowed — وإلا nullptr.
  IAppWindow* Window();

  // Callback للإطارات في الوضع windowed: يُستدعى من خيط الحلقة بعد ضخ أحداث النافذة.
  // لا يُستدعى في الوضع headless أبدًا. frame = رقم الإطار، delta_s = ثوانٍ منذ الإطار السابق.
  void SetFrameCallback(std::function<void(uint64_t frame, double delta_s)> callback);

  // Runs the event loop; returns the process exit code (0 ok, 2 = leaks detected).
  int Run();

  // Idempotent. Drains pool/loop, releases resources, audits leaks, logs stats.
  void Shutdown();

  AppPhase Phase() const;
  AppContext& Context();                 // valid from Initialize() onward
  const ApplicationOptions& Options() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ultra
