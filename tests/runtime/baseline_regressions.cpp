#include "ultra/application.hpp"
#include "ultra/permissions.hpp"
#include "ultra/log.hpp"
#include <cstdio>
int main() {
  ultra::SetLogLevel(ultra::LogLevel::Error);
  int failures = 0;
  auto check = [&](bool ok, const char* name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    failures += !ok;
  };
  ultra::PermissionPolicy p;
  p.Grant(ultra::Permission::kCameraMic);
  check(!p.IsGranted(ultra::Permission::kCameraMic), "unsupported capability cannot be granted");
  ultra::EventLoop l;
  check(!l.Running(), "new event loop is not running");
  ultra::ThreadPool pool(1);
  pool.Shutdown();
  pool.Post([] {});
  check(pool.Stats().posted == 0, "stopped pool rejects work");
  ultra::Application app;
  ultra::ApplicationOptions o;
  o.headless = true;
  o.worker_threads = 1;
  o.ucl_report_out = "/dev/null";
  check(app.Initialize(o), "initialization succeeds");
  check(!app.Initialize(o), "duplicate initialization is rejected without replacing components");
  app.Shutdown();
  return failures ? 1 : 0;
}
