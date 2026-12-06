// Ultra JavaScript Engine Interface — conformance tests (QuickJS backend اليوم،
// نفس المجموعة تعمل على أي backend ينفذ الواجهة غدًا).
#include "ultra/js/bindings.hpp"
#include "ultra/js/engine.hpp"
#include "ultra/memory.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <unistd.h>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
using namespace ultra::js;
using namespace ultra;

// نفس المجموعة تعمل على أي backend ينفذ الواجهة؛ ULTRA_JS_TESTS_V8 يشغّلها على V8.
// ملاحظة ربط: تُربط v8_ultra بـ --whole-archive في وحدة v8_js_tests، وإلا لا يُسحب
// التعريف القوي لـ CreateV8Engine (المرجع هنا weak فلا يجذب الأرشيف).
#ifdef ULTRA_JS_TESTS_V8
static constexpr EngineKind kEngine = EngineKind::kV8;
#else
static constexpr EngineKind kEngine = EngineKind::kQuickJS;
#endif

static int g_fail = 0;
#define CHECK(cond, msg)                                      \
  do {                                                        \
    if (!(cond)) {                                            \
      std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, msg); \
      ++g_fail;                                               \
    }                                                         \
  } while (0)

// ---------- 1. Probe / enumerate ----------
static void TestProbe() {
#ifdef ULTRA_JS_TESTS_V8
  CHECK(Engine::Available(EngineKind::kV8), "V8 is available (linked + monolith)");
#else
  CHECK(Engine::Available(EngineKind::kQuickJS), "QuickJS is available");
  CHECK(!Engine::Available(EngineKind::kV8), "V8 is NOT available (honest)");
#endif
  const auto caps = Engine::Probe(EngineKind::kQuickJS);
  CHECK(caps.supports_modules && caps.supports_promises && caps.supports_gc_api &&
            caps.supports_memory_limit && caps.supports_time_limit,
        "QuickJS capabilities measured");
  CHECK(caps.engine_name == "QuickJS", "probe names the engine");
  CHECK(!caps.supports_wasm, "unlinked WebAssembly is not advertised");
#ifdef ULTRA_JS_TESTS_V8
  const auto v8probe = Engine::Probe(EngineKind::kV8);
  CHECK(v8probe.supports_modules && v8probe.supports_promises && v8probe.supports_time_limit,
        "V8 capabilities measured (not assumed)");
#endif
  const auto v8caps = Engine::Probe(EngineKind::kV8);
  CHECK(std::string(ToString(EngineKind::kV8)) == "v8", "ToString(kV8)");
#ifdef ULTRA_JS_TESTS_V8
  CHECK(v8caps.supports_promises && v8caps.supports_modules && !v8caps.engine_version.empty(),
        "V8 probe reports measured capabilities");
#else
  CHECK(!v8caps.supports_promises && !v8caps.engine_version.empty(),
        "V8 probe reports unbuilt honestly");
#endif
  CHECK(Engine::Enumerate().size() == 2, "enumerate lists both kinds");
}

// ---------- 2. Basic evaluation ----------
static void TestEval() {
  auto engine = Engine::Create(kEngine);
  CHECK(engine && engine->Kind() == kEngine, "engine created");
  auto ctx = engine->NewContext();
  CHECK(ctx != nullptr, "context created");
  std::string out, err;
  CHECK(ctx->EvalScript("1 + 2 * 3", &out, &err) && out == "7", "arithmetic");
  CHECK(ctx->EvalScript("['a','b'].join('-')", &out, &err) && out == "a-b", "array/join");
  CHECK(ctx->EvalScript("typeof null", &out, &err) && out == "object",
        "typeof null === object (spec)");
  CHECK(!ctx->EvalScript("throw new TypeError('ultra-boom');", &out, &err),
        "exception returns false");
  CHECK(err.find("TypeError") != std::string::npos && err.find("ultra-boom") != std::string::npos,
        "exception carries TypeError + message");
  CHECK(!ctx->EvalScript("const = ;", &out, &err) && !err.empty(), "syntax error reported");
}

