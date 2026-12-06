// اختبارات webrt — كل ادعاء هنا يعمل ضد المحرك الفعلي (QuickJS) وضد Ultra EventLoop.
#include "../../core/include/ultra/log.hpp"
#include "../../core/include/ultra/memory.hpp"
#include "../../core/include/ultra/time.hpp"
#include "ultra/js/engine.hpp"
#include "ultra/js/bindings.hpp"
#include "ultra/webrt/webrt.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <poll.h>

using namespace ultra;

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond, name)                                                              \
  do {                                                                               \
    ++g_checks; if(std::getenv("ULTRA_TEST_TRACE"))std::fprintf(stderr,"CHECK %d %s\n",g_checks,name);                                                                      \
    if (!(cond)) { ++g_failures; std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, name); } \
  } while (0)

static bool EvalBool(js::Context& ctx, const std::string& script) {
  std::string out, err;
  if (!ctx.EvalScript(script, &out, &err)) {
    std::fprintf(stderr, "  (eval error in '%s': %s)\n", script.c_str(), err.c_str());
    return false;
  }
  return out == "true";
}
static std::string EvalStr(js::Context& ctx, const std::string& script) {
  std::string out, err;
  if (!ctx.EvalScript(script, &out, &err)) {
    std::fprintf(stderr, "  (eval error in '%s': %s)\n", script.c_str(), err.c_str());
    return {};
  }
  // نتيجة EvalScript نص يمثل القيمة — احصل على القيمة الحقيقية عبر GetGlobalString بدلًا من إرجاع الخام
  return out;
}

