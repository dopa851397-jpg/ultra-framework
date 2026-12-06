// Owner-thread application lifecycle; only RequestStop/Suspend/Resume/Phase are cross-thread APIs.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "ultra/event_loop.hpp"
#include "ultra/memory.hpp"
#include "ultra/resource_manager.hpp"
#include "ultra/thread_pool.hpp"
#include "ultra/app_window.hpp"
#include "ultra/permissions.hpp"
#include "ucl/ucl.hpp"
namespace ultra {
enum class AppPhase {
  kCreated,
  kInitializing,
  kInitialized,
  kRunning,
  kShuttingDown,
  kStopped,
  kFailed,
  kSuspended
};
const char* ToString(AppPhase phase);
struct ApplicationOptions {
  std::string app_id = "ultra.app";
  bool headless = false;
  std::string renderer_root;
  uint32_t worker_threads = 0;
  uint64_t memory_budget_bytes = 0;
  uint64_t resource_budget_bytes = 64ull * 1024 * 1024;
  std::string frame_out = "ultra-frame.ppm", report_out = "ultra-report.json",
              ucl_report_out = "ultra-ucl-report.json";
  bool windowed = false;
  std::function<std::unique_ptr<IAppWindow>()> window_factory;
  uint32_t window_width = 960, window_height = 640;
  std::string window_title = "Ultra App";
  uint32_t frame_interval_ms = 16;
  std::vector<Permission>
      initial_grants;  // explicit trusted host policy; independent per Initialize
  std::string
      filesystem_root;  // no external file access unless both root and capability are supplied
  size_t max_pending_tasks = 65536;
  bool handle_signals = false;  // opt-in process SIGINT/SIGTERM; never SIGKILL
};
struct AppContext {
  MemoryLedger& ledger;
  EventLoop& loop;
  ThreadPool& pool;
  ResourceManager& resources;
  const ucl::CapabilitySnapshot& capabilities;
  const ucl::BackendDecision& backend;
  IAppWindow* window = nullptr;
  PermissionManager& permissions;
  FileService& files;
};
class Application {
 public:
  Application();
  ~Application();  // owner-thread only; no destruction from executing callbacks
  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;
  bool Initialize(const ApplicationOptions&
                      options);  // false on invalid transition/failure; failure rolls back
  int Run();           // initialized -> running -> stopped; exception=1, logical ledger leaks=2
  bool RequestStop();  // thread-safe, closes admission and requests cooperative cancellation
  bool Suspend();      // running -> suspended; active callbacks finish
  bool Resume();       // suspended -> running; due timers use monotonic wall time
  void Shutdown();  // owner-thread teardown; during Run or from another thread requests stop only
  bool OnShutdown(
      Task teardown);  // owner thread; LIFO component teardown before context/ledger invalidation
  AppPhase Phase() const;
  AppContext& Context();  // throws logic_error before successful Initialize or after teardown
  const ApplicationOptions& Options() const;
  IAppWindow* Window();
  EventLoopStats LoopStats() const;  // owner-thread snapshot retained after teardown
  void SetFrameCallback(std::function<void(uint64_t, double)> callback);
  std::shared_ptr<MemoryLedger> Ledger() const;  // keeps ledger alive for an attached JS engine
  bool DeviceInfo(ucl::CapabilitySnapshot* out) const;  // capability-checked native service
 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace ultra
