#include "ultra/application.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
namespace ultra {
const char* ToString(AppPhase p) {
  switch (p) {
    case AppPhase::kCreated:
      return "created";
    case AppPhase::kInitializing:
      return "initializing";
    case AppPhase::kInitialized:
      return "initialized";
    case AppPhase::kRunning:
      return "running";
    case AppPhase::kSuspended:
      return "suspended";
    case AppPhase::kShuttingDown:
      return "shutting-down";
    case AppPhase::kStopped:
      return "stopped";
    case AppPhase::kFailed:
      return "failed";
  }
  return "unknown";
}
namespace {
std::mutex signal_mu;
std::atomic<bool> process_stop{false};
static_assert(std::atomic<bool>::is_always_lock_free, "signal flag must be lock-free");
unsigned signal_users = 0;
struct sigaction saved_int{}, saved_term{};
void StopSignal(int) { process_stop.store(true, std::memory_order_relaxed); }
bool AcquireSignals() {
  std::lock_guard<std::mutex> lock(signal_mu);
  if (signal_users) {
    ++signal_users;
    return true;
  }
  struct sigaction action{};
  action.sa_handler = StopSignal;
  sigemptyset(&action.sa_mask);
  process_stop.store(false);
  if (sigaction(SIGINT, &action, &saved_int)) return false;
  if (sigaction(SIGTERM, &action, &saved_term)) {
    sigaction(SIGINT, &saved_int, nullptr);
    return false;
  }
  signal_users = 1;
  return true;
}
void ReleaseSignals() {
  std::lock_guard<std::mutex> lock(signal_mu);
  if (signal_users && !--signal_users) {
    sigaction(SIGINT, &saved_int, nullptr);
    sigaction(SIGTERM, &saved_term, nullptr);
  }
}
}  // namespace
struct Application::Impl {
  std::thread::id owner = std::this_thread::get_id();
  mutable std::mutex mu;
  AppPhase phase = AppPhase::kCreated;
  ApplicationOptions options;
  std::shared_ptr<MemoryLedger> ledger;
  std::shared_ptr<EventLoop> loop;
  std::shared_ptr<ThreadPool> pool;
  std::unique_ptr<PermissionManager> permissions;
  std::shared_ptr<FileService> files;
  std::unique_ptr<ResourceManager> resources;
  std::optional<ucl::CapabilitySnapshot> capabilities;
  std::optional<ucl::BackendDecision> backend;
  std::unique_ptr<IAppWindow> window;
  std::function<void(uint64_t, double)> frame_callback;
  std::unique_ptr<AppContext> context;
  std::vector<Task> teardown;
  bool in_run = false, signals = false, stop_requested = false;
  uint64_t frame_index = 0;
  TimePoint last_frame{};
  EventLoopStats last_loop_stats;
  int exit_code = 0;
  bool Owner() const { return owner == std::this_thread::get_id(); }
  void PumpFrame() {
    if (!window || loop->Closed()) return;
    if (!permissions->Policy().IsGranted(Permission::kWindowCreation)) {
      window->Hide();
      loop->Quit();
      return;
    }
    std::vector<AppEvent> events;
    if (!window->PumpEvents(&events)) {
      exit_code = 1;
      loop->Quit();
      return;
    }
    for (const auto& e : events)
      if (e.type == AppEventType::kClose) {
        loop->Quit();
        return;
      }
    auto now = Clock::now();
    double delta = std::chrono::duration<double>(now - last_frame).count();
    last_frame = now;
    if (frame_callback) frame_callback(frame_index, delta);
    ++frame_index;
    if (!loop->Closed()) loop->PostDelayed([this] { PumpFrame(); }, options.frame_interval_ms);
  }
};
Application::Application() : impl_(std::make_unique<Impl>()) {}
Application::~Application() {
  if (!impl_->Owner() || impl_->in_run)
    std::terminate();  // fail closed on invalid lifetime, never silently race a runner
  Shutdown();
}
bool Application::Initialize(const ApplicationOptions& options) {
  if (!impl_->Owner()) return false;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->phase != AppPhase::kCreated && impl_->phase != AppPhase::kStopped &&
        impl_->phase != AppPhase::kFailed)
      return false;
    impl_->phase = AppPhase::kInitializing;
    impl_->stop_requested = false;
  }
  try {
    if (!ApplicationIdentity::ValidId(options.app_id) || options.worker_threads > 16 ||
        options.frame_interval_ms > 60000)
      throw std::invalid_argument("invalid application options");
    if (options.windowed && (options.headless || !options.window_factory))
      throw std::invalid_argument("invalid window configuration");
    impl_->options = options;
    impl_->exit_code = 0;
    impl_->frame_index = 0;
    if (impl_->options.renderer_root.empty()) {
      const char* env = std::getenv("ULTRA_RENDERER_ROOT");
      if (env) impl_->options.renderer_root = env;
    }
    impl_->permissions = std::make_unique<PermissionManager>(options.app_id);
    for (auto p : options.initial_grants)
      if (impl_->permissions->Grant(p) != PermissionDecision::kGranted)
        throw std::invalid_argument("unsupported/invalid initial grant");
    impl_->ledger = std::make_shared<MemoryLedger>();
    impl_->ledger->SetBudget(options.memory_budget_bytes);
    ucl::ApplyEnvironmentOverrides();
    impl_->capabilities = ucl::ProbeOnce();
    impl_->backend = ucl::SelectBackend(*impl_->capabilities, ucl::Backend::kAuto);
    if (!options.ucl_report_out.empty()) {
      std::ofstream f(options.ucl_report_out, std::ios::binary | std::ios::trunc);
      if (f) f << ucl::GenerateCompatibilityReportJson(*impl_->capabilities, *impl_->backend);
    }
    // Build locally, then publish the only members used by cross-thread stop APIs.
    auto pool = std::make_shared<ThreadPool>(options.worker_threads, options.max_pending_tasks);
    auto loop = std::make_shared<EventLoop>(options.max_pending_tasks);
    impl_->files =
        std::make_shared<FileService>(options.filesystem_root, impl_->permissions->Policy());
    if (!options.filesystem_root.empty() && !impl_->files->Ready())
      throw std::runtime_error("filesystem root not accessible");
    impl_->resources =
        std::make_unique<ResourceManager>(options.resource_budget_bytes, impl_->files);
    if (options.windowed) {
      if (impl_->permissions->Request(Permission::kWindowCreation) != PermissionDecision::kGranted)
        throw std::runtime_error("native window denied");
      impl_->window = options.window_factory();
      if (!impl_->window || !impl_->window->Show())
        throw std::runtime_error("native window creation/show failed");
    }
    if (options.handle_signals) {
      if (!AcquireSignals()) throw std::runtime_error("signal setup failed");
      impl_->signals = true;
      loop->SetStopPredicate([] { return process_stop.load(std::memory_order_relaxed); });
    }
    impl_->context = std::make_unique<AppContext>(
        AppContext{*impl_->ledger, *loop, *pool, *impl_->resources, *impl_->capabilities,
                   *impl_->backend, impl_->window.get(), *impl_->permissions, *impl_->files});
    {
      std::lock_guard<std::mutex> lock(impl_->mu);
      if (impl_->stop_requested) throw std::runtime_error("stopped during initialization");
      impl_->loop = std::move(loop);
      impl_->pool = std::move(pool);
      impl_->phase = AppPhase::kInitialized;
    }
    return true;
  } catch (const std::exception& e) {
    ULTRA_LOG_ERROR("app", "initialize failed: %s", e.what());
  } catch (...) {
    ULTRA_LOG_ERROR("app", "initialize failed: non-standard exception");
  }
  Shutdown();
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->phase = AppPhase::kFailed;
    impl_->exit_code = 1;
  }
  return false;
}
AppPhase Application::Phase() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->phase;
}
const ApplicationOptions& Application::Options() const { return impl_->options; }
AppContext& Application::Context() {
  if (!impl_->Owner() || !impl_->context)
    throw std::logic_error("Application context unavailable on this thread/in this phase");
  return *impl_->context;
}
EventLoopStats Application::LoopStats() const {
  if (!impl_->Owner()) return {};
  return impl_->loop ? impl_->loop->Stats() : impl_->last_loop_stats;
}
IAppWindow* Application::Window() {
  if (!impl_->Owner()) return nullptr;
  return impl_->window.get();
}
std::shared_ptr<MemoryLedger> Application::Ledger() const {
  if (!impl_->Owner()) return {};
  return impl_->ledger;
}
bool Application::DeviceInfo(ucl::CapabilitySnapshot* out) const {
  if (!impl_->Owner() || !out || !impl_->permissions || !impl_->capabilities ||
      impl_->permissions->Request(Permission::kDeviceInfo) != PermissionDecision::kGranted)
    return false;
  *out = *impl_->capabilities;
  return true;
}
void Application::SetFrameCallback(std::function<void(uint64_t, double)> cb) {
  if (!impl_->Owner()) throw std::logic_error("frame callback requires owner thread");
  impl_->frame_callback = std::move(cb);
}
bool Application::RequestStop() {
  std::shared_ptr<EventLoop> loop;
  std::shared_ptr<ThreadPool> pool;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->phase == AppPhase::kStopped || impl_->phase == AppPhase::kCreated ||
        impl_->phase == AppPhase::kFailed)
      return false;
    impl_->stop_requested = true;
    loop = impl_->loop;
    pool = impl_->pool;
  }
  if (pool) pool->RequestStop(ThreadPool::StopMode::CancelPending);
  if (loop) loop->Quit();
  return true;
}
bool Application::Suspend() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  if (impl_->phase != AppPhase::kRunning || impl_->stop_requested) return false;
  impl_->phase = AppPhase::kSuspended;
  impl_->loop->Suspend();
  impl_->pool->Suspend();
  return true;
}
bool Application::Resume() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  if (impl_->phase != AppPhase::kSuspended || impl_->stop_requested) return false;
  impl_->phase = AppPhase::kRunning;
  impl_->loop->Resume();
  impl_->pool->Resume();
  return true;
}
int Application::Run() {
  if (!impl_->Owner()) return 1;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->phase != AppPhase::kInitialized) return 1;
    impl_->phase = AppPhase::kRunning;
    impl_->in_run = true;
  }
  try {
    if (impl_->window) {
      impl_->last_frame = Clock::now();
      impl_->loop->Post([this] { impl_->PumpFrame(); });
    }
    impl_->loop->Run();
    if (impl_->loop->Stats().exceptions) impl_->exit_code = 1;
  } catch (...) {
    impl_->exit_code = 1;
  }
  impl_->in_run = false;
  Shutdown();
  return impl_->exit_code;
}
bool Application::OnShutdown(Task task) {
  if (!impl_->Owner() || !impl_->context || !task || Phase() == AppPhase::kShuttingDown)
    return false;
  impl_->teardown.push_back(std::move(task));
  return true;
}
void Application::Shutdown() {
  if (!impl_->Owner() || impl_->in_run) {
    RequestStop();
    return;
  }
  std::shared_ptr<EventLoop> loop;
  std::shared_ptr<ThreadPool> pool;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (impl_->phase == AppPhase::kStopped || impl_->phase == AppPhase::kShuttingDown) return;
    impl_->phase = AppPhase::kShuttingDown;
    impl_->stop_requested = true;
    loop = impl_->loop;
    pool = impl_->pool;
  }
  if (loop) {
    loop->Quit();
    impl_->last_loop_stats = loop->Stats();
  }
  if (pool) {
    pool->Shutdown(ThreadPool::StopMode::CancelPending);
    if (pool->Stats().exceptions) impl_->exit_code = 1;
  }
  // Components that own foreign runtimes/threads stop while their context is still valid.
  auto teardown = std::move(impl_->teardown);
  for (auto it = teardown.rbegin(); it != teardown.rend(); ++it) try {
      (*it)();
    } catch (...) {
      impl_->exit_code = 1;
    }
  teardown.clear();
  // No executing tasks now. Invalidate borrowed context before destroying referenced services.
  impl_->context.reset();
  impl_->frame_callback = {};
  impl_->window.reset();
  if (impl_->resources) impl_->resources->Close();
  impl_->resources.reset();
  impl_->files.reset();
  if (impl_->ledger) {
    const auto stats = impl_->ledger->Snapshot();
    ULTRA_LOG_INFO("app", "memory: peak=%llu B live=%llu B allocs=%llu frees=%llu rss=%llu B",
                   (unsigned long long)stats.peak_bytes, (unsigned long long)stats.allocated_bytes,
                   (unsigned long long)stats.alloc_count, (unsigned long long)stats.free_count,
                   (unsigned long long)stats.rss_bytes);
    if (impl_->ledger->HasLeaks()) {
      impl_->ledger->ReportLeaksToLog();
      impl_->exit_code = 2;
    }
  }
  impl_->ledger.reset();
  impl_->permissions.reset();
  impl_->backend.reset();
  impl_->capabilities.reset();
  if (impl_->signals) {
    ReleaseSignals();
    impl_->signals = false;
  }
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->pool.reset();
    impl_->loop.reset();
    impl_->phase = AppPhase::kStopped;
  }
}
}  // namespace ultra
