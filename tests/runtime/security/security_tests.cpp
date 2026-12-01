#include "ultra/application.hpp"
#include "ultra/log.hpp"
#include "ultra/net/cors.hpp"
#include "ultra/webrt/webrt.hpp"
#include "fixture.hpp"
#include <atomic>
#include <chrono>
#include <thread>
#include <fstream>
using namespace ultra;
using namespace ultra::net;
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
static std::shared_ptr<NetworkPolicy> Network(const std::string& id = "security.test") {
  auto p = std::make_shared<NetworkPolicy>();
  p->permissions = PermissionPolicy(id);
  p->permissions.Grant(Permission::kNetwork);
  p->permissions.Grant(Permission::kLocalNetwork);
  return p;
}
static HttpRequest Request(const std::string& url, std::shared_ptr<const NetworkPolicy> p) {
  HttpRequest r;
  r.url = url;
  r.policy = std::move(p);
  r.timeout_ms = 3000;
  return r;
}
static void Parsers() {
  Origin origin, other;
  CHECK(Origin::Parse("HTTPS://Example.COM:443", &origin));
  CHECK(origin.Serialize() == "https://example.com");
  CHECK(Origin::Parse("https://example.com", &other) && origin.Same(other));
  CHECK(Origin::Parse("https://example.com:444", &other) && !origin.Same(other));
  for (auto text :
       {"", "null", "https://user@host", "https://host/", "https://host?x", "https://host#x",
        "https://host,https://other", "https://[abc]", "https://a\r\nb", "file://host"})
    CHECK(!Origin::Parse(text, &other));
  CHECK(Origin::Parse("null", &other, true) && other.opaque);
  CHECK(!other.Same(other));
  for (auto url :
       {"http://127.1/", "http://2130706433/", "http://0177.0.0.1/", "http://0x7f000001/",
        "http://a\\b/", "http://[xyz]/", "http://a..b/", "http://-bad.test/", "http://é.test/"}) {
    Url u;
    std::string error;
    CHECK(!ParseUrl(url, &u, &error));
  }
  for (auto ip : {"127.0.0.1", "0.0.0.0", "10.0.1.2", "172.16.0.1", "192.168.1.1",
                  "169.254.169.254", "100.64.1.1", "::1", "::", "::ffff:127.0.0.1", "fc00::1",
                  "fe80::1", "ff02::1", "2002:7f00:1::", "invalid"})
    CHECK(IsLocalAddress(ip));
  CHECK(!IsLocalAddress("8.8.8.8"));
  CHECK(!IsLocalAddress("2001:4860:4860::8888"));
  CHECK(!CorsAllowOrigin("https://example.com", "HTTPS://EXAMPLE.COM", false));
  CHECK(!CorsAllowOrigin("https://example.com", "*", true));
  CHECK(CorsSimpleRequest(HttpMethod::kGet, {{"Accept", "text/plain"}}));
  CHECK(!CorsSimpleRequest(HttpMethod::kGet, {{"Accept", "text/(plain)"}}));
  CHECK(!CorsSimpleRequest(HttpMethod::kPost, {{"Content-Type", "application/json"}}));
  for (auto name : {"Origin", "Cookie", "Host", "Content-Length", "Transfer-Encoding",
                    "Sec-Fetch-Mode", "Proxy-Authorization", "Access-Control-Request-Method"})
    CHECK(!ValidateFetchHeaders({{name, "x"}}));
  CHECK(!ValidateFetchHeaders({{"X-Test", "bad\r\nHeader: 1"}}));
  CHECK(!ValidateFetchHeaders({{"Bad Name", "x"}}));
  CHECK(!ValidateFetchHeaders({{"X-Test", std::string("a\0b", 3)}}));
  HttpResponse parsed;
  std::string error;
  CHECK(!ParseResponseHead("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n",
                           &parsed, &error));
  CHECK(!ParseResponseHead("HTTP/1.1 200 OK\r\n: value\r\n\r\n", &parsed, &error));
  auto filtered = CorsVisibleHeaders({{"x-secret", "x"},
                                      {"x-visible", "v"},
                                      {"set-cookie", "hidden"},
                                      {"access-control-expose-headers", "x-*"}},
                                     false);
  CHECK(filtered.empty());
}
static void NetworkAndCors(Fixture& fx) {
  auto policy = Network();
  auto base = UrlOf(fx, "http");
  CorsClient client("https://app.test");
  HttpRequest none;
  none.url = base + "/get";
  CHECK(ExecuteRequest(none).error == NetError::kPermissionDenied);
  auto only_net = std::make_shared<NetworkPolicy>();
  only_net->permissions.Grant(Permission::kNetwork);
  for (auto host : {"127.0.0.1", "localhost", "[::ffff:127.0.0.1]"})
    CHECK(ExecuteRequest(
              Request("http://" + std::string(host) + ":" + std::to_string(fx.http_port) + "/get",
                      only_net))
              .error == NetError::kPermissionDenied);
  CHECK(!ResolveHost("localhost", only_net).ok);
  auto r = Request(base + "/p2/ok", policy);
  auto response = client.Fetch(r);
  CHECK(response.error == NetError::kNone && response.body == "phase2-ok");
  auto visible = CorsVisibleHeaders(response.headers, false);
  bool shown = false, hidden = false;
  for (auto& h : visible) {
    shown |= h.first == "x-visible";
    hidden |= h.first == "x-secret";
  }
  CHECK(shown && !hidden);
  CHECK(client.Fetch(Request(base + "/p2/no-cors", policy)).error == NetError::kCors);
  CorsClient same(base);
  CHECK(same.Fetch(Request(base + "/p2/no-cors", policy)).error == NetError::kNone);
  CorsClient invalid("null");
  CHECK(invalid.Fetch(r).error == NetError::kCors);
  CorsClient opaque("null", true);
  CHECK(opaque.Fetch(Request(base + "/cors-null", policy)).error == NetError::kNone);
  CHECK(client.Fetch(Request(base + "/p2/wildcard-creds", policy), Credentials::Include).error ==
        NetError::kCors);
  CHECK(client.Fetch(Request(base + "/p2/ok", policy), Credentials::Include).error ==
        NetError::kNone);
  for (auto path : {"/p2/no-acac", "/p2/star-creds", "/p2/substr", "/p2/lower-method"}) {
    auto q = Request(base + path, policy);
    q.method = HttpMethod::kPut;
    q.headers = {{"X-Probe", "1"}};
    CHECK(client.Fetch(q, Credentials::Include).error == NetError::kCors);
  }
  auto q = Request(base + "/p2/auth-star", policy);
  q.method = HttpMethod::kPut;
  q.headers = {{"Authorization", "disposable-test-value"}};
  CHECK(client.Fetch(q, Credentials::Omit).error == NetError::kCors);
  q = Request(base + "/p2/cache", policy);
  q.method = HttpMethod::kPut;
  q.headers = {{"X-Probe", "1"}};
  auto before = client.Stats();
  CHECK(client.Fetch(q).error == NetError::kNone);
  CHECK(client.Fetch(q).error == NetError::kNone);
  CHECK(client.Stats().preflights == before.preflights + 1 &&
        client.Stats().cache_hits == before.cache_hits + 1);
  CorsClient isolated("https://other.test");
  CHECK(isolated.Fetch(q).error == NetError::kNone && isolated.Stats().preflights == 1);
  auto rev = client.Stats().preflights;
  policy->permissions.Deny(Permission::kNetwork);
  CHECK(client.Fetch(q).error == NetError::kPermissionDenied);
  policy->permissions.Grant(Permission::kNetwork);
  CHECK(client.Fetch(q).error == NetError::kNone);
  CHECK(client.Stats().preflights == rev + 1);
  for (auto path : {"/p2/vary-star", "/p2/bad-age", "/p2/zero-age"}) {
    q.url = base + path;
    auto pre = client.Stats().preflights;
    CHECK(client.Fetch(q).error == NetError::kNone);
    CHECK(client.Fetch(q).error == NetError::kNone);
    CHECK(client.Stats().preflights == pre + 2);
  }
  CHECK(client.Fetch(Request(base + "/p2/redirect-no-cors", policy)).error == NetError::kCors);
  auto counts = ExecuteRequest(Request(base + "/p2/counts", policy));
  CHECK(counts.body.find("GET /p2/must-not-hit") == std::string::npos);
  CHECK(counts.body.find("PUT /p2/no-acac") == std::string::npos);
  CHECK(client.Fetch(Request(base + "/p2/redirect-final-denied", policy)).error == NetError::kCors);
  q = Request(base + "/p2/redirect-peer", policy);
  q.headers = {{"Authorization", "ephemeral-redirect-test"}};
  policy->permissions.Grant(Permission::kCookies);
  response = client.Fetch(q, Credentials::Include, "test=1");
  CHECK(response.error == NetError::kNone && response.redirects == 1 &&
        response.body == "authorization=\ncookie=");
  auto injected = Request(base + "/p2/echo-origin", policy);
  injected.headers = {{"Origin", "https://evil.test"}};
  CHECK(client.Fetch(injected).error == NetError::kCors);
  injected.headers = {{"X-Test", "x\r\nInjected: yes"}};
  CHECK(client.Fetch(injected).error == NetError::kCors);
  injected.url = "http://not-a-real-name.invalid/";
  CHECK(ExecuteRequest(injected).error == NetError::kHttpError);  // rejected BEFORE DNS
  for (auto path :
       {"/p2/raw-status", "/p2/raw-length", "/p2/raw-te-cl", "/p2/raw-name", "/p2/raw-nul",
        "/p2/raw-fold", "/p2/raw-chunk", "/p2/raw-acao", "/p2/raw-limit"}) {
    auto bad = ExecuteRequest(Request(base + path, policy));
    CHECK(!bad.transport_ok &&
          (bad.error == NetError::kHttpError || bad.error == NetError::kTooLarge));
  }
  q = Request("https://localhost:" + std::to_string(fx.https_port) + "/p2/ok", policy);
  q.extra_ca_file = fx.ca_pem;
  CHECK(client.Fetch(q).error == NetError::kNone);
  q.url = "https://127.0.0.1:" + std::to_string(fx.https_port) + "/p2/ok";
  CHECK(client.Fetch(q).error == NetError::kNone);  // real IP SAN, not SSL_set1_host(IP)
  q.extra_ca_file.clear();
  CHECK(client.Fetch(q).error == NetError::kCertVerifyError);
  q.extra_ca_file = fx.ca_pem;
  q.url = "https://localhost:" + std::to_string(fx.https_wrong_port) + "/p2/ok";
  CHECK(client.Fetch(q).error == NetError::kCertVerifyError);
  std::thread revoke([&] {
    std::this_thread::sleep_for(20ms);
    policy->permissions.Deny(Permission::kLocalNetwork);
  });
  auto start = std::chrono::steady_clock::now();
  auto stopped = client.Fetch(Request(base + "/p2/slow", policy));
  revoke.join();
  CHECK(stopped.error == NetError::kPermissionDenied);
  CHECK(std::chrono::steady_clock::now() - start < 400ms);
  policy->permissions.Grant(Permission::kLocalNetwork);
  {
    WebSocket ws;
    std::string error;
    CHECK(!ws.Connect(UrlOf(fx, "ws") + "/origin-required", 1000, &error, "", policy));
  }
  {
    WebSocket ws;
    std::string error;
    CHECK(ws.Connect(UrlOf(fx, "ws") + "/origin-required", 1000, &error, "", policy,
                     "https://app.test"));
    CHECK(ws.SendText("origin-bound", &error));
    WsMessage msg;
    CHECK(ws.Recv(1000, &msg, &error) && msg.payload == "origin-bound");
    ws.Close();
  }
  {
    WebSocket ws;
    std::string error;
    CHECK(!ws.Connect(UrlOf(fx, "ws") + "/bad-upgrade-token", 1000, &error, "", policy));
  }

  for (auto path : {"/bad-frame-utf8", "/bad-frame-length", "/bad-frame-close", "/bad-frame-mask",
                    "/bad-frame-eof"}) {
    WebSocket ws;
    std::string error;
    CHECK(ws.Connect(UrlOf(fx, "ws") + path, 1000, &error, "", policy));
    WsMessage message;
    CHECK(!ws.Recv(1000, &message, &error));
    CHECK(!ws.IsOpen());
  }
  std::vector<std::thread> workers;
  std::atomic<int> successes{0};
  for (int i = 0; i < 16; ++i)
    workers.emplace_back([&] {
      auto response = client.Fetch(Request(base + "/p2/ok", policy));
      successes += response.error == NetError::kNone;
    });
  for (auto& t : workers) t.join();
  CHECK(successes == 16);
}
static bool Eval(js::Context& ctx, const std::string& text, const std::string& expected = "true") {
  std::string out, error;
  bool ok = ctx.EvalScript(text, &out, &error);
  if (!ok) std::fprintf(stderr, "JS: %s\n", error.c_str());
  return ok && out == expected;
}
static void JavaScriptLifetime(Fixture& fx) {
  auto engine = js::Engine::Create(js::EngineKind::kQuickJS);
  auto ctx = engine->NewContext();
  EventLoop loop;
  auto rt = webrt::WebRuntime::Install(ctx.get(), loop);
  CHECK(rt != nullptr);
  CHECK(Eval(*ctx,
             "globalThis.denied=false;fetch('http://127.0.0.1:1').catch(()=>denied=true);true"));
  loop.Run();
  CHECK(Eval(*ctx, "denied"));
  CHECK(Eval(*ctx, "try{localStorage.setItem('x','y');false}catch(e){e.name==='SecurityError'}"));
  rt.reset();
  CHECK(Eval(*ctx, "__ultra_ls_len() === undefined && __ultra_timer_cancel(NaN) === undefined"));
  auto policy = Network();
  webrt::WebRuntimeOptions options;
  options.permissions = &policy->permissions;
  options.app_origin = "https://app.test";
  options.cors_policy = webrt::CorsPolicy::kOff;
  CHECK(!webrt::WebRuntime::Install(ctx.get(), loop, options));
  options.cors_policy = webrt::CorsPolicy::kEnforce;
  auto start = std::chrono::steady_clock::now();
  {
    auto active = webrt::WebRuntime::Install(ctx.get(), loop, options);
    CHECK(active != nullptr);
    std::string script = "for(let i=0;i<40;i++)fetch('" + UrlOf(fx, "http") +
                         "/p2/slow').catch(()=>{});setInterval(()=>{},10000);true";
    CHECK(Eval(*ctx, script));  // uninstall with active AND queued real network operations
  }
  CHECK(std::chrono::steady_clock::now() - start < 500ms);
  auto after_uninstall = std::chrono::steady_clock::now();
  loop.Run();
  CHECK(std::chrono::steady_clock::now() - after_uninstall < 500ms);
  CHECK(Eval(*ctx, "__ultra_fetch_start('x','GET',[],null,NaN)===undefined"));
  // Loop may be destroyed first: weak producer endpoint must never dereference it.
  {
    auto owned_loop = std::make_unique<EventLoop>();
    auto active = webrt::WebRuntime::Install(ctx.get(), *owned_loop, options);
    CHECK(active != nullptr);
    CHECK(Eval(*ctx, "fetch('" + UrlOf(fx, "http") + "/p2/slow').catch(()=>{});true"));
    owned_loop.reset();
    CHECK(Eval(*ctx, "__ultra_timer_schedule(()=>{},100,false)===undefined"));
    active.reset();
  }
  ctx.reset();
  engine->Shutdown();
  // Real heap accounting and timers across repeated engine/runtime installations.
  auto ledger = std::make_shared<MemoryLedger>();
  ledger->SetBudget(8 * 1024 * 1024);
  js::EngineOptions eopts;
  eopts.ledger = ledger;
  for (int i = 0; i < 100; ++i) {
    auto e = js::Engine::Create(js::EngineKind::kQuickJS, eopts);
    auto c = e->NewContext();
    EventLoop l;
    auto w = webrt::WebRuntime::Install(c.get(), l, options);
    CHECK(w != nullptr);
    CHECK(Eval(*c,
               "setInterval(()=>{},10000);__ultra_timer_cancel(Infinity);__ultra_ws_send(NaN,'',"
               "false);true"));
    w.reset();
    c.reset();
    e.reset();
    CHECK(ledger->LiveAllocations() == 0);
  }
  for (uint64_t budget : {16, 128, 512, 2048, 8192, 16384, 32768, 65536, 98304, 131072, 262144}) {
    auto low = std::make_shared<MemoryLedger>();
    low->SetBudget(budget);
    eopts.ledger = low;
    {
      auto limited = js::Engine::Create(js::EngineKind::kQuickJS, eopts);
      auto c = limited->NewContext();
      if (c) {
        std::string result, error;
        c->EvalScript("new Array(100000).fill('pressure')", &result, &error);
      }
      if (budget == 16) CHECK(!c);
    }
    CHECK(low->LiveAllocations() == 0);
    CHECK(low->Snapshot().peak_bytes <= budget);
  }
  {
    auto e = js::Engine::Create(js::EngineKind::kQuickJS);
    auto c = e->NewContext();
    EventLoop l;
    auto w = webrt::WebRuntime::Install(c.get(), l, options);
    CHECK(w != nullptr);
    CHECK(Eval(
        *c, "setTimeout(()=>{},5);fetch('" + UrlOf(fx, "http") + "/p2/slow').catch(()=>{});true"));
    c.reset();
    w.reset();
    l.Run();
    e.reset();  // context-first destruction during real pending network/timer work
  }
}
static void EndToEnd(Fixture& fx) {
  char tmp[] = "/tmp/ultra-phase2-e2e-XXXXXX";
  auto root = mkdtemp(tmp);
  CHECK(root);
  if (!root) return;
  {
    std::ofstream f(std::string(root) + "/allowed");
    f << "real-file";
  }
  Application app;
  ApplicationOptions o;
  o.app_id = "real.e2e";
  o.headless = true;
  o.worker_threads = 2;
  o.filesystem_root = root;
  o.ucl_report_out = "";
  for (int cycle = 0; cycle < 10; ++cycle) {
    CHECK(app.Initialize(o));
    auto& context = app.Context();
    CHECK(context.permissions.Request(Permission::kNetwork) == PermissionDecision::kDenied);
    context.permissions.Grant(Permission::kNetwork);
    context.permissions.Grant(Permission::kLocalNetwork);
    context.permissions.Grant(Permission::kFileSystemRead);
    CHECK(context.resources.LoadFile("allowed").ok);
    std::string error;
    CHECK(!context.files.Write("denied", {1}, &error));
    CHECK(!context.resources.LoadFile("../etc/passwd").ok);
    js::EngineOptions opts;
    opts.ledger = app.Ledger();
    auto engine = js::Engine::Create(js::EngineKind::kQuickJS, opts);
    auto ctx = engine->NewContext();
    webrt::WebRuntimeOptions web;
    web.permissions = &context.permissions.Policy();
    web.app_origin = "https://app.test";
    auto runtime = webrt::WebRuntime::Install(ctx.get(), context.loop, web);
    CHECK(runtime != nullptr);
    ctx->DefineNativeFunction(
        "finish",
        [&](const std::vector<js::Value>&) {
          app.RequestStop();
          return js::Value{};
        },
        0);
    bool complete = false;
    CHECK(app.OnShutdown([&] {
      complete = Eval(*ctx, "allowed&&denied");
      runtime.reset();
      ctx.reset();
      engine.reset();
    }));
    auto base = UrlOf(fx, "http");
    std::string script =
        "globalThis.allowed=false;globalThis.denied=false;Promise.all([fetch('" + base +
        "/p2/ok').then(r=>r.text()).then(s=>allowed=s==='phase2-ok'),fetch('" + base +
        "/p2/no-cors').catch(()=>denied=true)]).then(()=>finish()).catch(()=>finish());true";
    CHECK(Eval(*ctx, script));
    CHECK(app.Run() == 0);
    CHECK(complete);
    CHECK(app.Phase() == AppPhase::kStopped);
  }
  CHECK(!std::filesystem::exists(std::string(root) + "/denied"));
  std::filesystem::remove_all(root);
}
int main() {
  SetLogLevel(LogLevel::Error);
  Parsers();
  Fixture fx;
  if (!StartFixture(&fx)) {
    std::fprintf(stderr, "runtime_security_tests: fixture unavailable\n");
    return 77;
  }
  NetworkAndCors(fx);
  JavaScriptLifetime(fx);
  EndToEnd(fx);
  std::fprintf(stderr,
               "runtime_security_tests: %d checks, %d failures; real HTTP/HTTPS/CORS, 100 JS "
               "lifetimes, 10 full app restarts\n",
               checks, failures);
  return failures ? 1 : 0;
}
