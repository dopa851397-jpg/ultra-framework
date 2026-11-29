// Ultra L1 Audit — تحقق مباشر من واجهة V8 الحقيقية عبر ultra_v8_c.h (بلا رؤوس V8).
// يُسجِّل كل فحص سطرًا "PASS|FAIL [name] detail" ويُرجع عدد الإخفاقات (0 = L1 سليمة).
// التشغيل: ULTRA_ICU_DATA_DIR=<out/Release> ./l1_audit
#include "ultra_v8_c.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <thread>
#include <filesystem>
using namespace std;
static int g_pass = 0, g_fail = 0;
static void ok(bool cond, const char* name, const string& detail = "") {
  std::fprintf(stderr, "%s [%s] %s\n", cond ? "PASS" : "FAIL", name, detail.c_str());
  cond ? ++g_pass : ++g_fail;
}
// كل السلاسل المُعادة من النواة (نتائج التقييم والأخطاء) تُحرر بـ ultra_v8_string_free.
static string eval_exact(ultra_v8_context* ctx, const char* src, int* ok_out, string* err_out) {
  int ok = -1; char* err = nullptr;
  char* r = ultra_v8_context_eval_script(ctx, src, std::strlen(src), &ok, &err);
  if (ok_out) *ok_out = ok;
  if (err_out) { *err_out = err ? err : ""; if (err) ultra_v8_string_free(err); }
  string out; if (r) { out = r; ultra_v8_string_free(r); }
  return out;
}
extern "C" ultra_v8_value* ultra_native_boom_thunk(void* userdata,
                                                  const ultra_v8_value* const* args,
                                                  size_t argc) {
  auto* c = static_cast<ultra_v8_context*>(userdata);
  (void)args; (void)argc;
  if (c) ultra_v8_context_set_native_throw(c, "boom-from-native", std::strlen("boom-from-native"));
  return nullptr;  // NULL + رسالة في set_native_throw ⇒ V8 يرمي الاستثناء بعد عودة الدالة
}

extern "C" ultra_v8_value* ultra_native_add_thunk(void* userdata,
                                                  const ultra_v8_value* const* args,
                                                  size_t argc) {
  auto* c = static_cast<ultra_v8_context*>(userdata);
  if (argc != 2 || !c) return nullptr;
  double a = ultra_v8_value_as_number(args[0]);
  double b = ultra_v8_value_as_number(args[1]);
  return ultra_v8_value_number(c, a + b);
}