// ---------- 3. Objects, functions, native bindings ----------
static void TestObjectsAndFunctions() {
  auto engine = Engine::Create(kEngine);
  auto ctx = engine->NewContext();
  std::string out, err;
  CHECK(ctx->EvalScript("globalThis.obj = { a: 41, inc() { return this.a + 1; } };", &out, &err),
        "define object");
  Value global = ctx->GlobalObject();
  Value obj;
  CHECK(ctx->GetProperty(global, "obj", &obj), "get global obj");
  CHECK(obj.Type() == ValueType::kObject, "obj typed as object");
  Value a;
  CHECK(ctx->GetProperty(obj, "a", &a) && a.AsNumber() == 41, "property read");
  Value n;
  CHECK(ctx->CreateNumber(43, &n) && ctx->SetProperty(obj, "a", n), "property write");
  CHECK(ctx->GetProperty(obj, "a", &a) && a.AsNumber() == 43, "property write persisted");
  // JS function called from C++
  Value inc;
  CHECK(ctx->EvalScript("globalThis.obj.inc", &out, &err), "eval fn handle");
  CHECK(ctx->GetProperty(obj, "inc", &inc) && inc.Type() == ValueType::kFunction,
        "inc is function");
  Value r;
  CHECK(ctx->Call(inc, obj, {}, &r, &err) && r.AsNumber() == 44,
        "native call into JS function (receiver)");
  // Native binding called from JS
  ctx->DefineNativeFunction(
      "ultraNativeDouble",
      [&ctx](const std::vector<Value>& args) -> Value {
        Value two;
        ctx->CreateNumber(args.empty() ? 0 : args[0].AsNumber() * 2, &two);
        return two;
      },
      1);
  CHECK(ctx->EvalScript("ultraNativeDouble(21)", &out, &err) && out == "42",
        "JS calls native binding");
  // typeof function
  CHECK(ctx->EvalScript("typeof ultraNativeDouble", &out, &err) && out == "function",
        "typeof native fn");
}

// ---------- 4. Promises + microtasks ----------
static void TestPromises() {
  auto engine = Engine::Create(kEngine);
  auto ctx = engine->NewContext();
  std::string out, err;
  // pending: promise عالق (لا resolving تُستدعى أبدًا) — حالة حتمية
  CHECK(ctx->EvalScript("globalThis.hanging = new Promise(() => {});", &out, &err),
        "create hanging promise");
  Value p;
  CHECK(ctx->GetProperty(ctx->GlobalObject(), "hanging", &p), "fetch hanging promise");
  Value v;
  CHECK(ctx->GetPromiseState(p, &v, &err) == PromiseState::kPending,
        "hanging promise stays pending");
  // fulfilled: executor يعمل synchronously، والمُراقِبون عبر .then تعمل كـ microtasks
  CHECK(ctx->EvalScript("globalThis.seen = -1; globalThis.p = new Promise(res => res(42)).then(x "
                        "=> { globalThis.seen = x; return x; });",
                        &out, &err),
        "create promise + reaction");
  CHECK(ctx->GetProperty(ctx->GlobalObject(), "p", &p), "fetch p");
  const size_t ran = ctx->PumpMicrotasks(64);
  CHECK(ran >= 1, "microtasks pumped (reaction job executed)");
  CHECK(ctx->GetPromiseState(p, &v, &err) == PromiseState::kFulfilled, "fulfilled after jobs");
  CHECK(v.AsNumber() == 42, "promise result is 42");
  CHECK(ctx->GetGlobalString("seen", &out) && out == "42", "reaction observed the value");
  // rejected promise path
  CHECK(ctx->EvalScript("globalThis.q = new Promise((_, rej) => rej(new Error('nope'))).then(() => "
                        "{}, e => globalThis.rejmsg = String(e));",
                        &out, &err),
        "create rejecting promise + handler");
  CHECK(ctx->GetProperty(ctx->GlobalObject(), "q", &p), "fetch q");
  ctx->PumpMicrotasks(64);
  CHECK(ctx->GetPromiseState(p, &v, &err) == PromiseState::kFulfilled,
        "rejection handled by .then");
  CHECK(ctx->GetGlobalString("rejmsg", &out) && out.find("nope") != std::string::npos,
        "rejection value delivered");
}

