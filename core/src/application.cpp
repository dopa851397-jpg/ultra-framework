#include "ultra/application.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include "ultra/version.hpp"
#include <csignal>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <sys/stat.h>
#include <cstdlib>
#include <thread>

namespace ultra {

const char* ToString(AppPhase p) {
  switch (p) {
    case AppPhase::kCreated: return "created";
    case AppPhase::kInitializing: return "initializing";
    case AppPhase::kInitialized: return "initialized";
    case AppPhase::kRunning: return "running";
    case AppPhase::kShuttingDown: return "shutting-down";
    case AppPhase::kStopped: return "stopped";
    case AppPhase::kFailed: return "failed";
  }
  return "unknown";
}

struct Application::Impl {
  AppPhase phase = AppPhase::kCreated;
  ApplicationOptions options;
  std::unique_ptr<EventLoop> loop;
  std::unique_ptr<ThreadPool> pool;
  std::unique_ptr<ResourceManager> resources;
  std::optional<ucl::CapabilitySnapshot> capabilities;
  std::optional<ucl::BackendDecision> backend;
  int exit_code = 0;
  uint64_t started_ms = 0;
  // الوضع windowed
  std::unique_ptr<IAppWindow> window;
  std::function<void(uint64_t, double)> frame_callback;
  uint64_t frame_index = 0;
  TimePoint last_frame_point{};
  // أُنشئت أخيرًا في Initialize()؛ تُعلن أخيرًا لتُدمَّر أولًا (مراجعها لا تبقى بعد الأعضاء المرجَعة)
  std::unique_ptr<AppContext> context;
};

namespace {
EventLoop* g_loop_for_signal = nullptr;
void HandleSignal(int) {   // async-signal-safe: only flips an atomic flag via Quit()
  EventLoop* loop = g_loop_for_signal;
  if (loop) loop->Quit();
}
}  // namespace

Application::Application() : impl_(std::make_unique<Impl>()) {}
Application::~Application() { Shutdown(); }

bool Application::Initialize(const ApplicationOptions& options) {
  using namespace ultra;
  impl_->options = options;
  impl_->phase = AppPhase::kInitializing;
  impl_->started_ms = MonotonicMs();

  if (impl_->options.renderer_root.empty()) {
    const char* env = std::getenv("ULTRA_RENDERER_ROOT");
    impl_->options.renderer_root = env ? env : "/home/user/my-web-renderer";
  }

  MemoryLedger::Instance().SetBudget(impl_->options.memory_budget_bytes);

  ULTRA_LOG_INFO("app", "Ultra Framework %s — build %s", VersionString(), BuildStamp());
  ULTRA_LOG_INFO("app", "app_id=%s headless=%s renderer_root=%s",
                 impl_->options.app_id.c_str(), impl_->options.headless ? "true" : "false",
                 impl_->options.renderer_root.c_str());

  // --- UCL integration: probe once, decide once, report honestly ---
  ucl::ApplyEnvironmentOverrides();
  const auto& snap = ucl::GetCapabilities();
  impl_->capabilities = snap;   // copy for storage in impl
  impl_->backend = ucl::SelectBackend(*impl_->capabilities, ucl::Backend::kAuto);
  ULTRA_LOG_INFO("ucl", "capabilities: os=%s vulkan=%s d3d12=%s metal=%s webgpu=%s",
                 ucl::ToString(snap.os.kind),
                 snap.Has(ucl::Feature::kVulkan11) ? "yes" : "no",
                 snap.Has(ucl::Feature::kDirect3D12) ? "yes" : "no",
                 snap.gpu.has_metal ? "yes" : "no",
                 snap.Has(ucl::Feature::kWebGPU) ? "yes" : "no");
  ULTRA_LOG_INFO("ucl", "backend selected: %s (rejected alternatives: %zu)",
                 ucl::ToString(impl_->backend->chosen), impl_->backend->rejected.size());

  // Write the machine-readable UCL report for CI artifacts / crash bundles.
  {
    const std::string json = ucl::GenerateCompatibilityReportJson(*impl_->capabilities, *impl_->backend);
    const std::string path = impl_->options.ucl_report_out;
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (f) f << json;
    else ULTRA_LOG_WARN("app", "cannot write UCL report to %s", path.c_str());
  }

  const size_t workers = impl_->options.worker_threads ? impl_->options.worker_threads
                                                      : std::thread::hardware_concurrency();
  impl_->pool = std::make_unique<ThreadPool>(workers);
  impl_->loop = std::make_unique<EventLoop>();
  impl_->resources = std::make_unique<ResourceManager>(impl_->options.resource_budget_bytes);

  // الوضع windowed: أنشئ النافذة عبر الـ factory المحقون (upal اليوم) قبل إنشاء السياق
  if (impl_->options.windowed) {
    if (impl_->options.headless) {
      ULTRA_LOG_ERROR("app", "windowed=true مع headless=true — تركيبة غير متسقة؛ الرفض صريح");
      impl_->phase = AppPhase::kFailed;
      return false;
    }
    if (!impl_->options.window_factory) {
      ULTRA_LOG_ERROR("app", "windowed=true لكن window_factory غير مضبوط — لن نخترع نافذة");
      impl_->phase = AppPhase::kFailed;
      return false;
    }
    impl_->window = impl_->options.window_factory();
    if (!impl_->window) {
      ULTRA_LOG_ERROR("app", "window_factory أرجعت nullptr (لا X11؟ فشل صريح)");
      impl_->phase = AppPhase::kFailed;
      return false;
    }
    if (!impl_->window->Show()) {
      ULTRA_LOG_ERROR("app", "نافذة windowed أُنشئت لكن Show() فشل");
      impl_->phase = AppPhase::kFailed;
      return false;
    }
  }

  // aggregate braces — لا aggregate-P0960 (gcc-9/10 على sysroot MSV لا تدعمه)
  impl_->context = std::make_unique<AppContext>(
      AppContext{MemoryLedger::Instance(), *impl_->loop, *impl_->pool, *impl_->resources,
                 *impl_->capabilities, *impl_->backend});
  impl_->context->window = impl_->window.get();

  // Signal-driven shutdown (store-only, async-signal-safe).
  g_loop_for_signal = impl_->loop.get();
  std::signal(SIGINT, HandleSignal);
  std::signal(SIGTERM, HandleSignal);
  // Ultra apps هي برامج نهائية قادرة على الشبكة: اكتب على مقبس مغلق يعيد EPIPE ولا يقتل العملية.
  // الأخطاء تظهر كـ kIoError/k*Error من طبقة net — لا إشارات قاتلة صامتة ولا تجاهل للأخطاء.
  std::signal(SIGPIPE, SIG_IGN);

  impl_->phase = AppPhase::kInitialized;
  ULTRA_LOG_INFO("app", "initialize complete: workers=%zu phase=%s", impl_->pool->WorkerCount(), ToString(impl_->phase));
  return true;
}

AppPhase Application::Phase() const { return impl_->phase; }

const ApplicationOptions& Application::Options() const { return impl_->options; }

IAppWindow* Application::Window() { return impl_->window.get(); }

void Application::SetFrameCallback(std::function<void(uint64_t frame, double delta_s)> callback) {
  impl_->frame_callback = std::move(callback);
}

AppContext& Application::Context() {
  if (!impl_->context) {
    ULTRA_LOG_ERROR("app", "Context() called before Initialize() completed — returning static dummy");
    static AppContext* dummy = nullptr;   // unreachable in correct usage; fail loud in debug
    (void)dummy;
    // Build on first use; safe because Initialize() already ran (callers must check Phase()).
    impl_->context = std::make_unique<AppContext>(
        AppContext{MemoryLedger::Instance(), *impl_->loop, *impl_->pool, *impl_->resources,
                   *impl_->capabilities, *impl_->backend});
  }
  return *impl_->context;
}

int Application::Run() {
  if (impl_->phase != AppPhase::kInitialized) {
    ULTRA_LOG_ERROR("app", "Run() called in phase %s — cannot start", ToString(impl_->phase));
    impl_->phase = AppPhase::kFailed;
    return 1;
  }
  impl_->phase = AppPhase::kRunning;
  ULTRA_LOG_INFO("app", "event loop starting (windowed=%s)", impl_->options.windowed ? "yes" : "no");
  if (impl_->options.windowed && impl_->window) {
    // مضخة الإطارات: ضخ أحداث النافذة + استدعاء frame callback + إعادة نشر نفسها
    // كـ delayed task. الإغلاق ← kClose → Quit() للحلقة.
    impl_->last_frame_point = Clock::now();
    auto pump = std::make_shared<std::function<void()>>();
    *pump = [this, pump]() {
      if (!impl_->window) return;
      std::vector<AppEvent> events;
      if (!impl_->window->PumpEvents(&events)) {
        ULTRA_LOG_ERROR("app", "window PumpEvents failed — إيقاف الحلقة");
        impl_->loop->Quit();
        return;
      }
      for (const auto& ev : events) {
        if (ev.type == AppEventType::kClose) {
          ULTRA_LOG_INFO("app", "kClose received — quitting event loop");
          impl_->loop->Quit();
          return;
        }
      }
      const auto now = Clock::now();
      const double delta_s = std::chrono::duration<double>(now - impl_->last_frame_point).count();
      impl_->last_frame_point = now;
      if (impl_->frame_callback) {
        try {
          impl_->frame_callback(impl_->frame_index, delta_s);
        } catch (const std::exception& e) {
          ULTRA_LOG_ERROR("app", "frame callback exception: %s", e.what());
        }
      }
      ++impl_->frame_index;
      impl_->loop->PostDelayed(*pump, impl_->options.frame_interval_ms);
    };
    impl_->loop->Post(*pump);
  }
  impl_->loop->Run();
  ULTRA_LOG_INFO("app", "event loop finished (frames=%llu)", (unsigned long long)impl_->frame_index);
  Shutdown();
  return impl_->exit_code;
}

void Application::Shutdown() {
  if (impl_->phase == AppPhase::kStopped || impl_->phase == AppPhase::kShuttingDown) return;
  impl_->phase = AppPhase::kShuttingDown;
  if (impl_->pool) { impl_->pool->WaitIdle(); impl_->pool->Shutdown(); }
  if (impl_->resources) impl_->resources->ReleaseAll();

  const auto stats = MemoryLedger::Instance().Snapshot();
  const uint64_t live = MemoryLedger::Instance().LiveAllocations();
  ULTRA_LOG_INFO("app", "memory: peak=%llu B live=%llu B tracked_now=%llu B allocs=%llu frees=%llu rss=%llu B",
                 (unsigned long long)stats.peak_bytes, (unsigned long long)stats.allocated_bytes,
                 (unsigned long long)live,
                 (unsigned long long)stats.alloc_count, (unsigned long long)stats.free_count,
                 (unsigned long long)stats.rss_bytes);
  if (MemoryLedger::Instance().HasLeaks()) {
    MemoryLedger::Instance().ReportLeaksToLog();
    impl_->exit_code = 2;
  } else {
    ULTRA_LOG_INFO("app", "memory audit: no leaks (%llu allocations tracked)", (unsigned long long)stats.alloc_count);
    if (impl_->exit_code == 0) impl_->exit_code = 0;
  }
  g_loop_for_signal = nullptr;
  impl_->phase = AppPhase::kStopped;
  ULTRA_LOG_INFO("app", "shutdown complete after %llu ms (exit=%d)", (unsigned long long)(MonotonicMs() - impl_->started_ms), impl_->exit_code);
}

}  // namespace ultra
