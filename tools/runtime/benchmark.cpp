#include "ultra/application.hpp"
#include "ultra/log.hpp"
#include <chrono>
#include <cstdio>
#include <atomic>
using namespace ultra;
template <class F>
double measure(F f) {
  auto s = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count();
}
int main() {
  SetLogLevel(LogLevel::Error);
  volatile unsigned long sink = 0;
  double res = measure([&] {
    ResourceManager r(128 * 1024 * 1024);
    for (int i = 0; i < 10000; i++)
      if (!r.Register("item", std::vector<uint8_t>(64)).ok) std::abort();
    sink = r.Stats().live_bytes;
    r.ReleaseAll();
  });
  double loop = measure([&] {
    EventLoop l;
    for (int i = 0; i < 100000; i++) l.Post([&] { sink = sink + 1; });
    l.SetMaxTurns(100002);
    l.Post([&] { l.Quit(); });
    l.Run();
  });
  double pool = measure([&] {
    ThreadPool p(2);
    std::atomic<unsigned> n{0};
    for (int i = 0; i < 100000; i++) p.Post([&] { n++; });
    p.WaitIdle();
    if (n != 100000) std::abort();
  });
  double mem = measure([&] {
    for (int i = 0; i < 100000; i++) {
      void* p = MemoryLedger::Instance().TrackAlloc(64, "bench");
      if (!p) std::abort();
      MemoryLedger::Instance().TrackFree(p, 0);
    }
  });
  ApplicationOptions o;
  o.headless = true;
  o.worker_threads = 1;
  o.ucl_report_out = "/dev/null";
  {
    Application a;
    if (!a.Initialize(o)) std::abort();
    a.Shutdown();
  }
  double life = measure([&] {
    for (int i = 0; i < 100; i++) {
      Application a;
      if (!a.Initialize(o)) std::abort();
      a.Context().loop.Post([&] { a.Context().loop.Quit(); });
      if (a.Run()) std::abort();
    }
  });
  printf(
      "{\"resources_10000_ms\":%.3f,\"loop_100000_ms\":%.3f,\"pool_100000_ms\":%.3f,\"alloc_100000_"
      "ms\":%.3f,\"lifecycle_100_ms\":%.3f,\"rss_bytes\":%llu}\n",
      res, loop, pool, mem, life, (unsigned long long)ProcessRssBytes());
}