// ---------- 5. ES modules (real files, containment enforced) ----------
static void TestModules() {
  char fixture[] = "/tmp/ultra-js-modules-XXXXXX";
  const char* dir = mkdtemp(fixture);
  if (!dir) {
    CHECK(false, "fixture directory");
    return;
  }
  struct Cleanup {
    std::string root;
    ~Cleanup() { std::filesystem::remove_all(root); }
  } cleanup{dir};
  {
    std::ofstream f(std::string(dir) + "/math.mjs");
    f << "export const double = x => x * 2;\nexport const answer = 21;\n";
  }
  {
    std::ofstream f(std::string(dir) + "/main.mjs");
    f << "import { double, answer } from './math.mjs';\nexport const result = double(answer);\n";
  }
  PermissionPolicy module_policy;
  module_policy.Grant(Permission::kFileSystemRead);
  EngineOptions module_options;
  module_options.module_files = std::make_shared<FileService>(dir, module_policy);
  auto engine = Engine::Create(kEngine, module_options);
  auto ctx = engine->NewContext();
  std::string out, err;
  const std::string src = "import { result } from './main.mjs';\nglobalThis.__result = result;\n";
  CHECK(ctx->EvalModule(src, "main-root.mjs", dir, &out, &err), ("module eval: " + err).c_str());
  CHECK(ctx->GetGlobalString("__result", &out) && out == "42", "module graph executed (42)");
  // traversal escape must be rejected
  const std::string escape = "import { x } from '../../../etc/passwd';\n";
  CHECK(!ctx->EvalModule(escape, "main-root.mjs", dir, &out, &err), "path traversal rejected");
  // nonexistent module must fail, not crash
  const std::string missing = "import { x } from './does-not-exist.mjs';\n";
  CHECK(!ctx->EvalModule(missing, "main-root.mjs", dir, &out, &err), "missing module rejected");
  // bare specifier must fail (no implicit node_modules)
  const std::string bare = "import x from 'lodash';\n";
  CHECK(!ctx->EvalModule(bare, "main-root.mjs", dir, &out, &err), "bare specifier rejected");
  auto denied = Engine::Create(kEngine);
  auto denied_ctx = denied->NewContext();
  CHECK(!denied_ctx->EvalModule(src, "root.mjs", dir, &out, &err),
        "null file policy denies module imports");
  {
    std::ofstream f(std::string(dir) + "/new.mjs");
    f << "export const x=1;";
  }
  module_policy.Deny(Permission::kFileSystemRead);
  CHECK(!ctx->EvalModule("import {x} from './new.mjs'", "revoke.mjs", dir, &out, &err),
        "module reads honor live revocation");
}

// ---------- 6. Memory accounting + limit ----------
static void TestMemory() {
  auto engine = Engine::Create(kEngine);
  auto ctx = engine->NewContext();
  std::string out, err;
  ctx->EvalScript("globalThis.big = new Array(10000).fill('ultra-memory-test');", &out, &err);
  CHECK(engine->HeapSizeBytes() > 0, "heap accounted after allocation");
  CHECK(engine->HeapPeakBytes() >= engine->HeapSizeBytes() || engine->HeapPeakBytes() > 0,
        "peak tracked");
  engine->CollectGarbage();
  // محرك بحد 1MB — يجب أن يفشل تخصيص ضخم بدل إسقاط العملية
  EngineOptions opts;
  opts.memory_limit_bytes = 1024 * 1024;
  auto limited = Engine::Create(kEngine, opts);
  auto lctx = limited->NewContext();
  const bool ok = lctx->EvalScript(
      "globalThis.bomb = []; for (let i = 0; i < 100000; i++) bomb.push(new Array(200).fill('x'));",
      &out, &err);
  CHECK(!ok, "memory limit enforced (allocation refused)");
  CHECK(!err.empty(), "memory limit produced an error message");
}