int main() {
  std::fprintf(stderr, "=== Ultra L1 Audit — ultra_v8_c.h against real V8 ===\n");
  std::fprintf(stderr, "engine version: %s\n", ultra_v8_engine_version());

  // 1) دورة حياة المحرك والسياق
  ultra_v8_engine* e = ultra_v8_engine_create("l1-audit", 0, 0);
  ok(e != nullptr, "engine-create");
  ultra_v8_context* ctx = e ? ultra_v8_context_new(e) : nullptr;
  ok(ctx != nullptr, "context-new");

  // 2) تقييم أساسي + استرجاع النص
  int okc = -1; string err;
  string r = eval_exact(ctx, "21 * 2", &okc, &err);
  ok(okc == ULTRA_V8_EVAL_OK && r == "42", "eval-basic", "result=" + r);

  // 3) خطأ نحوي — ok=0، رسالة غير فارغة
  okc = -1; r = eval_exact(ctx, "this is not js @#$", &okc, &err);
  ok(okc == ULTRA_V8_EVAL_EXCEPTION && !err.empty(), "eval-syntax-error", err);

  // 4) استثناء في التنفيذ — الرسالة تذكر نوع الخطأ
  okc = -1; r = eval_exact(ctx, "new Array(-1)", &okc, &err);
  ok(okc == ULTRA_V8_EVAL_EXCEPTION && err.find("RangeError") != string::npos, "eval-runtime-throw", err);

  // 5) ألفة الخيط: سياق من خيط آخر يُرفض، والأصل حيّ بعدها
  {
    std::atomic<int> foreign_outcome{999};
    std::thread t([&] {
      int ok2 = -1; char* e2 = nullptr;
      char* rr = ultra_v8_context_eval_script(ctx, "1", 1, &ok2, &e2);
      foreign_outcome = ok2;
      if (rr) ultra_v8_string_free(rr);
      if (e2) ultra_v8_string_free(e2);
    });
    t.join();
    ok(foreign_outcome == ULTRA_V8_EVAL_INTERNAL, "thread-affinity-refused", "ok=" + to_string(foreign_outcome.load()));
    okc = -1; r = eval_exact(ctx, "6 * 7", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && r == "42", "engine-alive-after-foreign-thread", r);
  }

  // 6) microtasks: ضخ صريح + استرجاع عبر القيم
  {
    okc = -1; r = eval_exact(ctx, "globalThis.__pumped='none'; Promise.resolve().then(()=>{globalThis.__pumped='yes'}); 0;", &okc, &err);
    size_t pumped = ultra_v8_context_pump_microtasks(ctx, 8);
    okc = -1; string after = eval_exact(ctx, "globalThis.__pumped", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && after == "yes" && pumped >= 1, "microtask-pump", "pumped=" + to_string(pumped) + " after=" + after);
  }

  // 7) قيمة Promise: النوع/الحالة/القيمة بعد الضخ
  {
    okc = -1; r = eval_exact(ctx, "globalThis.__pr = Promise.resolve(42); 0;", &okc, &err);
    ultra_v8_context_pump_microtasks(ctx, 8);
    ultra_v8_value* g = ultra_v8_global_object(ctx);
    ultra_v8_value* pr = nullptr;
    int got = ultra_v8_object_get(ctx, g, "__pr", 4, &pr);
    int type = pr ? ultra_v8_value_type(pr) : -1;
    ultra_v8_value* pv = nullptr;
    int st = pr ? ultra_v8_value_promise_state(ctx, pr, &pv) : -1;
    double num = pv ? ultra_v8_value_as_number(pv) : -1;
    ok(got == 1 && type == ULTRA_V8_TYPE_PROMISE && st == ULTRA_V8_PROMISE_FULFILLED && num == 42.0,
       "promise-fulfilled-via-c-api", "type=" + to_string(type) + " state=" + to_string(st) + " value=" + to_string(num));
    if (pv) ultra_v8_value_release(pv);
    if (pr) ultra_v8_value_release(pr);
    if (g) ultra_v8_value_release(g);
  }

  // 8) رفض Promise بدون معالج بجانب مهمة مجدولة — لا إجهاض، الضخ ينفّذ المهمة المجدولة
  {
    okc = -1; r = eval_exact(ctx, "Promise.reject(new Error('x')); Promise.resolve(42).then(function(v){ globalThis.__p = v; }); 0;", &okc, &err);
    size_t pumped = ultra_v8_context_pump_microtasks(ctx, 8);
    int okv = -1; string g = eval_exact(ctx, "String(globalThis.__p)", &okv, &err);
    ok(okc == ULTRA_V8_EVAL_OK && pumped >= 1 && okv == ULTRA_V8_EVAL_OK && g == "42",
       "unhandled-rejection-no-crash", "pumped=" + to_string(pumped) + " __p=" + g);
  }

  // 9) GC حقيقي: الذاكرة مسجلة، peak ≥ 0، واستدعاء GC بلا انهيار
  {
    okc = -1; r = eval_exact(ctx, "var a=[]; for(var i=0;i<2000;i++) a.push(new Array(256).fill('y'+i)); a.length;", &okc, &err);
    ultra_v8_engine_collect_garbage(e);
    size_t heap = ultra_v8_engine_heap_size_bytes(e);
    size_t peak = ultra_v8_engine_heap_peak_bytes(e);
    ok(okc == ULTRA_V8_EVAL_OK && heap > 0 && peak >= heap, "gc-and-heap-accounting",
       "heap=" + to_string(heap) + " peak=" + to_string(peak));
  }

  // 10) دالة native حقيقية: ضرب وسيطين عبر الحد مع userdata=ctx
  {
    ultra_v8_value* fn = ultra_v8_context_define_native_function(
        ctx, "ultraNativeAdd", std::strlen("ultraNativeAdd"), &ultra_native_add_thunk, 2, ctx, nullptr);
    ok(fn != nullptr, "native-function-defined", "");
    if (fn) ultra_v8_value_release(fn);
    okc = -1; r = eval_exact(ctx, "ultraNativeAdd(19, 23)", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && r == "42", "native-function-call", r);
    okc = -1; r = eval_exact(ctx, "ultraNativeAdd('not-a-number', 23)", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && r == "NaN", "native-function-bad-input-nan", r);
    // 10b) رمي من داخل native يعبر الحد ويصل JS كاستثناء
    ultra_v8_value* fn2 = ultra_v8_context_define_native_function(
        ctx, "ultraNativeBoom", std::strlen("ultraNativeBoom"), &ultra_native_boom_thunk, 0, ctx, nullptr);
    ok(fn2 != nullptr, "native-throw-function-defined", "");
    if (fn2) ultra_v8_value_release(fn2);
    okc = -1; r = eval_exact(ctx, "try { ultraNativeBoom(); 'no-throw' } catch (e) { 'caught:' + e.message }", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && r == "caught:boom-from-native", "native-throw-reaches-js", r);
  }

  // 11) TerminateExecution عبر حد زمني + استعادة
  {
    ultra_v8_engine* tl = ultra_v8_engine_create("l1-timelimit", 0, 150);
    ultra_v8_context* c2 = tl ? ultra_v8_context_new(tl) : nullptr;
    okc = -1; r = eval_exact(c2, "while (true) {}", &okc, &err);
    bool interrupted = (okc != ULTRA_V8_EVAL_OK) && err.find("execution terminated") != string::npos;
    if (!interrupted) std::fprintf(stderr, "[audit-detail] time-limit err=%s\n", err.c_str());
    okc = -1; string rec = eval_exact(c2, "6 * 7", &okc, &err);
    ok(interrupted && okc == ULTRA_V8_EVAL_OK && rec == "42", "time-limit-terminate-and-recover",
       "interrupted=" + string(interrupted ? "1" : "0") + " recovery=" + rec);
    ultra_v8_context_dispose(c2);
    ultra_v8_engine_destroy(tl);
  }

  // 12) حد ذاكرة 1MB: التخصيص يُرفض بلا إسقاط العملية (NearHeapLimitCallback + slack)
  {
    ultra_v8_engine* ml = ultra_v8_engine_create("l1-memlimit", 1024 * 1024, 0);
    ultra_v8_context* c3 = ml ? ultra_v8_context_new(ml) : nullptr;
    okc = -1; r = eval_exact(c3, "globalThis.bomb=[]; for (var i = 0; i < 100000; i++) bomb.push(new Array(200).fill('x'));", &okc, &err);
    uint64_t oom = ultra_v8_engine_oom_near_limit_count(ml);
    ok(okc != ULTRA_V8_EVAL_OK && !err.empty() && oom >= 1, "memory-limit-enforced",
       "oom NearHeapLimitCallback x" + to_string(oom));
    ultra_v8_context_dispose(c3);
    ultra_v8_engine_destroy(ml);
  }

  // 13) set_memory_limit بعد الإنشاء: no-op موثق — last_error يبلّغ بأمانة
  {
    ultra_v8_engine* sl = ultra_v8_engine_create("l1-setlimit", 0, 0);
    ultra_v8_engine_set_memory_limit(sl, 1024);
    const char* e4 = ultra_v8_engine_last_error(sl);
    bool reported = e4 && std::strstr(e4, "memory limit") != nullptr;
    ok(reported, "set-memory-limit-after-create-honest", e4 ? e4 : "(null)");
    ultra_v8_engine_destroy(sl);
  }

  // 14) القيم: retain/release/استنساخ/تحرير مزدوج آمن
  {
    ultra_v8_value* v = ultra_v8_value_number(ctx, 42);
    ultra_v8_value* retained = ultra_v8_value_retain(v);
    ultra_v8_value* cloned = ultra_v8_value_clone(v);
    ultra_v8_value_release(retained);
    ultra_v8_value_release(v);
    double num = ultra_v8_value_as_number(cloned);
    ultra_v8_value_release(cloned);
    ultra_v8_value_release(nullptr);  // يجب أن يكون آمنًا
    ok(num == 42.0, "value-retain-release-clone", "num=" + to_string(num));
    // تحرير من خيط آخر بعد retain
    ultra_v8_value* v2 = ultra_v8_value_string(ctx, "x", 1);
    std::thread t([v2] { ultra_v8_value_release(v2); });
    t.join();
    ok(true, "value-release-from-foreign-thread", "");
  }

  // 15) وحدات ES: تقييم وحدة بسيطة
  {
    okc = -1; r = ""; char* errm = nullptr;
    char* rr = ultra_v8_context_eval_module(ctx, "export const answer = 40 + 2; globalThis.__moduleResult = answer;",
                                            std::strlen("export const answer = 40 + 2; globalThis.__moduleResult = answer;"),
                                            "l1_audit.mjs", std::filesystem::current_path().c_str(), &okc, &errm);
    if (rr) ultra_v8_string_free(rr);
    if (errm) { r = errm; ultra_v8_string_free(errm); }
    ok(okc == ULTRA_V8_EVAL_OK, "module-eval", r);
    okc = -1; string chk = eval_exact(ctx, "globalThis.__moduleResult", &okc, &err);
    ok(okc == ULTRA_V8_EVAL_OK && chk == "42", "module-side-effect-visible", chk);
  }

  // 16) التخلص المزدوج — idempotent ولا إجهاض
  ultra_v8_context_dispose(ctx);
  ultra_v8_context_dispose(ctx);
  ultra_v8_engine_shutdown(e);
  ultra_v8_engine_shutdown(e);
  ultra_v8_engine_destroy(e);
  ok(true, "double-dispose-shutdown-idempotent", "no crash");

  std::fprintf(stderr, "=== L1-AUDIT-SUMMARY passed=%d failed=%d ===\n", g_pass, g_fail);
  return g_fail & 0xff;
}
