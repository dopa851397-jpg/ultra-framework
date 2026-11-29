// قياس مقابل بين محركَي ultra::js بنفس السيناريو وعلى نفس المضيف.
// ليس معيار صناعة — أداة مقارنة محلية لقياس الفرق فقط، تُشغَّل يدويًا:
//   ./bench_engines quickjs
//   ./bench_engines v8
#include "ultra/js/engine.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

using namespace ultra::js;
static double NowMs() {
  return std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: bench_engines <quickjs|v8>\n"); return 2; }
  EngineKind kind = std::strcmp(argv[1], "v8") == 0 ? EngineKind::kV8 : EngineKind::kQuickJS;
  const char* name = kind == EngineKind::kV8 ? "v8" : "quickjs";

  // 1) زمن إنشاء/تدمير المحرك (10 دورات)
  double create_total = 0.0;
  for (int i = 0; i < 10; ++i) {
    const double t0 = NowMs();
    auto engine = Engine::Create(kind);
    if (!engine) { std::fprintf(stderr, "engine create failed for %s\n", name); return 1; }
    engine->Shutdown();
    create_total += NowMs() - t0;
  }
  std::printf("%s create_destroy_ms_avg=%.3f\n", name, create_total / 10.0);

  auto engine = Engine::Create(kind);
  if (!engine) return 1;
  auto ctx = engine->NewContext();
  if (!ctx) { std::fprintf(stderr, "context failed\n"); return 1; }

  // 2) eval صغير 1000 مرة
  const double t1 = NowMs();
  for (int i = 0; i < 1000; ++i) {
    if (!ctx->EvalScript("1+2*3", nullptr, nullptr)) { std::fprintf(stderr, "eval failed\n"); return 1; }
  }
  std::printf("%s eval_1k_ms=%.3f\n", name, NowMs() - t1);

  // 3) حساب: fib(24) (نفس السكربت حرفيًا على المحركين)
  const char* fib = "function fib(n){ return n < 2 ? n : fib(n-1) + fib(n-2); } fib(24);";
  const double t2 = NowMs();
  if (!ctx->EvalScript(fib, nullptr, nullptr)) { std::fprintf(stderr, "fib eval failed\n"); return 1; }
  const double fib_ms = NowMs() - t2;
  std::printf("%s fib24_ms=%.3f\n", name, fib_ms);

  // 4) كائن + حلقة (سلة مهملات حقيقية)
  const char* loop = "var s = 0; for (var i = 0; i < 200000; i++) { s += ({a: i, b: 'x' + i}).a; } s;";
  const double t3 = NowMs();
  if (!ctx->EvalScript(loop, nullptr, nullptr)) { std::fprintf(stderr, "loop eval failed\n"); return 1; }
  std::printf("%s loop200k_ms=%.3f\n", name, NowMs() - t3);

  // 5) ذاكرة المحرك بعد الحمل + استدعاء GC
  std::printf("%s heap_bytes=%llu\n", name, (unsigned long long)engine->HeapSizeBytes());
  const double t4 = NowMs();
  engine->CollectGarbage();
  std::printf("%s gc_ms=%.3f\n", name, NowMs() - t4);

  engine->Shutdown();
  return 0;
}
