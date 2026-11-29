// Ultra Native Core unit tests — no framework, exits non-zero on failure.
#include "ultra/application.hpp"
#include "ultra/event_loop.hpp"
#include "ultra/memory.hpp"
#include "ultra/permissions.hpp"
#include "ultra/resource_manager.hpp"
#include "ultra/thread_pool.hpp"
#include "ultra/time.hpp"
#include "ultra/version.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace ultra;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, msg); ++g_fail; } \
  } while (0)

static void TestPermissionPolicy() {
  PermissionPolicy p;  // deny by default — لا صلاحيات ضمنية
  CHECK(!p.IsGranted(Permission::kNetwork), "default: network denied");
  CHECK(!p.IsGranted(Permission::kNotifications), "default: notifications denied");
  CHECK(!p.IsGranted(Permission::kClipboard), "default: clipboard denied");
  CHECK(!p.IsGranted(Permission::kCameraMic), "default: camera-mic denied");
  CHECK(!p.IsGranted(Permission::kGeolocation), "default: geolocation denied");
  CHECK(!p.IsGranted(Permission::kGpu), "default: gpu denied");
  CHECK(!p.IsGranted(Permission::kFileSystemRead), "default: filesystem-read denied");
  p.Grant(Permission::kNetwork);
  CHECK(p.IsGranted(Permission::kNetwork), "grant network takes effect");
  p.Deny(Permission::kNetwork);
  CHECK(!p.IsGranted(Permission::kNetwork), "deny revokes network");
  p.Grant(Permission::kNetwork);
  p.Grant(Permission::kClipboard);
  const std::string d = p.Describe();
  CHECK(d.find("network=grant") != std::string::npos, "describe shows network=grant");
  CHECK(d.find("notifications=deny") != std::string::npos, "describe shows notifications=deny");
  CHECK(std::string(PermissionName(Permission::kGeolocation)) == "geolocation", "PermissionName stable");
}

static void TestVersionString() {
  CHECK(std::strlen(VersionString()) > 0, "version string non-empty");
  CHECK(std::strstr(VersionString(), "0.1.0") != nullptr, "version string is 0.1.0");
}

// -- Memory ledger accounting (real allocations through TrackingAllocator) --
static void TestMemoryLedger() {
  MemoryLedger& L = MemoryLedger::Instance();
  const uint64_t before = L.Snapshot().alloc_count;
  {
    std::vector<uint8_t, TrackingAllocator<uint8_t>> buf;
    buf.resize(4096, 0xAB);
    buf[0] = 1;
    CHECK(L.Snapshot().allocated_bytes >= 4096, "ledger charges tracked vector");
  }
  const uint64_t live = L.LiveAllocations();
  CHECK(live == 0, "ledger returns to zero tracked allocations after scope exit");
  CHECK(L.Snapshot().alloc_count > before, "alloc_count incremented");
  const uint64_t peak = L.Snapshot().peak_bytes;
  CHECK(peak >= 4096, "peak recorded at least the tracked allocation");
}

// -- Thread pool: every posted task runs exactly once --
static void TestThreadPool() {
  ThreadPool pool(2);
  std::atomic<int> counter{0};
  for (int i = 0; i < 100; ++i) pool.Post([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
  pool.WaitIdle();
  CHECK(counter.load() == 100, "thread pool executed 100/100 tasks");
  const auto s = pool.Stats();
  CHECK(s.completed == 100, "pool stats completed == 100");
  pool.Shutdown();
}

// -- Event loop: immediate + delayed tasks, deterministic drain --
static void TestEventLoop() {
  EventLoop loop;
  std::vector<std::string> order;
  loop.Post([&order] { order.push_back("a"); });
  loop.PostDelayed([&order] { order.push_back("timer"); }, 5);
  loop.Post([&order] { order.push_back("b"); });
  loop.PostDelayed([&order, &loop] { order.push_back("quit"); loop.Quit(); }, 20);
  loop.Run();
  const std::string joined = order.empty() ? "" : [&] { std::string s; for (auto& x : order) { s += x; s += ','; } return s; }();
  std::fprintf(stderr, "[loop order] %s\n", joined.c_str());
  CHECK(order.size() >= 3, "loop executed immediate + timer tasks");
  CHECK(order.front() == "a", "first task is 'a'");
  const auto s = loop.Stats();
  CHECK(s.timers_fired >= 1, "at least one timer fired");
}

// -- Resource manager: budget enforcement and release --
static void TestResourceManager() {
  ResourceManager rm(1024);   // 1 KB budget on purpose
  std::vector<uint8_t> big(2048, 0x7F);
  const auto rejected = rm.Register("too-big.bin", std::move(big));
  CHECK(!rejected.ok, "over-budget registration rejected");
  std::vector<uint8_t> small(512, 0x42);
  const auto ok = rm.Register("ok.bin", std::move(small));
  CHECK(ok.ok, "in-budget registration accepted");
  const Resource* r = rm.Get(ok.id);
  CHECK(r && r->bytes.size() == 512 && r->bytes[0] == 0x42, "registered bytes are retrievable");
  CHECK(rm.Release(ok.id), "release by id works");
  CHECK(rm.Get(ok.id) == nullptr, "released resource is gone");
  CHECK(rm.Stats().total_rejections == 1, "rejection counted in stats");
}

// -- Application lifecycle incl. UCL probe inside the core --
static void TestApplication() {
  Application app;
  ApplicationOptions opts;
  opts.app_id = "ultra.core.test";
  opts.headless = true;
  opts.frame_out = "/tmp/ultra-core-test-unused.ppm";
  opts.report_out = "/tmp/ultra-core-test-report.json";
  opts.ucl_report_out = "/tmp/ultra-core-test-ucl.json";
  CHECK(app.Initialize(opts), "application initializes headless");
  CHECK(app.Phase() == AppPhase::kInitialized, "phase == initialized");
  auto& ctx = app.Context();
  CHECK(ctx.capabilities.os.kind != ucl::OsKind::kUnknown, "UCL probe produced a known OS kind");
  CHECK(ucl::ToString(ctx.backend.chosen) != nullptr, "backend decision name present");
  bool ran = false;
  ctx.loop.Post([&ran] { ran = true; });
  ctx.loop.PostDelayed([&ctx] { ctx.loop.Quit(); }, 5);
  const int rc = app.Run();
  CHECK(ran, "task posted to the loop ran");
  CHECK(rc == 0, "no leaks on shutdown (exit 0)");
  CHECK(app.Phase() == AppPhase::kStopped, "phase == stopped after Run()");
  // UCL report must have been written
  FILE* f = std::fopen("/tmp/ultra-core-test-ucl.json", "rb");
  CHECK(f != nullptr, "UCL report file written by core");
  if (f) {
    char buf[4096];
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = '\0';
    CHECK(std::strstr(buf, "\"chosen\"") != nullptr, "UCL report contains backend choice");
    std::fclose(f);
  }
}

int main() {
  TestVersionString();
  TestPermissionPolicy();
  TestMemoryLedger();
  TestThreadPool();
  TestEventLoop();
  TestResourceManager();
  TestApplication();
  if (g_fail == 0) { std::fprintf(stderr, "ALL CORE TESTS PASSED\n"); return 0; }
  std::fprintf(stderr, "%d CORE TEST(S) FAILED\n", g_fail);
  return 1;
}