// ---------- 7. Time limit / interrupt + recovery ----------
static void TestTimeLimitAndRecovery() {
  EngineOptions opts;
  opts.time_limit_ms = 150;
  auto engine = Engine::Create(kEngine, opts);
  auto ctx = engine->NewContext();
  std::string out, err;
  const bool ok = ctx->EvalScript("while (true) {}", &out, &err);
  CHECK(!ok, "infinite loop interrupted by time limit");
  CHECK(engine->InterruptPending() || !err.empty(), "interrupt was requested/observed");
  // المحرك يجب أن يبقى حيًا ويستأنف العمل بعد الـ interrupt
  CHECK(ctx->EvalScript("6 * 7", &out, &err) && out == "42", "engine recovered after interrupt");
}

// ---------- 8. Context isolation + GC function ----------
static void TestIsolationAndGc() {
  auto engine = Engine::Create(kEngine);
  auto a = engine->NewContext();
  auto b = engine->NewContext();
  std::string out, err;
  CHECK(a->EvalScript("globalThis.secret = 'alpha';", &out, &err), "set global in A");
  CHECK(b->EvalScript("typeof globalThis.secret", &out, &err) && out == "undefined",
        "B cannot see A's globals");
  Value foreign;
  b->CreateString("foreign", &foreign);
  CHECK(!a->SetGlobal("cross", foreign), "cross-runtime value rejected");
  Value ignored;
  CHECK(!a->GetProperty(b->GlobalObject(), "secret", &ignored),
        "foreign object property access rejected");
  CHECK(!a->SetProperty(a->GlobalObject(), "bad", foreign), "foreign value assignment rejected");
  InstallGcFunction(*a);
  CHECK(a->EvalScript("gc(); 'collected'", &out, &err) && out == "collected", "gc() runs for real");
}

// ---------- 9. Thread affinity ----------
static void TestThreadAffinity() {
  auto engine = Engine::Create(kEngine);
  auto ctx = engine->NewContext();
  std::string out, err;
  std::atomic<bool> foreign_ok{true};
  std::thread t([&] {
    std::string o2, e2;
    foreign_ok = ctx->EvalScript("1+1", &o2, &e2);  // must be refused
  });
  t.join();
  CHECK(!foreign_ok.load(), "eval from foreign thread refused");
  CHECK(ctx->EvalScript("2+2", &out, &err) && out == "4", "owner thread still works");
}