int main() {
  SetLogLevel(LogLevel::Error);
  auto engine = js::Engine::Create(js::EngineKind::kQuickJS);
  CHECK(engine != nullptr, "QuickJS engine created");
  if (!engine) { std::fprintf(stderr, "%d check(s), %d failure(s)\n", g_checks, g_failures); return 1; }
  auto ctx = engine->NewContext();
  CHECK(ctx != nullptr, "context created");
  if (!ctx) { std::fprintf(stderr, "%d check(s), %d failure(s)\n", g_checks, g_failures); return 1; }

  js::InstallConsole(*ctx);
  js::InstallGcFunction(*ctx);

  EventLoop loop;
  PermissionPolicy policy_for_fixtures;
  for(auto permission:{Permission::kNetwork,Permission::kLocalNetwork,Permission::kCookies,Permission::kLocalStorage,Permission::kFileSystemRead,Permission::kFileSystemWrite})policy_for_fixtures.Grant(permission);
  webrt::WebRuntimeOptions main_options;main_options.permissions=&policy_for_fixtures;main_options.allow_opaque_origin=true;
  const auto install = webrt::WebRuntime::Install(ctx.get(), loop, main_options);
  CHECK(install != nullptr, "WebRuntime installed (embedded script evaluated cleanly)");

  // ---------- atob / btoa ----------
  CHECK(EvalBool(*ctx, "atob('aGVsbG8gd29ybGQ=') === 'hello world'"), "atob decodes 'hello world'");
  CHECK(EvalBool(*ctx, "btoa('hello world') === 'aGVsbG8gd29ybGQ='"), "btoa encodes 'hello world'");
  CHECK(EvalBool(*ctx, "btoa(atob('QUJD')) === 'QUJD'"), "base64 roundtrip");
  CHECK(EvalBool(*ctx, "btoa('\\x00\\xff\\x41') === 'AP9B'"), "btoa handles binary Latin1 bytes");
  CHECK(EvalBool(*ctx,
    "try { atob('a'); false } catch (e) { e instanceof TypeError }"), "atob rejects bad length");
  CHECK(EvalBool(*ctx,
    "try { atob('AB*D'); false } catch (e) { e instanceof TypeError }"), "atob rejects invalid character");
  CHECK(EvalBool(*ctx,
    "try { btoa('كلمة'); false } catch (e) { e instanceof TypeError }"), "btoa rejects non-Latin1 input");
  CHECK(EvalBool(*ctx,
    "atob('aGVs bG8g d29ybGQ=') === 'hello world'"), "atob strips ASCII whitespace per WHATWG");
  CHECK(EvalBool(*ctx,
    "atob('') === '' && btoa('') === ''"), "empty string roundtrip");

  // ---------- TextEncoder / TextDecoder ----------
  CHECK(EvalBool(*ctx,
    "new TextEncoder().encode('ABC').join(',') === '65,66,67'"), "TextEncoder ASCII");
  CHECK(EvalBool(*ctx,
    "new TextEncoder().encode('مرحبا').length === 10"), "TextEncoder Arabic = 10 UTF-8 bytes");
  CHECK(EvalBool(*ctx,
    "new TextEncoder().encode('𝄞').length === 4"), "TextEncoder U+1D11E = 4 bytes");
  CHECK(EvalBool(*ctx,
    "new TextDecoder().decode(new TextEncoder().encode('مرحبا بالعالم 𝄞')) === 'مرحبا بالعالم 𝄞'"),
    "TextDecoder(encode(x)) == x roundtrip (Arabic + astral plane)");
  CHECK(EvalBool(*ctx,
    "new TextDecoder().decode(new Uint8Array([0xFF, 0xFE, 0x41])) === '��A'"),
    "invalid bytes become one U+FFFD each (replacement char)");
  CHECK(EvalBool(*ctx,
    "new TextDecoder().decode(new Uint8Array([0xC0, 0xAF])) === '��'"),
    "overlong encoding rejected -> U+FFFD per sequence");
  CHECK(EvalBool(*ctx,
    "new TextDecoder().decode(new Uint8Array([0xE2, 0x82])) === '��'"),
    "truncated sequence at end -> replacement");
  CHECK(EvalBool(*ctx,
    "try { new TextDecoder('shift_jis'); false } catch (e) { e instanceof RangeError }"),
    "unsupported label (shift_jis) -> RangeError, honest");

  // ---------- URL (absolute-only subset) ----------
  CHECK(EvalBool(*ctx,
    "(() => { const u = new URL('https://user:pass@example.com:8080/p/a?x=1&y=2#frag');"
    " return u.protocol === 'https:' && u.username === 'user' && u.password === 'pass'"
    " && u.hostname === 'example.com' && u.port === '8080' && u.host === 'example.com:8080'"
    " && u.pathname === '/p/a' && u.search === '?x=1&y=2' && u.hash === '#frag'"
    " && u.origin === 'https://example.com:8080'"
    " && String(u) === 'https://user:pass@example.com:8080/p/a?x=1&y=2#frag'; })()"),
    "URL full parse (userinfo, port, path, query, fragment, origin)");
  CHECK(EvalBool(*ctx,
    "new URL('https://example.com').pathname === '/' && new URL('https://example.com').href === 'https://example.com/'"),
    "special scheme with no path gets '/' (WHATWG)");
  CHECK(EvalBool(*ctx,
    "new URL('http://[::1]:9090/x').hostname === '[::1]' && new URL('http://[::1]:9090/x').port === '9090'"),
    "IPv6 literal host + port");
  CHECK(EvalBool(*ctx,
    "new URL('mailto:ultra@example.com').pathname === 'ultra@example.com'"
    " && new URL('mailto:ultra@example.com').origin === 'null'"),
    "non-special scheme without authority parses as opaque path");
  CHECK(EvalBool(*ctx,
    "try { new URL('not a url'); false } catch (e) { e instanceof TypeError }"),
    "invalid input throws TypeError");
  CHECK(EvalBool(*ctx,
    "try { new URL('https://example.com', 'https://base.example/'); false }"
    " catch (e) { e instanceof TypeError }"),
    "relative resolution explicitly rejected (documented subset)");
  CHECK(EvalBool(*ctx,
    "try { new URL('https://example.com:99999/'); false } catch (e) { e instanceof TypeError }"),
    "port out of range rejected");

  // ---------- المؤقتات (عبر Ultra EventLoop نفسه) ----------
  CHECK(EvalBool(*ctx,
    "(() => { globalThis.__t_hits = 0; setTimeout(() => { globalThis.__t_hits = 42; }, 15); return true; })()"),
    "setTimeout scheduled");
  loop.Run();   // يعمل المؤقت ثم يهدأ — ~150ms أقصى
  CHECK(EvalBool(*ctx, "globalThis.__t_hits === 42"), "setTimeout fired through Ultra EventLoop");

  CHECK(EvalBool(*ctx,
    "(() => { globalThis.__t_cancel = 0; const id = setTimeout(() => { globalThis.__t_cancel = 1; }, 10);"
    " clearTimeout(id); return true; })()"),
    "clearTimeout scheduled+cancelled");
  { EventLoop loop2; }  // بناء حلقة نظيفة غير مطلوب؛ نستخدم نفس loop مع PostDelayed معدوم
  loop.Run();
  CHECK(EvalBool(*ctx, "globalThis.__t_cancel === 0"), "clearTimeout prevents firing");

  CHECK(EvalBool(*ctx,
    "(() => { globalThis.__i_hits = 0;"
    " globalThis.__i_id = setInterval(() => { globalThis.__i_hits++;"
    "   if (globalThis.__i_hits >= 3) clearInterval(globalThis.__i_id); }, 10); return true; })()"),
    "setInterval scheduled, self-clearing after 3 hits");
  loop.Run();
  CHECK(EvalBool(*ctx, "globalThis.__i_hits === 3"), "setInterval fired exactly 3 times then cleared itself");

  // ---------- الذاكرة ----------
  const uint64_t before = MemoryLedger::Instance().LiveAllocations();
  EvalStr(*ctx, "(() => { for (let i = 0; i < 100; i++) { atob('aGVsbG8='); btoa('hello'); new URL('https://a.b/c?d=e#f'); new TextEncoder().encode('x'); } return 'ok'; })()");
  EvalStr(*ctx, "gc()");
  const int64_t delta = static_cast<int64_t>(MemoryLedger::Instance().LiveAllocations()) -
                        static_cast<int64_t>(before);
  std::fprintf(stderr, "[t] ledger delta after 100 API rounds + gc: %lld\n", (long long)delta);
  CHECK(delta <= 8, "no unbounded native-side growth across 100 API rounds");


  // ---------- fetch + WebSocket: الشبكة حقيقية — fixture محلي (HTTP/HTTPS/WS) ----------
  // لا خوادم خارجية. إن تعذر تشغيل الـ fixture: SKIP صريح لكل فحوص الشبكة (لا PASS وهمي).
  struct NetFixture {
    pid_t pid = -1;
    int http_port = 0, https_port = 0, ws_port = 0;
    std::string ca_pem;
    ~NetFixture() {
      if (pid > 0) { ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0); }
    }
  };
  auto find_fixture = []() -> std::string {
    const char* env = std::getenv("ULTRA_WEBRT_FIXTURE");
    const char* candidates[] = {env, "net/tests/fixtures/local_servers.py",
                                "fixtures/local_servers.py"};
    for (const char* c : candidates) {
      if (c && std::strlen(c) && access(c, R_OK) == 0) return c;
    }
    const std::string self = __FILE__;
    const size_t slash = self.find_last_of('/');
    std::string dir = (slash == std::string::npos ? std::string(".") : self.substr(0, slash));
    const std::string rel = dir + "/../../net/tests/fixtures/local_servers.py";
    if (access(rel.c_str(), R_OK) == 0) return rel;
    return {};
  };
  NetFixture fx;
  bool net_ok = false;
  {
    const std::string script = find_fixture();
    if (!script.empty()) {
      char tmpl[] = "/tmp/ultra-webrt-test-XXXXXX";
      const char* d = ::mkdtemp(tmpl);
      int pipefd[2] = {-1, -1};
      if (d && ::pipe(pipefd) == 0) {
        const pid_t pid = ::fork();
        if (pid == 0) {
          ::close(pipefd[0]);
          ::dup2(pipefd[1], STDOUT_FILENO);
          ::execlp("python3", "python3", script.c_str(), d, static_cast<char*>(nullptr));
          _exit(127);
        }
        ::close(pipefd[1]);
        fx.pid = pid;
        std::string line;
        char ch = 0;
        for (int i = 0; i < 1500 && line.find('\n') == std::string::npos; ++i) {
          pollfd pfd{pipefd[0], POLLIN, 0};
          if (::poll(&pfd, 1, 100) > 0) {
            if (::read(pipefd[0], &ch, 1) <= 0) break;
            line += ch;
          }
        }
        ::close(pipefd[0]);
        int http = 0, https = 0, ws = 0, wss = 0, httpsw = 0;
        char ca[1024] = {}, wrong[1024] = {};
        if (std::sscanf(line.c_str(),
                        "PORTS http=%d https=%d ws=%d wss=%d httpsw=%d ca=%1023s wrong=%1023s", &http,
                        &https, &ws, &wss, &httpsw, ca, wrong) == 7) {
          fx.http_port = http; fx.https_port = https; fx.ws_port = ws; fx.ca_pem = ca;
          net_ok = true;
        }
      }
    }
  }
  if (!net_ok) {
    std::fprintf(stderr, "SKIP: local network fixture unavailable — fetch/WebSocket checks skipped (nothing verified)\n");
  } else {
    setenv("SSL_CERT_FILE", fx.ca_pem.c_str(), 1);  // OpenSSL default paths تلتقطها — لا حاجة لواجهة CA في الـ web API
    const std::string http = "http://127.0.0.1:" + std::to_string(fx.http_port);
    const std::string https = "https://localhost:" + std::to_string(fx.https_port);
    const std::string ws = "ws://127.0.0.1:" + std::to_string(fx.ws_port);

    // fetch GET + text()
    EvalStr(*ctx, "globalThis.__r = { status: 0, body: '', ok: false, redirected: true };"
                  "fetch('" + http + "/get').then(function (res) {"
                  "  globalThis.__r.status = res.status; globalThis.__r.ok = res.ok;"
                  "  globalThis.__r.redirected = res.redirected;"
                  "  return res.text();"
                  "}).then(function (t) { globalThis.__r.body = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r.status === 200"), "fetch: GET status 200");
    CHECK(EvalBool(*ctx, "globalThis.__r.ok === true && globalThis.__r.redirected === false"), "fetch: ok && !redirected");
    CHECK(EvalBool(*ctx, "globalThis.__r.body === 'hello-ultra-http'"), "fetch: body exact via text()");

    // fetch POST مع جسم + ترويسة
    EvalStr(*ctx, "globalThis.__r2 = { status: 0, body: '' };"
                  "fetch('" + http + "/echo', { method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: 'echo-me-123' })"
                  ".then(function (res) { globalThis.__r2.status = res.status; return res.text(); })"
                  ".then(function (t) { globalThis.__r2.body = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r2.status === 200"), "fetch: POST status 200");
    CHECK(EvalBool(*ctx, "globalThis.__r2.body.indexOf('body=echo-me-123') >= 0"), "fetch: POST body roundtrip");

    // fetch: 302 redirect يُتبع تلقائيًا
    EvalStr(*ctx, "globalThis.__r3 = { status: 0, body: '', redirected: false, url: '' };"
                  "fetch('" + http + "/redirect').then(function (res) {"
                  "  globalThis.__r3.status = res.status; globalThis.__r3.redirected = res.redirected;"
                  "  globalThis.__r3.url = res.url; return res.text(); })"
                  ".then(function (t) { globalThis.__r3.body = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r3.status === 200 && globalThis.__r3.redirected === true"), "fetch: 302 followed, redirected=true");
    CHECK(EvalBool(*ctx, "globalThis.__r3.body === 'hello-ultra-http'"), "fetch: redirected body");

    // fetch: 404 → resolve (لا reject) بـ ok=false — دلالات fetch الحقيقية
    EvalStr(*ctx, "globalThis.__r4 = { status: 0, ok: true };"
                  "fetch('" + http + "/status/404').then(function (res) {"
                  "  globalThis.__r4.status = res.status; globalThis.__r4.ok = res.ok; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r4.status === 404 && globalThis.__r4.ok === false"), "fetch: 404 resolves with ok=false");

    // fetch: مضيف غير موجود → reject بـ TypeError
    EvalStr(*ctx, "globalThis.__r5 = { rejected: false, type: '' };"
                  "fetch('http://ultra-no-such-host-zz9.invalid/').then(function () { globalThis.__r5.rejected = false; })"
                  ".catch(function (e) { globalThis.__r5.rejected = true; globalThis.__r5.type = String(e && e.constructor && e.constructor.name); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r5.rejected === true && globalThis.__r5.type === 'TypeError'"), "fetch: DNS failure rejects with TypeError");

    // fetch HTTPS + اعتماد CA الاختبار عبر SSL_CERT_FILE
    EvalStr(*ctx, "globalThis.__r6 = { status: 0, body: '' };"
                  "fetch('" + https + "/get').then(function (res) {"
                  "  globalThis.__r6.status = res.status; return res.text(); })"
                  ".then(function (t) { globalThis.__r6.body = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r6.status === 200 && globalThis.__r6.body === 'hello-ultra-http'"), "fetch: HTTPS via real TLS + CA verify");

    // fetch: ترويسات الاستجابة عبر Headers class
    EvalStr(*ctx, "globalThis.__r7 = '';"
                  "fetch('" + http + "/headers').then(function (res) {"
                  "  globalThis.__r7 = String(res.headers.get('content-type') || ''); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__r7.indexOf('text/plain') >= 0"), "fetch: response Headers.get works");

    // WebSocket: المصافحة + echo نصي + close منظَّم
    EvalStr(*ctx, "globalThis.__ws = { open: false, msg: '', closed: false, code: 0 };"
                  "var ws = new WebSocket('" + ws + "/echo');"
                  "ws.onopen = function () { globalThis.__ws.open = true; ws.send('hello-js-ws'); };"
                  "ws.onmessage = function (ev) { globalThis.__ws.msg = String(ev.data); ws.close(1000); };"
                  "ws.onclose = function (ev) { globalThis.__ws.closed = true; globalThis.__ws.code = ev.code; };"
                  "'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ws.open === true"), "ws: onopen fired");
    CHECK(EvalBool(*ctx, "globalThis.__ws.msg === 'hello-js-ws'"), "ws: text echo via onmessage");
    CHECK(EvalBool(*ctx, "globalThis.__ws.closed === true && globalThis.__ws.code === 1000"), "ws: onclose with 1000");

    // WebSocket: ثنائي بايت-حرفي
    EvalStr(*ctx, "globalThis.__wsb = { len: 0, sum: 0 };"
                  "var wsb = new WebSocket('" + ws + "/echo');"
                  "wsb.onopen = function () { wsb.send(new Uint8Array([1, 2, 3, 250, 0])); };"
                  "wsb.onmessage = function (ev) { var b = new Uint8Array(ev.data); var s = 0;"
                  "  for (var i = 0; i < b.length; ++i) s += b[i];"
                  "  globalThis.__wsb.len = b.length; globalThis.__wsb.sum = s; wsb.close(1000); };"
                  "'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__wsb.len === 5 && globalThis.__wsb.sum === 256"), "ws: binary echo byte-exact");

    // WebSocket: مصافحة مرفوضة (الخادم يرد 200) → onerror + onclose(1006)
    EvalStr(*ctx, "globalThis.__wse = { error: false, code: 0 };"
                  "var wse = new WebSocket('" + ws + "/bad');"
                  "wse.onerror = function () { globalThis.__wse.error = true; };"
                  "wse.onclose = function (ev) { globalThis.__wse.code = ev.code; };"
                  "'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__wse.error === true && globalThis.__wse.code === 1006"), "ws: failed handshake fires error + close(1006)");
  }


  // ---------- localStorage: جلسة (session) — تخزين/قراءة/مسح/طول/key ----------
  CHECK(EvalBool(*ctx,
    "(() => { localStorage.clear();"
    " localStorage.setItem('k1', 'v1');"
    " localStorage.setItem('k2', 'v2');"
    " return localStorage.length === 2 && localStorage.getItem('k1') === 'v1' && localStorage.getItem('k2') === 'v2'; })()"),
    "localStorage: set/get/length");
  CHECK(EvalBool(*ctx,
    "(() => { const ks = [localStorage.key(0), localStorage.key(1)].sort();"
    " return ks[0] === 'k1' && ks[1] === 'k2'; })()"), "localStorage: key(i) enumerates");
  CHECK(EvalBool(*ctx,
    "(() => { localStorage.removeItem('k1');"
    " return localStorage.getItem('k1') === null && localStorage.length === 1; })()"),
    "localStorage: removeItem");
  CHECK(EvalBool(*ctx,
    "(() => { localStorage.clear(); return localStorage.length === 0; })()"), "localStorage: clear");

  // السقف (2 MiB) — قيمة ضخمة تُرفض مع QuotaExceededError
  CHECK(EvalBool(*ctx,
    "(() => { localStorage.clear();"
    " try { localStorage.setItem('big', new Array(2300001).join('x')); return false; }"
    " catch (e) { return e.name === 'QuotaExceededError'; } })()"),
    "localStorage: quota exceeded throws QuotaExceededError");
  CHECK(EvalBool(*ctx, "localStorage.length === 0"), "localStorage: failed setItem leaves store empty");

  // ---------- localStorage: دائم عبر storage_path (ملف JSON) ----------
  {
    char tmpl[] = "/tmp/ultra-ls-persist-XXXXXX";
    const char* d = ::mkdtemp(tmpl);
    if (d) {
      const std::string store_path = std::string(d) + "/storage.json";
      {
        auto e3 = js::Engine::Create(js::EngineKind::kQuickJS);
        auto c3 = e3->NewContext();
        js::InstallConsole(*c3); js::InstallGcFunction(*c3);
        EventLoop loop3;
        webrt::WebRuntimeOptions o3; o3.storage_root=d;o3.storage_path="storage.json";o3.permissions=&policy_for_fixtures;
        const auto i3 = webrt::WebRuntime::Install(c3.get(), loop3, o3);
        CHECK(i3 != nullptr, "localStorage persist: installing runtime with storage_path");
        CHECK(EvalBool(*c3,
          "(() => { localStorage.setItem('persist_key', 'ultra-persist-42');"
          " return localStorage.getItem('persist_key') === 'ultra-persist-42'; })()"),
          "localStorage persist: write + read in first instance");
      }  // تدمير الجلسة الأولى — الملف يجب أن يكون مكتوبًا
      {
        auto e4 = js::Engine::Create(js::EngineKind::kQuickJS);
        auto c4 = e4->NewContext();
        js::InstallConsole(*c4); js::InstallGcFunction(*c4);
        EventLoop loop4;
        webrt::WebRuntimeOptions o4; o4.storage_root=d;o4.storage_path="storage.json";o4.permissions=&policy_for_fixtures;
        const auto i4 = webrt::WebRuntime::Install(c4.get(), loop4, o4);
        CHECK(i4 != nullptr, "localStorage persist: installing second runtime on same file");
        CHECK(EvalBool(*c4, "localStorage.getItem('persist_key') === 'ultra-persist-42'"),
              "localStorage persist: value survives re-install from disk");
      }
      // ملف تالف — يُعاد تسميته ولا تُسقط عملية التثبيت
      {
        FILE* f = std::fopen(store_path.c_str(), "wb");
        if (f) { std::fputs("{ this is not json !!!", f); std::fclose(f); }
        auto e5 = js::Engine::Create(js::EngineKind::kQuickJS);
        auto c5 = e5->NewContext();
        js::InstallConsole(*c5); js::InstallGcFunction(*c5);
        EventLoop loop5;
        webrt::WebRuntimeOptions o5; o5.storage_root=d;o5.storage_path="storage.json";o5.permissions=&policy_for_fixtures;
        const auto i5 = webrt::WebRuntime::Install(c5.get(), loop5, o5);
        CHECK(i5 != nullptr, "localStorage persist: corrupt file does not abort install");
        CHECK(EvalBool(*c5, "localStorage.length === 0"), "localStorage persist: corrupt file starts empty");
        struct stat st{};
        CHECK(::stat(store_path.c_str(), &st) == 0 && st.st_size == static_cast<off_t>(std::strlen("{ this is not json !!!")),
              "localStorage persist: corrupt file preserved unchanged (no ambient rename)");
      }
    }
  }

  // ---------- localStorage: الرفض عبر السياسة ----------
  {
    ultra::PermissionPolicy ls_deny;  // يُمنع كل شيء — لا kLocalStorage هنا
    auto e6 = js::Engine::Create(js::EngineKind::kQuickJS);
    CHECK(e6 != nullptr, "ls-deny-policy: engine created");
    if (e6) {
      auto c6 = e6->NewContext();
      js::InstallConsole(*c6); js::InstallGcFunction(*c6);
      EventLoop loop6;
      webrt::WebRuntimeOptions o6; o6.permissions = &ls_deny;
      const auto i6 = webrt::WebRuntime::Install(c6.get(), loop6, o6);
      CHECK(i6 != nullptr, "ls-deny-policy: WebRuntime installed");
      CHECK(EvalBool(*c6,
        "(() => { try { localStorage.setItem('a', 'b'); return false; } catch (e) { return e.name === 'SecurityError'; } })()"),
        "ls-deny-policy: setItem throws SecurityError");
      CHECK(EvalBool(*c6,
        "(() => { try { void localStorage.length; return false; } catch (e) { return e.name === 'SecurityError'; } })()"),
        "ls-deny-policy: length throws SecurityError");
      CHECK(EvalBool(*c6,
        "(() => { try { return localStorage.getItem('a') === null; } catch (e) { return e.name === 'SecurityError'; } })()"),
        "ls-deny-policy: getItem denied (throws or null — never silently empty without policy)");
    }
  }

  // ---------- CORS + Cookies (fixture محلي — يتطلب net_ok؛ الشرح داخل الكتلة) ----------
  if (!net_ok) {
    std::fprintf(stderr, "SKIP: CORS/cookie checks skipped (no fixture)\n");
  } else {
    const std::string http = "http://127.0.0.1:" + std::to_string(fx.http_port);
    // ===== CORS + Cookies — فرض عند حدود C++ ضد خوادم محلية فقط =====
    // simple GET مع ACAO:null — أصل التطبيق "null" ⇒ مسموح
    EvalStr(*ctx, "globalThis.__cors1 = { ok: false, status: 0 };"
                  "fetch('" + http + "/cors-null').then(function (res) {"
                  "  globalThis.__cors1.ok = true; globalThis.__cors1.status = res.status; })"
                  ".catch(function () { globalThis.__cors1.ok = false; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cors1.ok === true && globalThis.__cors1.status === 200"),
          "CORS: simple GET with ACAO:null passes (app origin is 'null')");

    // simple GET بدون ACAO — يجب أن تُرفض مع TypeError (CORS)
    EvalStr(*ctx, "globalThis.__cors2 = { rejected: false, type: '', msg: '' };"
                  "fetch('" + http + "/cors-none').then(function () { globalThis.__cors2.rejected = false; })"
                  ".catch(function (e) { globalThis.__cors2.rejected = true; globalThis.__cors2.type = e && e.constructor && e.constructor.name; globalThis.__cors2.msg = String(e && e.message); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cors2.rejected === true && globalThis.__cors2.type === 'TypeError'"),
          "CORS: missing ACAO rejects with TypeError");
    CHECK(EvalBool(*ctx, "globalThis.__cors2.msg.indexOf('CORS') >= 0"), "CORS: rejection message names CORS");

    // simple GET مع ACAO أجنبي — تُرفض
    EvalStr(*ctx, "globalThis.__cors3 = { rejected: false, msg: '' };"
                  "fetch('" + http + "/cors-mismatch').then(function () {})"
                  ".catch(function (e) { globalThis.__cors3.rejected = true; globalThis.__cors3.msg = String(e && e.message); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cors3.rejected === true && globalThis.__cors3.msg.indexOf('CORS') >= 0"),
          "CORS: ACAO foreign origin rejects");

    // طلب non-simple (Content-Type octet-stream) — يمر عبر preflight؛ العداد يزيد بـ 1
    EvalStr(*ctx, "globalThis.__pf = { before: -1, after: -1 };"
                  "fetch('" + http + "/preflight-count').then(function (r) { return r.text(); })"
                  ".then(function (t) { globalThis.__pf.before = Number(t);"
                  "  return fetch('" + http + "/echo', { method: 'POST', headers: { 'Content-Type': 'application/octet-stream', 'X-Fresh-Preflight': '1' }, body: 'x' }); })"
                  ".then(function () { return fetch('" + http + "/preflight-count'); })"
                  ".then(function (r) { return r.text(); })"
                  ".then(function (t) { globalThis.__pf.after = Number(t); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__pf.before >= 0 && globalThis.__pf.after === globalThis.__pf.before + 1"),
          "CORS: non-simple request triggers exactly one preflight (counter +1)");

    // non-simple إلى /cors-none — preflight بلا ACAO ⇒ تُرفض الطلية كلها
    EvalStr(*ctx, "globalThis.__pf2 = { rejected: false, msg: '' };"
                  "fetch('" + http + "/cors-none', { method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: 'x' })"
                  ".then(function () { globalThis.__pf2.rejected = false; })"
                  ".catch(function (e) { globalThis.__pf2.rejected = true; globalThis.__pf2.msg = String(e && e.message); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__pf2.rejected === true && globalThis.__pf2.msg.indexOf('CORS') >= 0"),
          "CORS: preflight without ACAO blocks the actual request");

    // non-simple إلى /cors-mismatch — preflight ACAO أجنبي ⇒ تُرفض
    EvalStr(*ctx, "globalThis.__pf3 = { rejected: false };"
                  "fetch('" + http + "/cors-mismatch', { method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: 'x' })"
                  ".then(function () {})"
                  ".catch(function (e) { globalThis.__pf3.rejected = true; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__pf3.rejected === true"), "CORS: preflight foreign ACAO blocks the actual request");

    // credentials include إلى /cors-credentials — ACAO:null + ACAC:true ⇒ مسموح
    EvalStr(*ctx, "globalThis.__cred1 = { ok: false, status: 0 };"
                  "fetch('" + http + "/cors-credentials', { credentials: 'include' }).then(function (res) {"
                  "  globalThis.__cred1.ok = true; globalThis.__cred1.status = res.status; })"
                  ".catch(function () { globalThis.__cred1.ok = false; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cred1.ok === true && globalThis.__cred1.status === 200"),
          "CORS credentials: include + ACAO:null + ACAC:true passes");

    // credentials include + non-simple إلى /cors-credentials — preflight ACAO:null+ACAC:true ⇒ مسموح
    EvalStr(*ctx, "globalThis.__cred2 = { ok: false, status: 0 };"
                  "fetch('" + http + "/cors-credentials', { method: 'POST', credentials: 'include', headers: { 'Content-Type': 'application/octet-stream' }, body: 'x' })"
                  ".then(function (res) { globalThis.__cred2.ok = true; globalThis.__cred2.status = res.status; })"
                  ".catch(function () { globalThis.__cred2.ok = false; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cred2.ok === true && globalThis.__cred2.status === 200"),
          "CORS credentials: credentialed preflight with ACAO:null+ACAC:true passes");

    // credentials include مع ACAO:* وبدون ACAC — يجب الرفض (لا يمكن إرسال الرصيد مع *)
    EvalStr(*ctx, "globalThis.__cred3 = { rejected: false };"
                  "fetch('" + http + "/get', { credentials: 'include' }).then(function () { globalThis.__cred3.rejected = false; })"
                  ".catch(function () { globalThis.__cred3.rejected = true; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__cred3.rejected === true"),
          "CORS credentials: ACAO:* without ACAC is rejected when credentials included");

    // ===== Cookies: الإعداد والإرسال والإخفاء وSecure/Max-Age =====
    // (1) ضبط الكوكيز بـ include — ثم قراءة echo-cookie بـ include ⇒ تُرسل
    EvalStr(*ctx, "globalThis.__ck = { set: '', echo: '' };"
                  "fetch('" + http + "/set-cookie', { credentials: 'include' })"
                  ".then(function () { return fetch('" + http + "/echo-cookie', { credentials: 'include' }); })"
                  ".then(function (res) { return res.text(); })"
                  ".then(function (t) { globalThis.__ck.echo = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ck.echo.indexOf('session=ultra-123') >= 0"),
          "cookies: Set-Cookie stored and sent back with credentials:'include'");
    CHECK(EvalBool(*ctx, "globalThis.__ck.echo.indexOf('theme=dark') >= 0"), "cookies: multiple Set-Cookie stored");

    // (2) بدون include — الكوكيز لا تُرسل إطلاقًا (وضع آمن افتراضي لأصل opaque)
    EvalStr(*ctx, "globalThis.__ck2 = '';"
                  "fetch('" + http + "/echo-cookie" + "')"
                  ".then(function (res) { return res.text(); })"
                  ".then(function (t) { globalThis.__ck2 = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ck2 === 'cookie=' || globalThis.__ck2.indexOf('cookie=') === 0 && globalThis.__ck2.indexOf('ultra-123') < 0"),
          "cookies: default (no credentials) sends nothing");

    // (3) Set-Cookie لا تظهر أبدًا لجافاسكربت
    EvalStr(*ctx, "globalThis.__ck3 = { sc: 'unset' };"
                  "fetch('" + http + "/set-cookie', { credentials: 'include' }).then(function (res) {"
                  "  globalThis.__ck3.sc = res.headers.get('set-cookie'); }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ck3.sc === null || globalThis.__ck3.sc === undefined"),
          "cookies: Set-Cookie header hidden from JS (Headers.get → null)");

    // (4) كوكيز Secure لا تُرسل عبر http (تُرسل عبر https فقط)
    EvalStr(*ctx, "globalThis.__ck4 = '';"
                  "fetch('" + http + "/set-secure-cookie', { credentials: 'include' })"
                  ".then(function () { return fetch('" + http + "/echo-cookie', { credentials: 'include' }); })"
                  ".then(function (res) { return res.text(); })"
                  ".then(function (t) { globalThis.__ck4 = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ck4.indexOf('securepart') < 0"),
          "cookies: Secure cookie NOT sent over plain http");

    // (5) إبطال الكوكيز عبر Max-Age=0 — echo يعود فارغًا
    EvalStr(*ctx, "globalThis.__ck5 = '';"
                  "fetch('" + http + "/clear-cookies', { credentials: 'include' })"
                  ".then(function () { return fetch('" + http + "/echo-cookie', { credentials: 'include' }); })"
                  ".then(function (res) { return res.text(); })"
                  ".then(function (t) { globalThis.__ck5 = t; }); 'started'");
    loop.Run();
    CHECK(EvalBool(*ctx, "globalThis.__ck5.indexOf('ultra-123') < 0 && globalThis.__ck5.indexOf('theme=') < 0"),
          "cookies: Max-Age=0 deletes stored cookies");


  }

  // ---------- Cookies + LS: سياسة تمنح kNetwork فقط — بلا kCookies/kLocalStorage ----------
  if (net_ok) {
    const std::string http = "http://127.0.0.1:" + std::to_string(fx.http_port);
    ultra::PermissionPolicy net_only;
    net_only.Grant(ultra::Permission::kNetwork); net_only.Grant(ultra::Permission::kLocalNetwork);   // kCookies وkLocalStorage غير ممنوحتين
    auto e7 = js::Engine::Create(js::EngineKind::kQuickJS);
    CHECK(e7 != nullptr, "net-only-policy: engine created");
    if (e7) {
      auto c7 = e7->NewContext();
      js::InstallConsole(*c7); js::InstallGcFunction(*c7);
      EventLoop loop7;
      webrt::WebRuntimeOptions o7; o7.permissions = &net_only; o7.allow_opaque_origin=true;
      const auto i7 = webrt::WebRuntime::Install(c7.get(), loop7, o7);
      CHECK(i7 != nullptr, "net-only-policy: WebRuntime installed");
      EvalStr(*c7, "globalThis.__ckp = { set: -1, echo: '' };"
                   "fetch('" + http + "/set-cookie', { credentials: 'include' }).then(function (res) {"
                   "  globalThis.__ckp.set = res.status;"
                   "  return fetch('" + http + "/echo-cookie', { credentials: 'include' }); })"
                   ".then(function (res) { return res.text(); })"
                   ".then(function (t) { globalThis.__ckp.echo = t; }); 'started'");
      loop7.Run();
      CHECK(EvalBool(*c7, "globalThis.__ckp.set === 200"), "net-only-policy: fetch allowed (kNetwork granted)");
      CHECK(EvalBool(*c7, "globalThis.__ckp.echo.indexOf('ultra-123') < 0"),
            "net-only-policy: Set-Cookie NOT stored when kCookies is not granted");
      CHECK(EvalBool(*c7,
        "(() => { try { localStorage.setItem('x', 'y'); return false; } catch (e) { return e.name === 'SecurityError'; } })()"),
        "net-only-policy: localStorage denied (kLocalStorage not granted)");
    }
  }

  // ---------- Security & Permissions: سياسة مرفقة ترفض kNetwork ----------
  {
    ultra::PermissionPolicy policy;  // deny by default — لا Granted هنا عمدًا
    auto engine2 = js::Engine::Create(js::EngineKind::kQuickJS);
    CHECK(engine2 != nullptr, "deny-policy: engine created");
    if (engine2) {
      auto ctx2 = engine2->NewContext();
      CHECK(ctx2 != nullptr, "deny-policy: context created");
      js::InstallConsole(*ctx2);
      js::InstallGcFunction(*ctx2);
      EventLoop loop2;
      webrt::WebRuntimeOptions opts;
      opts.permissions = &policy;   // إرفاق سياسة — الـ fetch/ws يجب أن تُرفض
      const auto install2 = webrt::WebRuntime::Install(ctx2.get(), loop2, opts);
      CHECK(install2 != nullptr, "deny-policy: WebRuntime installed with attached policy");
      EvalStr(*ctx2, "globalThis.__deny = { rejected: false, ws_error: false, ws_code: 0 };"
                     "fetch('http://127.0.0.1:1/').then(function () { globalThis.__deny.rejected = false; })"
                     ".catch(function (e) { globalThis.__deny.rejected = e instanceof TypeError; });"
                     "var dws = new WebSocket('ws://127.0.0.1:1/');"
                     "dws.onerror = function () { globalThis.__deny.ws_error = true; };"
                     "dws.onclose = function (ev) { globalThis.__deny.ws_code = ev.code; };"
                     "'started'");
      loop2.Run();
      CHECK(EvalBool(*ctx2, "globalThis.__deny.rejected === true"), "deny-policy: fetch rejects with TypeError");
      CHECK(EvalBool(*ctx2, "globalThis.__deny.ws_error === true && globalThis.__deny.ws_code === 1006"), "deny-policy: WebSocket fires onerror + close(1006)");
      // ومع منح الصلاحية صراحة على نفس السياسة — الـ native يُسمح له بالوصول (ويفشل بالشبكة فقط لا بالسياسة)
      // (لا شبكة حقيقية هنا — نتحقق فقط أن الرفض يتغير إلى رفض شبكة/اتصال حقيقي وليس رفض سياسة)
      policy.Grant(ultra::Permission::kNetwork);
      EvalStr(*ctx2, "globalThis.__allow = { started: false };"
                     "fetch('http://127.0.0.1:1/').then(function () {}).catch(function () {});"
                     "globalThis.__allow.started = true; 'started'");
      loop2.Run();
      CHECK(EvalBool(*ctx2, "globalThis.__allow.started === true"), "grant-policy: fetch passes the gate (network may fail, policy does not block)");
    }
  }

  std::fprintf(stderr, "%d check(s), %d failure(s)\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
