#include "ultra/application.hpp"
#include "ultra/log.hpp"
#include "ultra/runtime_abi.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <future>
#include <thread>
#include <stdexcept>
#include <csignal>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
using namespace ultra;
using namespace std::chrono_literals;
static int checks = 0, failures = 0;
#define CHECK(x)                                          \
  do {                                                    \
    ++checks;                                             \
    if (!(x)) {                                           \
      ++failures;                                         \
      std::fprintf(stderr, "FAIL %d %s\n", __LINE__, #x); \
    }                                                     \
  } while (0)
extern "C" int c_abi_test(void);
static ApplicationOptions Options() {
  ApplicationOptions o;
  o.app_id = "test.lifecycle";
  o.headless = true;
  o.worker_threads = 1;
  o.ucl_report_out = "";
  return o;
}
static void Permissions() {
  PermissionManager a("a.test"), b("b.test");
  auto shared = a.Policy();
  CHECK(a.Identity().instance != b.Identity().instance);
  for (const auto& c : CapabilityRegistry::Enumerate()) {
    CHECK(!a.Policy().IsGranted(c.permission));
    CHECK(a.Grant(c.permission) ==
          (c.supported ? PermissionDecision::kGranted : PermissionDecision::kUnsupported));
    CHECK(a.Policy().IsGranted(c.permission) == c.supported);
    a.Revoke(c.permission);
  }
  CHECK(a.Grant(static_cast<Permission>(255)) == PermissionDecision::kInvalid);
  Permission p;
  CHECK(!ParsePermission("Network", &p));
  CHECK(!ParsePermission("network\n", &p));
  CHECK(ParsePermission("local-network", &p));
  a.Grant(Permission::kNetwork);
  CHECK(shared.IsGranted(Permission::kNetwork));
  CHECK(!b.Policy().IsGranted(Permission::kNetwork));
  a.Revoke(Permission::kNetwork);
  CHECK(!shared.IsGranted(Permission::kNetwork));
  CHECK(!ApplicationIdentity::ValidId("../bad"));
  CHECK(!ApplicationIdentity::ValidId(std::string("valid\0bad", 9)));
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i)
    threads.emplace_back([shared]() mutable {
      for (int n = 0; n < 2000; ++n) {
        shared.Grant(Permission::kNetwork);
        shared.Check(Permission::kNetwork);
        shared.Deny(Permission::kNetwork);
      }
    });
  for (auto& t : threads) t.join();
  a.Revoke(Permission::kNetwork);
  CHECK(!a.Policy().IsGranted(Permission::kNetwork));
  auto audit = a.Audit();
  CHECK(audit.size() == 256);
  for (size_t i = 1; i < audit.size(); ++i) CHECK(audit[i].sequence > audit[i - 1].sequence);
}
static void Pools() {
  ThreadPool pool(1, 2);
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  CHECK(pool.Post([&] {
    entered.set_value();
    gate.wait();
  }));
  entered.get_future().wait();
  CHECK(pool.Post([] {}));
  CHECK(pool.Post([] {}, ThreadPool::Priority::High));
  CHECK(!pool.Post([] {}));
  pool.RequestStop(ThreadPool::StopMode::CancelPending);
  CHECK(pool.StopToken().Requested());
  CHECK(!pool.Post([] {}));
  release.set_value();
  pool.Shutdown();
  pool.WaitIdle();
  auto stats = pool.Stats();
  CHECK(stats.posted == 3 && stats.completed == 1 && stats.cancelled == 2 && stats.queued == 0 &&
        stats.workers == 0);
  ThreadPool self(1);
  std::atomic<bool> caught{false};
  self.Post([&] {
    try {
      self.WaitIdle();
    } catch (const std::logic_error&) {
      caught = true;
    }
    self.Shutdown();
  });
  self.WaitIdle();
  self.Shutdown();
  CHECK(caught);
  ThreadPool stress(4);
  std::atomic<int> ran{0};
  std::vector<std::thread> producers;
  for (int i = 0; i < 4; ++i)
    producers.emplace_back([&] {
      for (int j = 0; j < 5000; ++j) stress.Post([&] { ++ran; });
    });
  for (auto& t : producers) t.join();
  stress.Shutdown();
  CHECK(ran == 20000);
  CHECK(stress.Stats().completed == stress.Stats().posted);
}
static void Loops() {
  EventLoop loop(3);
  CHECK(!loop.Running());
  CHECK(!loop.Closed());
  int ran = 0;
  CHECK(loop.Post([&] { ++ran; }));
  CHECK(loop.PostDelayed([&] { ++ran; }, 1));
  CHECK(loop.PostDelayed([&] { loop.Quit(); }, 2));
  CHECK(!loop.Post([] {}));
  loop.Run();
  CHECK(ran == 2);
  CHECK(!loop.Running());
  CHECK(loop.Closed());
  CHECK(!loop.Post([] {}));
  std::function<bool(Task)> poster;
  {
    EventLoop l;
    poster = l.Poster();
    CHECK(poster([] {}));
  }
  CHECK(!poster([] {}));
  EventLoop hooks;
  int first = 0, second = 0;
  auto one = hooks.SetMicrotaskHook([&] {
    ++first;
    return 0;
  });
  auto two = hooks.SetMicrotaskHook([&] {
    ++second;
    return 0;
  });
  hooks.ClearMicrotaskHook(one);
  hooks.PostDelayed([&] { hooks.Quit(); }, 2);
  hooks.Run();
  CHECK(first == 0 && second > 0);
  hooks.ClearMicrotaskHook(two);
  EventLoop cancelled;
  auto timer = cancelled.Schedule([] { throw 1; }, 300000);
  CHECK(timer != 0);
  CHECK(cancelled.CancelTimer(timer));
  CHECK(!cancelled.CancelTimer(timer));
  auto start = std::chrono::steady_clock::now();
  cancelled.Run();
  CHECK(std::chrono::steady_clock::now() - start < 500ms);
  EventLoop churn(2);
  auto guard = churn.Schedule([] {}, 3600000);
  auto held = std::make_shared<int>(1);
  std::weak_ptr<int> lifetime = held;
  for (int i = 0; i < 20000; ++i) {
    auto id = churn.Schedule([held] {}, 1000 + i);
    if (!id || !churn.CancelTimer(id)) {
      CHECK(false);
      break;
    }
  }
  held.reset();
  CHECK(lifetime.expired());
  CHECK(churn.CancelTimer(guard));
  churn.Quit();
  CHECK(churn.Stats().cancelled == 20001);
  EventLoop captures;
  auto owned = std::make_shared<int>(1);
  std::weak_ptr<int> weak = owned;
  captures.PostDelayed([owned] {}, 30000);
  owned.reset();
  CHECK(!weak.expired());
  captures.Quit();
  CHECK(weak.expired());
}
static void FilesAndResources() {
  char tmp[] = "/tmp/ultra-phase2-files-XXXXXX";
  auto root = ::mkdtemp(tmp);
  CHECK(root);
  if (!root) return;
  PermissionPolicy policy("files.test"), other("files.other");
  auto files = std::make_shared<FileService>(root, policy);
  auto denied = std::make_shared<FileService>(root, other);
  std::string error;
  std::vector<uint8_t> bytes;
  CHECK(!files->Write("data", {1, 2, 3}, &error));
  policy.Grant(Permission::kFileSystemWrite);
  CHECK(files->Write("data", {1, 2, 3}, &error));
  CHECK(!files->Read("data", 10, &bytes, &error));
  policy.Grant(Permission::kFileSystemRead);
  CHECK(files->Read("data", 3, &bytes, &error) && bytes.size() == 3);
  CHECK(!files->Read("data", 2, &bytes, &error) && bytes.empty());
  CHECK(!denied->Read("data", 10, &bytes, &error));
  policy.Deny(Permission::kFileSystemWrite);
  CHECK(!files->Write("data", {9}, &error));
  CHECK(files->Read("data", 10, &bytes, &error) && bytes[0] == 1);
  for (auto path : {"../data", "/etc/passwd", "./data", "a//b", "a/../data", "a/", "a\\b"})
    CHECK(!files->Read(path, 4096, &bytes, &error));
  CHECK(!FileService::ValidPath(std::string("a\0b", 3)));
  std::string link = std::string(root) + "/link";
  CHECK(::symlink("data", link.c_str()) == 0);
  CHECK(!files->Read("link", 10, &bytes, &error));
  std::filesystem::create_directory(std::string(root) + "/nested");
  CHECK(::symlink("../", (std::string(root) + "/nested/out").c_str()) == 0);
  CHECK(!files->Read("nested/out/data", 10, &bytes, &error));
  int fd = ::open((std::string(root) + "/huge").c_str(), O_CREAT | O_WRONLY, 0600);
  CHECK(fd >= 0);
  if (fd >= 0) {
    CHECK(ftruncate(fd, 1024ll * 1024 * 1024) == 0);
    ::close(fd);
  }
  ResourceManager rm(8, files), rm2(8, denied);
  CHECK(!rm.LoadFile("huge").ok);
  auto r = rm.LoadFile("data");
  CHECK(r.ok);
  CHECK(!rm2.Get(r.id));
  auto lease = rm.Get(r.id);
  CHECK(lease && lease->bytes[1] == 2);
  CHECK(rm.Release(r.id));
  CHECK(!rm.Get(r.id));
  CHECK(rm.Stats().live_bytes == 3);
  CHECK(!rm.Register("too-big", std::vector<uint8_t>(6)).ok);
  lease.reset();
  CHECK(rm.Stats().live_bytes == 0);
  CHECK(rm.Register("good", std::vector<uint8_t>(8)).ok);
  rm.Close();
  CHECK(!rm.Register("closed", {}).ok);
  CHECK(!rm.LoadFile("data").ok);
  policy.Deny(Permission::kFileSystemRead);
  CHECK(!files->Read("data", 10, &bytes, &error));
  std::filesystem::remove_all(root);
}
// Lifecycle fault injection only, not a platform window implementation/proof.
struct FailingWindow : IAppWindow {
  static int alive;
  bool throws;
  explicit FailingWindow(bool t) : throws(t) { ++alive; }
  ~FailingWindow() { --alive; }
  bool Show() override {
    if (throws) throw std::runtime_error("injected Show failure");
    return false;
  }
  void Hide() override {}
  bool SetTitle(const std::string&) override { return false; }
  bool GetSize(uint32_t*, uint32_t*) const override { return false; }
  uint64_t NativeHandle() const override { return 0; }
  bool PresentRGB24(const uint8_t*, size_t, uint32_t, uint32_t) override { return false; }
  bool PumpEvents(std::vector<AppEvent>*) override { return false; }
};
int FailingWindow::alive = 0;
static void Lifecycle() {
  Application app;
  bool threw = false;
  try {
    app.Context();
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
  CHECK(app.Run() == 1);
  CHECK(app.Phase() == AppPhase::kCreated);
  auto o = Options();
  CHECK(app.Initialize(o));
  auto* context = &app.Context();
  CHECK(!app.Initialize(o));
  CHECK(context == &app.Context());
  app.Shutdown();
  app.Shutdown();
  CHECK(app.Phase() == AppPhase::kStopped);
  threw = false;
  try {
    app.Context();
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
  for (bool throwing : {false, true}) {
    auto bad = o;
    bad.headless = false;
    bad.windowed = true;
    bad.initial_grants = {Permission::kWindowCreation};
    bad.window_factory = [throwing] { return std::make_unique<FailingWindow>(throwing); };
    CHECK(!app.Initialize(bad));
    CHECK(app.Phase() == AppPhase::kFailed);
    CHECK(FailingWindow::alive == 0);
    CHECK(!app.Window());
    CHECK(app.Initialize(o));
    app.Shutdown();
  }
  auto bad = o;
  bad.initial_grants = {Permission::kCamera};
  CHECK(!app.Initialize(bad));
  CHECK(app.Initialize(o));
  std::atomic<bool> paused{false};
  std::atomic<bool> resume_ok{false};
  int ran = 0;
  app.Context().loop.Post([&] {
    CHECK(app.Suspend());
    CHECK(app.Phase() == AppPhase::kSuspended);
    paused = true;
  });
  app.Context().loop.Post([&] {
    ++ran;
    app.RequestStop();
  });
  std::thread resumer([&] {
    while (!paused.load()) std::this_thread::yield();
    std::this_thread::sleep_for(5ms);
    resume_ok = app.Resume();
  });
  CHECK(app.Run() == 0);
  resumer.join();
  CHECK(resume_ok && ran == 1);
  CHECK(!app.Resume());
  CHECK(app.Initialize(o));
  std::atomic<bool> busy{false}, done{false};
  auto token = app.Context().pool.StopToken();
  app.Context().pool.Post([&] {
    busy = true;
    while (!token.Requested()) std::this_thread::yield();
    done = true;
  });
  while (!busy) std::this_thread::yield();
  app.Context().loop.Post([&] { app.Shutdown(); });
  CHECK(app.Run() == 0);
  CHECK(done);
  Application a, b;
  o.memory_budget_bytes = 8;
  CHECK(a.Initialize(o));
  o.memory_budget_bytes = 64;
  CHECK(b.Initialize(o));
  auto la = a.Ledger(), lb = b.Ledger();
  void* pa = la->TrackAlloc(8, "a");
  void* pb = lb->TrackAlloc(64, "b");
  CHECK(pa && pb);
  CHECK(!la->TrackAlloc(1, "over-budget"));
  CHECK(la->Budget() == 8 && lb->Budget() == 64);
  la->TrackFree(pa, 0);
  lb->TrackFree(pb, 0);
  a.Context().permissions.Grant(Permission::kDeviceInfo);
  ucl::CapabilitySnapshot snapshot;
  CHECK(a.DeviceInfo(&snapshot));
  CHECK(!b.DeviceInfo(&snapshot));
  a.Shutdown();
  CHECK(b.Phase() == AppPhase::kInitialized);
  b.Shutdown();
  o = Options();
  for (int i = 0; i < 500; ++i) {
    CHECK(app.Initialize(o));
    app.Context().loop.Post([&] { app.RequestStop(); });
    CHECK(app.Run() == 0);
    CHECK(app.Phase() == AppPhase::kStopped);
  }
  // Signal handlers only store an atomic flag and are restored after both apps stop.
  struct sigaction before{}, after{};
  sigaction(SIGTERM, nullptr, &before);
  o.handle_signals = true;
  CHECK(a.Initialize(o));
  CHECK(b.Initialize(o));
  a.Context().loop.Post([] { raise(SIGTERM); });
  CHECK(a.Run() == 0);
  CHECK(b.Run() == 0);
  sigaction(SIGTERM, nullptr, &after);
  CHECK(before.sa_handler == after.sa_handler);
}
static void TeardownHooks() {
  Application app;
  auto o = Options();
  std::vector<int> order;
  CHECK(!app.OnShutdown([] {}));
  CHECK(app.Initialize(o));
  CHECK(app.OnShutdown([&] {
    CHECK(app.Phase() == AppPhase::kShuttingDown);
    CHECK(app.Context().pool.WorkerCount() == 0);
    order.push_back(1);
  }));
  CHECK(app.OnShutdown([&] {
    order.push_back(2);
    throw std::runtime_error("expected teardown failure");
  }));
  CHECK(app.OnShutdown([&] {
    order.push_back(3);
    CHECK(!app.OnShutdown([] {}));
    CHECK(!app.Initialize(o));
    app.Shutdown();
  }));
  app.Context().loop.Post([&] { app.RequestStop(); });
  CHECK(app.Run() == 1);
  CHECK((order == std::vector<int>{3, 2, 1}));
  CHECK(app.Initialize(o));
  app.Context().loop.Post([&] { app.RequestStop(); });
  CHECK(app.Run() == 0);
  CHECK(order.size() == 3);
}
struct BlockingCleanup {
  std::atomic<bool> entered{false}, release{false};
};
static void BlockCleanup(void* p) {
  auto& c = *static_cast<BlockingCleanup*>(p);
  c.entered = true;
  while (!c.release.load()) std::this_thread::yield();
}
static void AbiConcurrency() {
  ultra_runtime_options options{};
  options.struct_size = sizeof options;
  options.abi_version = ULTRA_RUNTIME_ABI_VERSION;
  options.app_id = "abi.concurrent";
  options.app_id_size = 14;
  options.workers = 1;
  ultra_runtime_handle handle = 0;
  CHECK(ultra_runtime_create(&options, &handle) == ULTRA_OK);
  CHECK(ultra_runtime_initialize(handle) == ULTRA_OK);
  BlockingCleanup cleanup;
  CHECK(ultra_runtime_post(handle, [](void*) {}, &cleanup, BlockCleanup) == ULTRA_OK);
  std::atomic<int> stop_status{-1}, wrong_thread{-1};
  std::thread stopper([&] {
    wrong_thread = ultra_runtime_initialize(handle);
    stop_status = ultra_runtime_request_stop(handle);
  });
  while (!cleanup.entered.load()) std::this_thread::yield();
  CHECK(wrong_thread == ULTRA_WRONG_THREAD);
  CHECK(ultra_runtime_destroy(handle) == ULTRA_INVALID_STATE);
  cleanup.release = true;
  stopper.join();
  CHECK(stop_status == ULTRA_OK);
  CHECK(ultra_runtime_destroy(handle) == ULTRA_OK);
  CHECK(ultra_runtime_request_stop(handle) == ULTRA_INVALID_HANDLE);
  CHECK(ultra_runtime_create(&options, &handle) == ULTRA_OK);
  CHECK(ultra_runtime_initialize(handle) == ULTRA_OK);
  CHECK(ultra_runtime_post(
            handle, [](void*) {}, nullptr, [](void*) { throw std::runtime_error("cleanup"); }) ==
        ULTRA_OK);
  int32_t result = 0;
  CHECK(ultra_runtime_run(handle, &result) == ULTRA_OK && result == 1);
  CHECK(ultra_runtime_destroy(handle) == ULTRA_INTERNAL_ERROR);
  CHECK(ultra_runtime_destroy(handle) == ULTRA_INVALID_HANDLE);
}
static void Memory() {
  MemoryLedger ledger;
  ledger.SetBudget(1024);
  std::vector<std::thread> workers;
  std::atomic<bool> exceeded{false};
  for (int i = 0; i < 8; ++i)
    workers.emplace_back([&] {
      for (int n = 0; n < 2000; ++n) {
        void* p = ledger.TrackAlloc(128, "stress");
        if (ledger.Snapshot().allocated_bytes > 1024) exceeded = true;
        if (p) ledger.TrackFree(p, 0);
      }
    });
  for (auto& t : workers) t.join();
  CHECK(!exceeded);
  CHECK(ledger.LiveAllocations() == 0);
  CHECK(!ledger.HasLeaks());
  CHECK(ledger.Snapshot().peak_bytes <= 1024);
  CHECK(!ledger.TrackAlloc(SIZE_MAX, "overflow"));
}
int main() {
  SetLogLevel(LogLevel::Error);
  Permissions();
  Pools();
  Loops();
  FilesAndResources();
  Lifecycle();
  TeardownHooks();
  AbiConcurrency();
  Memory();
  failures += c_abi_test();
  std::fprintf(stderr,
               "runtime_tests: %d checks plus C ABI, %d failures; 500 restart cycles, 20000 "
               "concurrent tasks\n",
               checks, failures);
  return failures ? 1 : 0;
}