// ---------- 10. Console binding + full shutdown ----------
static void TestNativeOwnership() {
#ifndef ULTRA_JS_TESTS_V8
  auto ledger = std::make_shared<MemoryLedger>();
  EngineOptions opts;
  opts.ledger = ledger;
  opts.time_limit_ms = 30;
  auto engine = Engine::Create(kEngine, opts);
  std::atomic<bool> stop{false};
  std::thread interrupt([&] {
    while (!stop.load()) {
      engine->RequestInterrupt();
      std::this_thread::yield();
    }
  });
  for (int i = 0; i < 100; ++i) {
    auto ctx = engine->NewContext();
    Value value;
    ctx->CreateString("captured value", &value);
    CHECK(ctx->DefineNativeFunction(
                 "capture", [value](const std::vector<Value>&) { return value; }, 0)
              .IsValid(),
          "native value capture created");
    std::atomic<bool> refused{false};
    std::thread foreign([&] {
      Value ignored;
      refused = !ctx->CreateString("wrong", &ignored) && value.AsString().empty();
    });
    foreign.join();
    CHECK(refused, "factory/value foreign thread refused");
  }
  stop = true;
  interrupt.join();
  engine->Shutdown();
  CHECK(ledger->LiveAllocations() == 0,
        "native capture cycles released and interrupt/creation synchronized");
  auto ctx = engine->NewContext();
  std::string out, err;
  CHECK(ctx->EvalScript("typeof WebAssembly", &out, &err) && out == "undefined",
        "WebAssembly availability measured");
  ctx->DefineNativeFunction(
      "redefine",
      [&](const std::vector<Value>&) {
        for (int i = 0; i < 100; ++i)
          ctx->DefineNativeFunction(
              "inner" + std::to_string(i), [](const std::vector<Value>&) { return Value{}; }, 0);
        Value answer;
        ctx->CreateNumber(42, &answer);
        return answer;
      },
      0);
  CHECK(ctx->EvalScript("redefine()", &out, &err) && out == "42",
        "native callback safe across function-table reallocation");
  CHECK(!ctx->DefineNativeFunction(
                "bad", [](const std::vector<Value>&) { return Value{}; }, -1)
             .IsValid(),
        "invalid native arity refused");
  CHECK(ctx->EvalScript("Promise.resolve().then(()=>{while(true){}});true", &out, &err),
        "unbounded microtask scheduled");
  auto start = std::chrono::steady_clock::now();
  ctx->PumpMicrotasks(8);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1),
        "microtask obeys time limit");
  CHECK(ctx->EvalScript("6*7", &out, &err) && out == "42", "microtask time-limit recovery");
  auto bounded = engine->NewContext();
  bool all_valid = true;
  for (int i = 0; i < 32768; ++i)
    all_valid &= bounded
                     ->DefineNativeFunction(
                         "bounded",
                         [&, i](const std::vector<Value>&) {
                           Value n;
                           bounded->CreateNumber(i, &n);
                           return n;
                         },
                         0)
                     .IsValid();
  CHECK(all_valid, "all signed-16-bit native indices admitted");
  CHECK(!bounded
             ->DefineNativeFunction(
                 "overflow", [](const std::vector<Value>&) { return Value{}; }, 0)
             .IsValid(),
        "native index overflow refused");
  CHECK(bounded->EvalScript("bounded()", &out, &err) && out == "32767",
        "last native index calls the right function");
#endif
}
static void TestBindingsLifecycle() {
  auto engine = Engine::Create(kEngine);
  auto ctx = engine->NewContext();
  InstallConsole(*ctx);
  std::string out, err;
  CHECK(ctx->EvalScript("console.log('ultra-conformance-suite'); 'ok'", &out, &err) && out == "ok",
        "console.log works");
  engine->Shutdown();
}

int main() {
  const uint64_t ledger_before = MemoryLedger::Instance().LiveAllocations();
  std::fprintf(stderr, "[t] TestProbe\n");
  TestProbe();
  std::fprintf(stderr, "[t] TestEval\n");
  TestEval();
  std::fprintf(stderr, "[t] TestObjectsAndFunctions\n");
  TestObjectsAndFunctions();
  std::fprintf(stderr, "[t] TestPromises\n");
  TestPromises();
  std::fprintf(stderr, "[t] TestModules\n");
  TestModules();
  std::fprintf(stderr, "[t] TestMemory\n");
  TestMemory();
  std::fprintf(stderr, "[t] TestTimeLimitAndRecovery\n");
  TestTimeLimitAndRecovery();
  std::fprintf(stderr, "[t] TestIsolationAndGc\n");
  TestIsolationAndGc();
  std::fprintf(stderr, "[t] TestThreadAffinity\n");
  TestThreadAffinity();
  std::fprintf(stderr, "[t] TestBindingsLifecycle\n");
  TestBindingsLifecycle();
  TestNativeOwnership();
  const uint64_t ledger_after = MemoryLedger::Instance().LiveAllocations();
  CHECK(ledger_after <= ledger_before + 8, "no meaningful JS heap leaks across the suite");
  if (g_fail == 0) {
    std::fprintf(stderr, "ALL JS ENGINE TESTS PASSED\n");
    return 0;
  }
  std::fprintf(stderr, "%d JS ENGINE TEST(S) FAILED\n", g_fail);
  return 1;
}
