// Ultra V8 Engine — النواة (جانب libc++/clang hermetic). لا تُبنى بأي مترجم آخر.
// تُجمَّع عبر tools/engine/build_v8core.sh إلى libultra_v8core.a، وتُستهلك من v8_ultra
// (جانب Ultra) عبر ultra_v8_c.h فقط — لا يظهر أي رمز C++ في الواجهة.
//
// نموذج التنفيذ:
//   * مثيل V8 واحد لكل العملية (InitializePlatform/InitializeICU لا تُكرر).
//   * Isolate واحد لكل ultra_v8_engine؛ Context واحد لكل ultra_v8_context.
//   * Microtasks: سياسة kExplicit — الوحدات/السكربتات لا تشغّل reactions تلقائيًا أثناء التقييم،
//     بل تُضخ صراحة عبر ultra_v8_context_pump_microtasks (مطابق لدلالات QuickJS backend
//     في هذا المستودع: PumpMicrotasks(max_jobs) ينفّذ ويُرجع العدد). max_jobs يقيّد عدد
//     «جولات الاستنزاف»؛ V8 لا يوفر واجهة لتنفيذ N مهمة بالضبط — كل checkpoint يفرغ الطابور.
//     العدّاد: SetPromiseHook(kBefore) طوال الضخ — يُرجع عدد مهام promise المنفذة
//     (الحد الأدنى الصادق: V8 لا يوفر عدّادًا عامًا لمهام queueMicrotask المجرّدة).
//   * حدود: حد الذاكرة عبر ResourceConstraints + NearHeapLimitCallback يكسر التنفيذ
//     (TerminateExecution) بدل الإجهاض — يُحصى في oom_near_limit_count.
//     الحد الزمني عبر خيط مراقبة (DeadlineGuard) يستدعي TerminateExecution من خيط آخر
//     (مسموح موثق رسميًا) مع epoch لتفادي قتـل eval لاحق.
//   * Termination: بعد أي eval نعيد CancelTerminateExecution — المحرك يستعيد عافيته.
//   * ES Modules: التحقق من المسار صارم ( realpath داخل base_dir فقط، رفض bare specifiers،
//     رفض الإفلات عبر ../) — مطابق لدلالات QuickJS backend في هذا المستودع.
#include "ultra_v8_c.h"

#include "libplatform/libplatform.h"
#include "v8.h"
#include "v8-initialization.h"
#include "v8-version.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <unistd.h>
#include <libgen.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <limits.h>

using namespace v8;

// ---------- بنى داخلية ----------
struct ultra_v8_engine {
  Isolate* isolate = nullptr;
  v8::ArrayBuffer::Allocator* array_buffer_allocator = nullptr;  // يُحرر بعد Dispose
  bool heap_limit_active = false;
  std::atomic<size_t> heap_peak{0};
  std::atomic<uint64_t> interrupt_count{0};
  std::atomic<uint64_t> oom_near_limit{0};
  std::atomic<bool> interrupt_requested{false};
  std::atomic<uint64_t> eval_epoch{0};
  std::atomic<uint64_t> eval_deadline_ms{0};
  size_t memory_limit_bytes = 0;
  uint64_t time_limit_ms = 0;
  std::thread::id thread_id;
  std::mutex err_mutex;
  std::string last_error;
  std::vector<ultra_v8_context*> contexts;
  // سجل كل السياقات المُنشأة (لا يُمسح عند dispose) — الهيكل يبقى صالحًا حتى destroy (idempotent)
  std::vector<ultra_v8_context*> all_contexts;
  std::mutex values_mutex;
  std::vector<ultra_v8_value*> values;   // كل القيم الحية (لإنهاء آمن)
};

struct ultra_v8_context {
  ultra_v8_engine* engine = nullptr;
  Global<Context> context;
  std::string pending_native_throw;   // يلتقطها NativeTrampoline بعد عودة cb native
  std::thread::id thread_id;
  std::vector<void*> native_entries;                                     // NativeEntry* (تُحرر عند الـ dispose)
  std::unordered_map<std::string, Global<Module>> module_cache;          // canonical path → module
  std::string module_base_dir;                                           // أثناء EvalModule فقط
  size_t pump_promise_hooks = 0;
  bool disposed = false;
};

// كل قيمة تُثبّت سياقها (realm) كما في QuickJS wrap — لا يمكن الوصول لقيمة بعد موت عالمها.
struct ultra_v8_value {
  ultra_v8_engine* engine = nullptr;
  Isolate* isolate = nullptr;
  Global<Context> context;
  Global<Value> global;
  std::atomic<int> refs{1};
  bool borrowed = false;   // عرض فقط (وسائط native callback) — لا تُسجل ولا تمسّ الكومة
  bool released = false;
};

struct NativeEntry {
  ultra_v8_native_fn cb = nullptr;
  void* userdata = nullptr;
  void (*userdata_release)(void*) = nullptr;
};


namespace {

uint64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// مؤشر المحرك الجاري حله (للـ module resolution callback التي لا تحمل data).
thread_local ultra_v8_context* g_resolving_context = nullptr;
// السياق المستدعى native أثناء التنفيذ (تُضبط حول كل eval/call على هذا الخيط).
thread_local ultra_v8_context* g_native_call_context = nullptr;

// ---------- تهيئة V8 على مستوى العملية (مرة واحدة) ----------
std::mutex g_v8_init_mutex;
bool g_v8_ready = false;
std::string g_v8_init_note;   // ما نجح فعلًا في التهيئة (للتشخيص الصادق)

bool FileExists(const std::string& p) {
  struct stat st{};
  return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string DirNameOf(const char* path) {
  char buf[PATH_MAX];
  std::snprintf(buf, sizeof buf, "%s", path);
  return std::string(::dirname(buf));
}

std::string CanonicalDir(const char* dir) {
  char buf[PATH_MAX];
  if (!::realpath(dir, buf)) return {};
  struct stat st{};
  if (::stat(buf, &st) != 0 || !S_ISDIR(st.st_mode)) return {};
  return std::string(buf);
}

bool IcuTry(const std::string& data_file) {
  if (!FileExists(data_file)) return false;
  return v8::V8::InitializeICU(data_file.c_str());
}

bool InitializeV8Once(std::string* note) {
  std::lock_guard<std::mutex> lk(g_v8_init_mutex);
  if (g_v8_ready) { *note = g_v8_init_note; return true; }

  // ICU: محاولات مرتبة — env، بجانب التنفيذ، cwd، ثم الافتراضي المرافق.
  bool icu_ok = false;
  std::string icu_note;
  if (const char* env_dir = ::getenv("ULTRA_ICU_DATA_DIR")) {
    std::string cand = std::string(env_dir) + "/icudtl.dat";
    if (IcuTry(cand)) { icu_ok = true; icu_note = "env:ULTRA_ICU_DATA_DIR/icudtl.dat"; }
  }
  if (!icu_ok) {
    char exe[PATH_MAX];
    ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
      exe[n] = '\0';
      std::string cand = DirNameOf(exe) + "/icudtl.dat";
      if (IcuTry(cand)) { icu_ok = true; icu_note = "exe-side icudtl.dat"; }
      else if (v8::V8::InitializeICUDefaultLocation(exe, getenv("ULTRA_ICU_DATA_FILE"))) {
        icu_ok = true; icu_note = "InitializeICUDefaultLocation(exe)";
      }
    }
  }
  if (!icu_ok) {
    // V8_ROOT env (أداة بناء) — جرّب $V8_ROOT/out/Release/icudtl.dat
    if (const char* v8_root = ::getenv("V8_ROOT")) {
      std::string cand = std::string(v8_root) + "/out/Release/icudtl.dat";
      if (IcuTry(cand)) { icu_ok = true; icu_note = "V8_ROOT/out/Release/icudtl.dat"; }
    }
  }
  if (!icu_ok && IcuTry("icudtl.dat")) { icu_ok = true; icu_note = "cwd icudtl.dat"; }
  if (!icu_ok && IcuTry("/usr/share/icu/icudtl.dat")) { icu_ok = true; icu_note = "/usr/share/icu/icudtl.dat"; }
  if (!icu_ok && v8::V8::InitializeICU(nullptr)) { icu_ok = true; icu_note = "InitializeICU(nullptr)"; }

  std::unique_ptr<v8::Platform> platform = v8::platform::NewDefaultPlatform();
  v8::V8::InitializePlatform(platform.release());  // V8 تتملك المنصة حتى Dispose
  v8::V8::Initialize();

  g_v8_init_note = std::string("icu:") + (icu_ok ? icu_note : "NOT-FOUND(Intl may be degraded)");
  g_v8_ready = true;
  *note = g_v8_init_note;
  return true;
}

std::string Utf8Of(Isolate* isolate, Local<String> str) {
  if (str.IsEmpty()) return {};
  String::Utf8Value v(isolate, str);
  return *v ? std::string(*v, static_cast<size_t>(v.length())) : std::string();
}

std::string ExceptionText(Isolate* isolate, Local<Context> context, Local<Value> exception) {
  if (exception.IsEmpty()) return "<unknown exception>";
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  std::string out;
  Local<String> core;
  if (exception->ToString(context).ToLocal(&core)) out = Utf8Of(isolate, core);
  else out = "<unprintable exception>";
  if (exception->IsObject()) {
    Local<Object> obj = exception.As<Object>();
    Local<Value> stack_v;
    if (obj->Get(context, v8::String::NewFromUtf8Literal(isolate, "stack")).ToLocal(&stack_v) &&
        stack_v->IsString()) {
      out += "\n";
      out += Utf8Of(isolate, stack_v.As<String>());
    }
  }
  return out;
}

// ---------- ضبط الموعد النهائي (watchdog) ----------
class DeadlineGuard {
 public:
  DeadlineGuard(ultra_v8_engine* e, uint64_t limit_ms) : e_(e) {
    if (!e_->isolate || limit_ms == 0) return;
    epoch_ = e_->eval_epoch.fetch_add(1, std::memory_order_relaxed) + 1;
    const uint64_t dl = NowMs() + limit_ms;
    e_->eval_deadline_ms.store(dl, std::memory_order_relaxed);
    armed_ = true;
    worker_ = std::thread([this, dl, epoch = epoch_]() {
      for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (e_->eval_epoch.load(std::memory_order_relaxed) != epoch) return;  // انتهت جلسة التقييم
        if (e_->eval_deadline_ms.load(std::memory_order_relaxed) != dl) return;
        if (NowMs() >= dl) {
          e_->interrupt_requested.store(true, std::memory_order_relaxed);
          e_->interrupt_count.fetch_add(1, std::memory_order_relaxed);
          e_->isolate->TerminateExecution();
          return;
        }
      }
    });
  }
  ~DeadlineGuard() {
    e_->eval_epoch.fetch_add(1, std::memory_order_relaxed);
    e_->eval_deadline_ms.store(0, std::memory_order_relaxed);
    if (armed_ && worker_.joinable()) worker_.join();
  }
  DeadlineGuard(const DeadlineGuard&) = delete;
  DeadlineGuard& operator=(const DeadlineGuard&) = delete;
 private:
  ultra_v8_engine* e_;
  std::thread worker_;
  uint64_t epoch_ = 0;
  bool armed_ = false;
};

void SampleHeapPeak(ultra_v8_engine* e) {
  if (!e || !e->isolate) return;
  v8::HeapStatistics stats;
  e->isolate->GetHeapStatistics(&stats);
  const size_t cur = static_cast<size_t>(stats.total_heap_size());
  size_t peak = e->heap_peak.load(std::memory_order_relaxed);
  while (cur > peak &&
         !e->heap_peak.compare_exchange_weak(peak, cur, std::memory_order_relaxed)) {}
}

}  // namespace

namespace {
void SetErr(ultra_v8_engine* e, const std::string& msg) {
  std::lock_guard<std::mutex> lk(e->err_mutex);
  e->last_error = msg;
}

void RegisterValue(ultra_v8_engine* e, ultra_v8_value* v) {
  std::lock_guard<std::mutex> lk(e->values_mutex);
  e->values.push_back(v);
}

void UnregisterValue(ultra_v8_engine* e, ultra_v8_value* v) {
  std::lock_guard<std::mutex> lk(e->values_mutex);
  for (size_t i = 0; i < e->values.size(); ++i) {
    if (e->values[i] == v) { e->values.erase(e->values.begin() + i); return; }
  }
}

ultra_v8_value* FromGlobal(ultra_v8_engine* engine, Local<Context> context, Local<Value> v) {
  auto* out = new (std::nothrow) ultra_v8_value();
  if (!out) return nullptr;
  out->engine = engine;
  out->isolate = engine->isolate;
  out->context.Reset(engine->isolate, context);
  out->global.Reset(engine->isolate, v);
  RegisterValue(engine, out);
  return out;
}

ultra_v8_value* BorrowedFrom(ultra_v8_engine* engine, Local<Context> context, Local<Value> v,
                             ultra_v8_value* out) {
  out->engine = engine;
  out->isolate = engine->isolate;
  out->context.Reset(engine->isolate, context);
  out->global.Reset(engine->isolate, v);
  out->borrowed = true;
  return out;
}

Local<Value> ToLocal(ultra_v8_value* v) {
  return v ? Local<Value>::New(v->isolate, v->global) : Local<Value>();
}
Local<Context> ContextOf(ultra_v8_value* v) {
  return v ? Local<Context>::New(v->isolate, v->context) : Local<Context>();
}

int TypeOfLocal(Isolate* isolate, Local<Value> v) {
  if (v.IsEmpty()) return ULTRA_V8_TYPE_UNDEFINED;
  if (v->IsUndefined()) return ULTRA_V8_TYPE_UNDEFINED;
  if (v->IsNull()) return ULTRA_V8_TYPE_NULL;
  if (v->IsBoolean()) return ULTRA_V8_TYPE_BOOLEAN;
  if (v->IsNumber()) return ULTRA_V8_TYPE_NUMBER;
  if (v->IsString()) return ULTRA_V8_TYPE_STRING;
  if (v->IsBigInt()) return ULTRA_V8_TYPE_BIGINT;
  if (v->IsPromise()) return ULTRA_V8_TYPE_PROMISE;
  if (v->IsFunction()) return ULTRA_V8_TYPE_FUNCTION;
  if (v->IsSymbol()) return ULTRA_V8_TYPE_SYMBOL;
  if (v->IsNativeError()) return ULTRA_V8_TYPE_ERROR;
  return ULTRA_V8_TYPE_OBJECT;
}

// استرجاع سياق V8 من ultra_v8_context (مع HandleScope وChecks).
struct ContextScope {
  Isolate* isolate;
  Isolate::Scope iscope;
  HandleScope hs;
  Local<Context> ctx;
  ContextScope(ultra_v8_context* c)
      : isolate(c->engine->isolate),
        iscope(isolate),
        hs(isolate),
        ctx(Local<Context>::New(isolate, c->context)) {}
};

std::string RealPathFile(const std::string& p) {
  char buf[PATH_MAX];
  if (!::realpath(p.c_str(), buf)) return {};
  struct stat st{};
  if (::stat(buf, &st) != 0 || !S_ISREG(st.st_mode)) return {};
  return std::string(buf);
}

std::string NormPathJoin(const std::string& dir, const std::string& rel) {
  std::string joined = dir;
  if (!joined.empty() && joined.back() != '/') joined += '/';
  joined += rel;
  // تبسيط ../ و ./ يدويًا (realpath يتطلب وجود الملف؛ نريد تطبيعًا قبله)
  std::vector<std::string> parts;
  std::string cur;
  for (char ch : joined) {
    if (ch == '/') {
      if (!cur.empty()) { parts.push_back(cur); cur.clear(); }
    } else cur.push_back(ch);
  }
  if (!cur.empty()) parts.push_back(cur);
  std::vector<std::string> out;
  for (auto& p : parts) {
    if (p == ".") continue;
    if (p == "..") {
      if (!out.empty()) out.pop_back();
      continue;
    }
    out.push_back(p);
  }
  std::string res;
  for (auto& p : out) { res += '/'; res += p; }
  return res.empty() ? "/" : res;
}

bool PathWithinBase(const std::string& file_real, const std::string& base_real) {
  if (file_real == base_real) return true;
  const std::string prefix = base_real.back() == '/' ? base_real : base_real + "/";
  return file_real.compare(0, prefix.size(), prefix) == 0;
}

std::string ParentDirOf(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

// يطابق دلالات QuickJS: specifier نسبي/مطلق فقط؛ bare specifiers مرفوضة؛
// الهدف يجب أن يكون realpath داخل base_dir (وإلا رفض).
std::string SecureResolveModule(const std::string& specifier, const std::string& referrer_name,
                                const std::string& base_dir) {
  std::string combined;
  if (!specifier.empty() && specifier[0] == '/') {
    combined = specifier;
  } else if (specifier.compare(0, 2, "./") == 0 || specifier.compare(0, 3, "../") == 0) {
    std::string base_file = referrer_name;
    if (base_file.empty() || base_file[0] != '/') base_file = base_dir + "/" + base_file;
    combined = ParentDirOf(base_file) + "/" + specifier;
  } else {
    return {};  // bare specifier — لا يوجد node_modules ضمني في Ultra
  }
  const std::string norm = NormPathJoin("", combined);
  const std::string real = RealPathFile(norm);
  if (real.empty()) return {};
  if (!PathWithinBase(real, base_dir)) return {};
  return real;
}

bool ReadFileUtf8(const std::string& path, std::string* out, size_t max_bytes) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f) return false;
  const std::streamoff sz = f.tellg();
  if (sz <= 0 || static_cast<size_t>(sz) > max_bytes) return false;
  out->resize(static_cast<size_t>(sz));
  f.seekg(0);
  f.read(&(*out)[0], sz);
  return static_cast<bool>(f);
}
}  // namespace

// ======================= المحرك =======================
extern "C" const char* ultra_v8_engine_version(void) {
  // مشتقة من رؤوس V8 المبنية فعليًا — لا تُحدَّث يدويًا (درس بين 554b79fc → 3cf8db6c)
  static const std::string kVersion =
      std::to_string(V8_MAJOR_VERSION) + "." + std::to_string(V8_MINOR_VERSION) + "." +
      std::to_string(V8_BUILD_NUMBER);
  return kVersion.c_str();
}

extern "C" ultra_v8_engine* ultra_v8_engine_create(const char* diagnostic_name,
                                                   size_t memory_limit_bytes,
                                                   uint64_t time_limit_ms) {
  std::string note;
  if (!InitializeV8Once(&note)) return nullptr;

  auto* e = new (std::nothrow) ultra_v8_engine();
  if (!e) return nullptr;
  e->memory_limit_bytes = memory_limit_bytes;
  e->time_limit_ms = time_limit_ms;
  e->thread_id = std::this_thread::get_id();

  Isolate::CreateParams params;
  // V8 تشترط مخصّص ArrayBuffer عند الإنشاء — default allocator مملوك للمحرك
  e->array_buffer_allocator = v8::ArrayBuffer::Allocator::NewDefaultAllocator();
  params.array_buffer_allocator = e->array_buffer_allocator;
  if (memory_limit_bytes > 0) {
    params.constraints.ConfigureDefaultsFromHeapSize(0, memory_limit_bytes);
    params.constraints.set_max_old_generation_size_in_bytes(memory_limit_bytes);
    e->heap_limit_active = true;
  }
  e->isolate = Isolate::New(params);
  if (!e->isolate) {
    SetErr(e, std::string("Isolate::New failed (") + note + ")");
    delete e->array_buffer_allocator;
    delete e;
    return nullptr;
  }
  // kExplicit: Ultra يدير ضخ المهام الدقيقة حصريًا عبر PumpMicrotasks
  e->isolate->SetMicrotasksPolicy(v8::MicrotasksPolicy::kExplicit);
  if (memory_limit_bytes > 0) {
    e->isolate->AddNearHeapLimitCallback(
        [](void* data, size_t current_heap_limit, size_t /*initial_heap_limit*/) -> size_t {
          auto* eng = static_cast<ultra_v8_engine*>(data);
          eng->oom_near_limit.fetch_add(1, std::memory_order_relaxed);
          eng->interrupt_requested.store(true, std::memory_order_relaxed);
          eng->interrupt_count.fetch_add(1, std::memory_order_relaxed);
          // قاتل الدائرة: أنهِ التنفيذ بدل إجهاض العملية (FatalProcessOutOfMemory).
          // لكن إن لم نرفع الحد هنا ستموت V8 بـ FatalProcessOutOfMemory قبل
          // أن تلتقط إشارة الإنهاء — لذا نمنح slack للجولة الحالية؛ الإنهاء
          // يلتقط عالميًا في فحص المكدس التالي (back-edge) ويوقف الحلقة.
          eng->isolate->TerminateExecution();
          size_t slack = current_heap_limit / 10;
          if (slack < size_t{8} * 1024 * 1024) slack = size_t{8} * 1024 * 1024;
          return current_heap_limit + slack;
        },
        e);
  }
  (void)diagnostic_name;
  return e;
}

namespace { void ContextDisposeInternal(ultra_v8_context* c); }

extern "C" void ultra_v8_engine_shutdown(ultra_v8_engine* e) {
  if (!e) return;
  // idempotent: بعد أي اكتمال الإيقاف الأول يكون العزل=nullptr وكل شيء مُعالج —
  // دون هذا الحارس يشكّل Isolate::Scope(nullptr) انهيارًا (علة حقيقية وُجدت عمليًا).
  if (!e->isolate) return;
  // 1+2) Global/Context resets والسياقات تحت isolate enter — Dispose خارجه
  {
    Isolate::Scope iscope(e->isolate);
    // 1) أنفق كل القيم المفتوحة (Global reset) قبل التخلص من العزل
    {
      std::lock_guard<std::mutex> lk(e->values_mutex);
      for (auto* v : e->values) {
        if (!v->released && !v->borrowed) {
          v->global.Reset();
          v->context.Reset();
          v->released = true;
          v->engine = nullptr;   // لا تدلق مؤشرًا بعد destroy — release() اللاحقة تتعامل مع nullptr
          v->isolate = nullptr;
        }
        // لا نحذف الـ shells هنا — release() لاحقة يجب أن تبقى آمنة (لا-عملية).
      }
      e->values.clear();
    }
    // 2) أحرق السياقات (native slots + module Globals)
    while (!e->contexts.empty()) {
      ultra_v8_context* c = e->contexts.back();
      e->contexts.pop_back();
      ContextDisposeInternal(c);
    }
  }  // نهاية Isolate::Scope — يجب أن يُغلق قبل Dispose
  // 3) ثم العزل (خارج أي enter)
  if (e->isolate) {
    Isolate* dead = e->isolate;
    e->isolate = nullptr;
    dead->Dispose();
  }
  // 4) ثم مخصّص ArrayBuffer (بعد موت العزل فقط)
  if (e->array_buffer_allocator) {
    delete e->array_buffer_allocator;
    e->array_buffer_allocator = nullptr;
  }
}

extern "C" void ultra_v8_engine_destroy(ultra_v8_engine* e) {
  if (!e) return;
  ultra_v8_engine_shutdown(e);  // يفرغ سياقات معلقة (disposed) دون حذفها
  for (ultra_v8_context* c : e->all_contexts) delete c;  // التدمير الوحيد للهياكل
  e->all_contexts.clear();
  delete e;
}

extern "C" const char* ultra_v8_engine_last_error(ultra_v8_engine* e) {
  if (!e) return "ultra_v8: null engine";
  std::lock_guard<std::mutex> lk(e->err_mutex);
  return e->last_error.c_str();  // صالحة حتى النداء التالي
}

extern "C" size_t ultra_v8_engine_heap_size_bytes(ultra_v8_engine* e) {
  if (!e || !e->isolate) return 0;
  Isolate::Scope iscope(e->isolate);
  v8::HeapStatistics stats;
  e->isolate->GetHeapStatistics(&stats);
  return static_cast<size_t>(stats.total_heap_size());
}

extern "C" size_t ultra_v8_engine_heap_peak_bytes(ultra_v8_engine* e) {
  if (!e) return 0;
  return e->heap_peak.load(std::memory_order_relaxed);
}

extern "C" void ultra_v8_engine_collect_garbage(ultra_v8_engine* e) {
  if (!e || !e->isolate) return;
  Isolate::Scope iscope(e->isolate);
  HandleScope hs(e->isolate);
  e->isolate->LowMemoryNotification();  // إجبار GC شامل (توازي collect-all)
  SampleHeapPeak(e);
}

extern "C" void ultra_v8_engine_set_memory_limit(ultra_v8_engine* e, size_t bytes) {
  // حد V8 للذاكرة يُقرأ عند إنشاء الـ Isolate فقط — تغيير الحد بعد الإنشاء
  // يتطلب محركًا جديدًا. نسجّل الطلب للمحركات اللاحقة فقط، ونبلّغ بأمانة.
  if (!e) return;
  e->memory_limit_bytes = bytes;
  if (bytes > 0 && !e->heap_limit_active) {
    SetErr(e, "memory limit applies to engines created after this call (V8 constraint is set at isolate creation)");
  }
}

extern "C" void ultra_v8_engine_set_time_limit_ms(ultra_v8_engine* e, uint64_t ms) {
  if (e) e->time_limit_ms = ms;
}

extern "C" void ultra_v8_engine_request_interrupt(ultra_v8_engine* e) {
  if (!e || !e->isolate) return;
  e->interrupt_requested.store(true, std::memory_order_relaxed);
  e->interrupt_count.fetch_add(1, std::memory_order_relaxed);
  // مسموح استدعاؤها من أي خيط (توثيق V8) — تكسر التنفيذ الجاري على الخيط المالك.
  e->isolate->TerminateExecution();
}

extern "C" int ultra_v8_engine_interrupt_pending(ultra_v8_engine* e) {
  if (!e) return 0;
  return e->interrupt_requested.load(std::memory_order_relaxed) ? 1 : 0;
}

extern "C" uint64_t ultra_v8_engine_interrupt_count(ultra_v8_engine* e) {
  return e ? e->interrupt_count.load(std::memory_order_relaxed) : 0;
}

extern "C" uint64_t ultra_v8_engine_oom_near_limit_count(ultra_v8_engine* e) {
  return e ? e->oom_near_limit.load(std::memory_order_relaxed) : 0;
}

// ======================= السياق =======================
extern "C" ultra_v8_context* ultra_v8_context_new(ultra_v8_engine* e) {
  if (!e || !e->isolate) return nullptr;
  if (std::this_thread::get_id() != e->thread_id) {
    SetErr(e, "context must be created on the engine's owner thread");
    return nullptr;
  }
  Isolate* isolate = e->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Context::New(isolate);
  if (context.IsEmpty()) {
    SetErr(e, "v8::Context::New failed (heap constraints too tight?)");
    return nullptr;
  }
  auto* c = new (std::nothrow) ultra_v8_context();
  if (!c) return nullptr;
  c->engine = e;
  c->context.Reset(isolate, context);
  c->thread_id = e->thread_id;
  e->contexts.push_back(c);
  e->all_contexts.push_back(c);
  return c;
}

namespace { void ContextDisposeInternal(ultra_v8_context* c) {
  if (!c || c->disposed) return;
  Isolate* isolate = c->engine ? c->engine->isolate : nullptr;
  // native entries: userdata release (لا تلمس V8)
  for (void* p : c->native_entries) {
    auto* entry = static_cast<NativeEntry*>(p);
    if (entry) {
      if (entry->userdata_release && entry->userdata) entry->userdata_release(entry->userdata);
      delete entry;
    }
  }
  c->native_entries.clear();
  if (isolate) {
    for (auto& kv : c->module_cache) kv.second.Reset();
    c->context.Reset();
  }
  c->disposed = true;
  // لا نحذف الهيكل هنا: ultra_v8_context_dispose موثقة idempotent — النداء الثاني على
  // نفس المؤشر يجب أن يكون no-op آمنًا. الهيكل يُحرر مرة واحدة في ultra_v8_engine_destroy.
} }  // namespace }  // namespace

// ======================= القيم =======================
extern "C" ultra_v8_value* ultra_v8_value_undefined(ultra_v8_context* c) {
  if (!c || c->disposed || !c->engine->isolate) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  return FromGlobal(c->engine, Local<Context>::New(isolate, c->context), Undefined(isolate));
}

extern "C" ultra_v8_value* ultra_v8_value_null(ultra_v8_context* c) {
  if (!c || c->disposed || !c->engine->isolate) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  return FromGlobal(c->engine, Local<Context>::New(isolate, c->context), Null(isolate));
}

extern "C" ultra_v8_value* ultra_v8_value_boolean(ultra_v8_context* c, int v) {
  if (!c || c->disposed || !c->engine->isolate) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  return FromGlobal(c->engine, Local<Context>::New(isolate, c->context), Boolean::New(isolate, v != 0));
}

extern "C" ultra_v8_value* ultra_v8_value_number(ultra_v8_context* c, double v) {
  if (!c || c->disposed || !c->engine->isolate) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  return FromGlobal(c->engine, Local<Context>::New(isolate, c->context), Number::New(isolate, v));
}

extern "C" ultra_v8_value* ultra_v8_value_string(ultra_v8_context* c, const char* s, size_t len) {
  if (!c || c->disposed || !c->engine->isolate || !s) return nullptr;
  if (len > static_cast<size_t>(INT_MAX)) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<String> str = String::NewFromUtf8(isolate, s, v8::NewStringType::kNormal,
                                          static_cast<int>(len)).ToLocalChecked();
  return FromGlobal(c->engine, Local<Context>::New(isolate, c->context), str);
}

extern "C" ultra_v8_value* ultra_v8_value_retain(ultra_v8_value* v) {
  if (!v || v->released) return nullptr;
  v->refs.fetch_add(1, std::memory_order_relaxed);
  return v;
}

extern "C" void ultra_v8_value_release(ultra_v8_value* v) {
  if (!v) return;
  if (v->released) { delete v; return; }
  if (v->refs.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
  if (!v->borrowed && v->isolate) {
    Isolate::Scope iscope(v->isolate);
    v->global.Reset();
    v->context.Reset();
  }
  if (!v->borrowed && v->engine) UnregisterValue(v->engine, v);
  delete v;
}

static bool ValueAlive(const ultra_v8_value* v) {
  return v && !v->released && v->isolate && v->engine && v->engine->isolate;
}

extern "C" int ultra_v8_value_type(const ultra_v8_value* v) {
  if (!ValueAlive(v)) return ULTRA_V8_TYPE_UNDEFINED;
  Isolate* isolate = v->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  return TypeOfLocal(isolate, ToLocal(const_cast<ultra_v8_value*>(v)));
}

extern "C" int ultra_v8_value_as_boolean(const ultra_v8_value* v) {
  if (!ValueAlive(v)) return 0;
  Isolate* isolate = v->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Value> lv = ToLocal(const_cast<ultra_v8_value*>(v));
  if (lv.IsEmpty() || !lv->IsBoolean()) return 0;
  return lv->BooleanValue(isolate) ? 1 : 0;
}

extern "C" double ultra_v8_value_as_number(const ultra_v8_value* v) {
  if (!ValueAlive(v)) return std::nan("");
  Isolate* isolate = v->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = ContextOf(const_cast<ultra_v8_value*>(v));
  Local<Value> lv = ToLocal(const_cast<ultra_v8_value*>(v));
  if (lv.IsEmpty() || context.IsEmpty()) return std::nan("");
  return lv->NumberValue(context).FromMaybe(std::nan(""));
}

extern "C" char* ultra_v8_value_as_string(const ultra_v8_value* v) {
  if (!ValueAlive(v)) return nullptr;
  Isolate* isolate = v->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Context::Scope cs(ContextOf(const_cast<ultra_v8_value*>(v)));
  Local<Value> lv = ToLocal(const_cast<ultra_v8_value*>(v));
  if (lv.IsEmpty()) return nullptr;
  Local<String> s;
  if (!lv->ToString(ContextOf(const_cast<ultra_v8_value*>(v))).ToLocal(&s)) return nullptr;
  std::string out = Utf8Of(isolate, s);
  return strdup(out.c_str());
}

extern "C" char* ultra_v8_value_typeof(const ultra_v8_value* v) {
  if (!ValueAlive(v)) return nullptr;
  Isolate* isolate = v->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Context::Scope cs(ContextOf(const_cast<ultra_v8_value*>(v)));
  Local<Value> lv = ToLocal(const_cast<ultra_v8_value*>(v));
  if (lv.IsEmpty()) return nullptr;
  Local<String> s = lv->TypeOf(isolate);
  std::string out = Utf8Of(isolate, s);
  return strdup(out.c_str());
}

extern "C" char* ultra_v8_exception_to_string(ultra_v8_context* c, const ultra_v8_value* exception) {
  if (!c || !exception || !ValueAlive(exception)) return strdup("<no exception>");
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = ContextOf(const_cast<ultra_v8_value*>(exception));
  Local<Value> ex = ToLocal(const_cast<ultra_v8_value*>(exception));
  std::string out = ExceptionText(isolate, context, ex);
  return strdup(out.c_str());
}

extern "C" ultra_v8_value* ultra_v8_global_object(ultra_v8_context* c) {
  if (!c || c->disposed || !c->engine->isolate) return nullptr;
  Isolate* isolate = c->engine->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  return FromGlobal(c->engine, context, context->Global());
}

// ======================= التقييم (مشترك) =======================
namespace {
void EndEval(ultra_v8_engine* e) {
  if (e->isolate) e->isolate->CancelTerminateExecution();
}

// مُحلّل وحدات V8: نفس قواعد QuickJS (realpath داخل base_dir، رفض bare specifiers).
MaybeLocal<Module> ModuleResolveCallback(Local<Context> context, Local<String> specifier,
                                         Local<FixedArray> /*import_attributes*/,
                                         Local<Module> referrer) {
  ultra_v8_context* c = g_resolving_context;
  if (!c || c->disposed || c->module_base_dir.empty()) return MaybeLocal<Module>();
  Isolate* isolate = Isolate::GetCurrent();
  const std::string spec = Utf8Of(isolate, specifier);
  std::string referrer_name;
  Local<Value> rn = referrer->GetResourceName();
  if (!rn.IsEmpty() && rn->IsString()) referrer_name = Utf8Of(isolate, rn.As<String>());
  const std::string resolved = SecureResolveModule(spec, referrer_name, c->module_base_dir);
  if (resolved.empty()) return MaybeLocal<Module>();
  // وحدة مخزّنة؟ (النص نفسه لا يُعاد توليده — الـ Global تحتفظ بالوحدة حية)
  auto cached = c->module_cache.find(resolved);
  if (cached != c->module_cache.end()) {
    Local<Module> m = Local<Module>::New(isolate, cached->second);
    return m;
  }
  std::string source_text;
  if (!ReadFileUtf8(resolved, &source_text, 8 * 1024 * 1024)) return MaybeLocal<Module>();
  if (source_text.size() > static_cast<size_t>(INT_MAX)) return MaybeLocal<Module>();
  Local<String> src = String::NewFromUtf8(isolate, source_text.c_str(),
                                          v8::NewStringType::kNormal,
                                          static_cast<int>(source_text.size())).ToLocalChecked();
  Local<String> res_name = String::NewFromUtf8(isolate, resolved.c_str(),
                                               v8::NewStringType::kNormal).ToLocalChecked();
  ScriptOrigin origin(res_name, 0, 0, false, -1, Local<Value>(), false, false,
                      /*is_module=*/true);
  ScriptCompiler::Source src_desc(src, origin);
  MaybeLocal<Module> compiled = ScriptCompiler::CompileModule(isolate, &src_desc);
  Local<Module> module;
  if (!compiled.ToLocal(&module)) return MaybeLocal<Module>();
  c->module_cache[resolved].Reset(isolate, module);
  return module;
}
}  // namespace
namespace {
// يبدأ eval: يمسح علم الطلب ويعيد صلاحية التنفيذ (مطابق لدلالات QuickJS BeginEval).
void BeginEval(ultra_v8_engine* e) {
  e->interrupt_requested.store(false, std::memory_order_relaxed);
  if (e->isolate) e->isolate->CancelTerminateExecution();
}

// إطار تنفيذ eval كامل: Scope + حد زمني + عينا كومة.
struct EvalGuard {
  ultra_v8_engine* e;
  Isolate* isolate;
  Isolate::Scope iscope;
  HandleScope hs;
  Local<Context> context;
  Context::Scope cscope;
  DeadlineGuard deadline;
  EvalGuard(ultra_v8_engine* engine, ultra_v8_context* c)
      : e(engine),
        isolate(engine->isolate),
        iscope(isolate),
        hs(isolate),
        context(Local<Context>::New(isolate, c->context)),
        cscope(context),
        deadline(engine, engine->time_limit_ms) {
    g_native_call_context = c;
  }
  ~EvalGuard() { g_native_call_context = nullptr; }
  EvalGuard(const EvalGuard&) = delete;
  EvalGuard& operator=(const EvalGuard&) = delete;
};
}  // namespace

extern "C" char* ultra_v8_context_eval_script(ultra_v8_context* c, const char* source,
                                              size_t source_len, int* ok_out,
                                              char** error_out) {
  if (ok_out) *ok_out = ULTRA_V8_EVAL_INTERNAL;
  if (error_out) *error_out = nullptr;
  if (!c || c->disposed || !c->engine || !c->engine->isolate || !source) {
    if (error_out) *error_out = strdup("invalid arguments");
    return nullptr;
  }
  ultra_v8_engine* e = c->engine;
  if (std::this_thread::get_id() != e->thread_id) {
    if (error_out) *error_out = strdup("eval from foreign thread refused");
    return nullptr;
  }
  if (source_len > static_cast<size_t>(INT_MAX)) {
    if (error_out) *error_out = strdup("source too large");
    return nullptr;
  }
  Isolate* isolate = e->isolate;
  SampleHeapPeak(e);
  BeginEval(e);
  EvalGuard guard(e, c);

  Local<String> src = String::NewFromUtf8(isolate, source, v8::NewStringType::kNormal,
                                          static_cast<int>(source_len)).ToLocalChecked();
  ScriptCompiler::Source script_source(src);
  TryCatch try_catch(isolate);
  MaybeLocal<Script> compiled = ScriptCompiler::Compile(guard.context, &script_source);
  Local<Script> script;
  std::string err;
  bool ok = false;
  std::string result;
  // V8 16: استثناء الإنهاء قد لا يحمل IsExecutionTerminating() عند لحظة الالتقاط؛
  // علم المحرك interrupt_requested (يضبطه حارس الموعد النهائي / request_interrupt)
  // هو الإشارة الموثوقة — يُقرأ لحظة الفشل (لا قبل التنفيذ).
  if (!compiled.ToLocal(&script)) {
    err = ExceptionText(isolate, guard.context, try_catch.Exception());
    if (isolate->IsExecutionTerminating() || e->interrupt_requested.load(std::memory_order_relaxed)) err = "execution terminated (time limit or interrupt requested)";
    isolate->CancelTerminateExecution();
  } else {
    MaybeLocal<Value> ran = script->Run(guard.context);
    Local<Value> value;
    if (!ran.ToLocal(&value)) {
      err = ExceptionText(isolate, guard.context, try_catch.Exception());
      if (isolate->IsExecutionTerminating() || e->interrupt_requested.load(std::memory_order_relaxed)) err = "execution terminated (time limit or interrupt requested)";
      isolate->CancelTerminateExecution();
    } else {
      Local<String> s;
      if (value->ToString(guard.context).ToLocal(&s)) result = Utf8Of(isolate, s);
      else result = "<unprintable>";
      ok = true;
    }
  }
  EndEval(e);
  SampleHeapPeak(e);
  if (ok) {
    if (ok_out) *ok_out = ULTRA_V8_EVAL_OK;
    return strdup(result.c_str());
  }
  if (ok_out) *ok_out = err.empty() ? ULTRA_V8_EVAL_INTERNAL : ULTRA_V8_EVAL_EXCEPTION;
  if (error_out) *error_out = strdup(err.c_str());
  return nullptr;
}

extern "C" char* ultra_v8_context_eval_module(ultra_v8_context* c, const char* source,
                                              size_t source_len, const char* module_name,
                                              const char* base_dir, int* ok_out,
                                              char** error_out) {
  if (ok_out) *ok_out = ULTRA_V8_EVAL_INTERNAL;
  if (error_out) *error_out = nullptr;
  if (!c || c->disposed || !c->engine || !c->engine->isolate || !source) {
    if (error_out) *error_out = strdup("invalid arguments");
    return nullptr;
  }
  ultra_v8_engine* e = c->engine;
  if (std::this_thread::get_id() != e->thread_id) {
    if (error_out) *error_out = strdup("eval from foreign thread refused");
    return nullptr;
  }
  if (source_len > static_cast<size_t>(INT_MAX)) {
    if (error_out) *error_out = strdup("source too large");
    return nullptr;
  }
  const char* name = module_name ? module_name : "<module>";
  const std::string base = CanonicalDir(base_dir ? base_dir : ".");
  if (base.empty()) {
    if (error_out) *error_out = strdup(("base_dir does not exist: " + std::string(base_dir ? base_dir : ".")).c_str());
    return nullptr;
  }
  Isolate* isolate = e->isolate;
  SampleHeapPeak(e);
  BeginEval(e);
  EvalGuard guard(e, c);
  c->module_base_dir = base;
  g_resolving_context = c;

  Local<String> src = String::NewFromUtf8(isolate, source, v8::NewStringType::kNormal,
                                          static_cast<int>(source_len)).ToLocalChecked();
  Local<String> resource = String::NewFromUtf8(isolate, name, v8::NewStringType::kNormal).ToLocalChecked();
  ScriptOrigin origin(resource, 0, 0, false, -1, Local<Value>(), false, false, /*is_module=*/true);
  ScriptCompiler::Source module_source(src, origin);
  TryCatch try_catch(isolate);
  MaybeLocal<Module> compiled = ScriptCompiler::CompileModule(isolate, &module_source);
  Local<Module> module;
  std::string err;
  bool ok = false;
  std::string result;
  if (!compiled.ToLocal(&module)) {
    err = ExceptionText(isolate, guard.context, try_catch.Exception());
    if (isolate->IsExecutionTerminating() || e->interrupt_requested.load(std::memory_order_relaxed)) err = "execution terminated (time limit or interrupt requested)";
  } else {
    Maybe<bool> instantiated = module->InstantiateModule(guard.context, ModuleResolveCallback, nullptr);
    bool inst_ok = false;
    if (!instantiated.To(&inst_ok) || !inst_ok) {
      err = ExceptionText(isolate, guard.context, try_catch.Exception());
      if (err.empty()) err = "module instantiation failed (unresolvable import?)";
      if (isolate->IsExecutionTerminating() || e->interrupt_requested.load(std::memory_order_relaxed)) err = "execution terminated (time limit or interrupt requested)";
    } else {
      MaybeLocal<Promise> evalp = module->Evaluate(guard.context);
      Local<Promise> promise;
      if (!evalp.ToLocal(&promise)) {
        err = ExceptionText(isolate, guard.context, try_catch.Exception());
        if (isolate->IsExecutionTerminating() || e->interrupt_requested.load(std::memory_order_relaxed)) err = "execution terminated (time limit or interrupt requested)";
      } else {
        // انتظر استقرار الوعد بحزام محدود من جولات الاستنزاف (وحدات بلا TLA تستقر فورًا).
        for (int i = 0; i < 1024 && promise->State() == Promise::PromiseState::kPending; ++i) {
          isolate->PerformMicrotaskCheckpoint();
        }
        const Promise::PromiseState state = promise->State();
        if (state == Promise::PromiseState::kPending) {
          err = "module promise pending after microtask drain (top-level await يحتاج حلقة أحداث تعمل)";
        } else if (state == Promise::PromiseState::kRejected) {
          Local<Value> reason = promise->Result();
          err = ExceptionText(isolate, guard.context, reason);
        } else {
          Local<String> s;
          if (promise->Result()->ToString(guard.context).ToLocal(&s)) result = Utf8Of(isolate, s);
          else result = "undefined";
          ok = true;
        }
      }
    }
  }
  g_resolving_context = nullptr;
  c->module_base_dir.clear();
  isolate->CancelTerminateExecution();
  EndEval(e);
  SampleHeapPeak(e);
  if (ok) {
    if (ok_out) *ok_out = ULTRA_V8_EVAL_OK;
    return strdup(result.c_str());
  }
  if (ok_out) *ok_out = err.empty() ? ULTRA_V8_EVAL_INTERNAL : ULTRA_V8_EVAL_EXCEPTION;
  if (error_out) *error_out = strdup(err.c_str());
  return nullptr;
}

// ======================= ضخ المهام الدقيقة =======================
// ملاحظة صادقة: V8 لا يوفر عدّادًا عامًا لمهام queueMicrotask المجرّدة. العدّاد هنا =
// عدد وظائف kBefore promise المنفذة أثناء الضخ (الحد الأدنى الصادق) — موثق في رأس الملف.
namespace {
thread_local size_t g_pump_hook_count = 0;
void PumpPromiseHook(PromiseHookType type, Local<Promise>, Local<Value>) {
  if (type == PromiseHookType::kBefore) g_pump_hook_count++;
}
}  // namespace

extern "C" size_t ultra_v8_context_pump_microtasks(ultra_v8_context* c, size_t max_jobs) {
  if (!c || c->disposed || !c->engine || !c->engine->isolate) return 0;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return 0;

  Isolate::Scope iscope(isolate);
  g_pump_hook_count = 0;
  isolate->SetPromiseHook(&PumpPromiseHook);
  size_t pumped = 0;
  // V8 ينفّذ مهام الـ microtask عند كل checkpoint كامل — لا يوجد "نفّذ n مهمة".
  // نجزّئ الضخ على دفعات checkpoint لمحاكاة max_jobs: كل checkpoint يُنهي
  // الدورة الحالية؛ العدّاد المرصود هو عدد وظائف promise المنفذة فعلًا.
  for (size_t round = 0; round < max_jobs; ++round) {
    const size_t before = g_pump_hook_count;
    isolate->PerformMicrotaskCheckpoint();
    const size_t delta = g_pump_hook_count - before;
    if (delta == 0) break;
    pumped += delta;
    if (pumped >= max_jobs) break;
  }
  isolate->SetPromiseHook(nullptr);
  c->pump_promise_hooks += pumped;
  SampleHeapPeak(e);
  return pumped;
}

// ======================= Promise =======================
extern "C" int ultra_v8_value_promise_state(ultra_v8_context* c, const ultra_v8_value* promise,
                                            ultra_v8_value** out_value) {
  if (out_value) *out_value = nullptr;
  if (!c || c->disposed || !promise || !ValueAlive(promise)) return -1;
  Isolate* isolate = c->engine->isolate;
  if (std::this_thread::get_id() != c->engine->thread_id) return -1;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Local<Value> v = ToLocal(const_cast<ultra_v8_value*>(promise));
  if (v.IsEmpty() || !v->IsPromise()) return -1;
  Local<Promise> p = v.As<Promise>();
  const Promise::PromiseState st = p->State();
  int rc = ULTRA_V8_PROMISE_PENDING;
  if (st == Promise::PromiseState::kFulfilled) rc = ULTRA_V8_PROMISE_FULFILLED;
  else if (st == Promise::PromiseState::kRejected) rc = ULTRA_V8_PROMISE_REJECTED;
  if (out_value && st != Promise::PromiseState::kPending) {
    *out_value = FromGlobal(c->engine, context, p->Result());
  }
  return rc;
}

// ======================= الخصائص =======================
extern "C" int ultra_v8_object_get(ultra_v8_context* c, const ultra_v8_value* obj,
                                   const char* key, size_t key_len,
                                   ultra_v8_value** out) {
  if (out) *out = nullptr;
  if (!c || c->disposed || !obj || !ValueAlive(obj) || !key) return -1;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return -1;
  if (key_len > static_cast<size_t>(INT_MAX)) return -1;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Local<Value> target = ToLocal(const_cast<ultra_v8_value*>(obj));
  if (target.IsEmpty() || !target->IsObject()) return -1;
  Local<String> k = String::NewFromUtf8(isolate, key, v8::NewStringType::kNormal,
                                        static_cast<int>(key_len)).ToLocalChecked();
  Local<Object> o = target.As<Object>();
  Local<Value> value;
  if (!o->Get(context, k).ToLocal(&value)) return ULTRA_V8_EVAL_EXCEPTION;
  if (out) *out = FromGlobal(e, context, value);
  return ULTRA_V8_EVAL_OK;
}

extern "C" int ultra_v8_object_set(ultra_v8_context* c, const ultra_v8_value* obj,
                                   const char* key, size_t key_len,
                                   const ultra_v8_value* value) {
  if (!c || c->disposed || !obj || !ValueAlive(obj) || !value || !ValueAlive(value) || !key)
    return -1;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return -1;
  if (key_len > static_cast<size_t>(INT_MAX)) return -1;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Local<Value> target = ToLocal(const_cast<ultra_v8_value*>(obj));
  Local<Value> v = ToLocal(const_cast<ultra_v8_value*>(value));
  if (target.IsEmpty() || v.IsEmpty() || !target->IsObject()) return -1;
  Local<String> k = String::NewFromUtf8(isolate, key, v8::NewStringType::kNormal,
                                        static_cast<int>(key_len)).ToLocalChecked();
  Local<Object> o = target.As<Object>();
  Maybe<bool> rc = o->Set(context, k, v);
  bool set_ok = false;
  if (!rc.To(&set_ok) || !set_ok) return ULTRA_V8_EVAL_EXCEPTION;
  return ULTRA_V8_EVAL_OK;
}

extern "C" int ultra_v8_set_global(ultra_v8_context* c, const char* name, size_t name_len,
                                   const ultra_v8_value* value) {
  if (!c || c->disposed || !value || !ValueAlive(value) || !name) return -1;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return -1;
  if (name_len > static_cast<size_t>(INT_MAX)) return -1;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Local<Value> v = ToLocal(const_cast<ultra_v8_value*>(value));
  Local<String> k = String::NewFromUtf8(isolate, name, v8::NewStringType::kNormal,
                                        static_cast<int>(name_len)).ToLocalChecked();
  Local<Object> global = context->Global();
  Maybe<bool> rc = global->Set(context, k, v);
  bool set_ok = false;
  if (!rc.To(&set_ok) || !set_ok) return ULTRA_V8_EVAL_EXCEPTION;
  return ULTRA_V8_EVAL_OK;
}

extern "C" int ultra_v8_get_global_string(ultra_v8_context* c, const char* name, size_t name_len,
                                          char** out) {
  if (out) *out = nullptr;
  if (!c || c->disposed || !name || !out) return -1;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return -1;
  if (name_len > static_cast<size_t>(INT_MAX)) return -1;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Local<String> k = String::NewFromUtf8(isolate, name, v8::NewStringType::kNormal,
                                        static_cast<int>(name_len)).ToLocalChecked();
  Local<Value> v;
  if (!context->Global()->Get(context, k).ToLocal(&v)) return ULTRA_V8_EVAL_EXCEPTION;
  if (v->IsUndefined()) return 0;  // غير موجودة — null مع ok=0
  Local<String> s;
  if (!v->ToString(context).ToLocal(&s)) return ULTRA_V8_EVAL_EXCEPTION;
  *out = strdup(Utf8Of(isolate, s).c_str());
  return ULTRA_V8_EVAL_OK;
}

// ======================= الاستدعاء =======================
extern "C" int ultra_v8_context_call(ultra_v8_context* c, const ultra_v8_value* fn,
                                     const ultra_v8_value* receiver,
                                     const ultra_v8_value* const* args, size_t argc,
                                     ultra_v8_value** out, char** error_out) {
  if (out) *out = nullptr;
  if (error_out) *error_out = nullptr;
  if (!c || c->disposed || !fn || !ValueAlive(fn)) {
    if (error_out) *error_out = strdup("invalid arguments");
    return ULTRA_V8_EVAL_INTERNAL;
  }
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) {
    if (error_out) *error_out = strdup("call from foreign thread refused");
    return ULTRA_V8_EVAL_INTERNAL;
  }
  if (argc > 1024) {
    if (error_out) *error_out = strdup("too many arguments (max 1024)");
    return ULTRA_V8_EVAL_INTERNAL;
  }
  SampleHeapPeak(e);
  BeginEval(e);
  g_native_call_context = c;
  DeadlineGuard deadline(e, e->time_limit_ms);
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Context::Scope cscope(context);

  Local<Value> fn_v = ToLocal(const_cast<ultra_v8_value*>(fn));
  if (fn_v.IsEmpty() || !fn_v->IsFunction()) {
    isolate->CancelTerminateExecution();
    g_native_call_context = nullptr;
    EndEval(e);
    if (error_out) *error_out = strdup("target is not callable");
    return ULTRA_V8_EVAL_INTERNAL;
  }
  Local<Function> function = fn_v.As<Function>();
  Local<Value> recv = receiver && ValueAlive(receiver) ? ToLocal(const_cast<ultra_v8_value*>(receiver))
                                                       : Local<Value>(Undefined(isolate));
  std::vector<Local<Value>> argv;
  argv.reserve(argc);
  for (size_t i = 0; i < argc; ++i) {
    const ultra_v8_value* a = args ? args[i] : nullptr;
    if (a && ValueAlive(a)) argv.push_back(ToLocal(const_cast<ultra_v8_value*>(a)));
    else argv.push_back(Undefined(isolate));
  }
  MaybeLocal<Value> result;
  {
    TryCatch try_catch(isolate);
    result = function->Call(context, recv, static_cast<int>(argv.size()), argv.data());
    if (result.IsEmpty()) {
      Local<Value> ex = try_catch.Exception();
      std::string err = ExceptionText(isolate, context, ex);
      isolate->CancelTerminateExecution();
      g_native_call_context = nullptr;
      EndEval(e);
      SampleHeapPeak(e);
      if (error_out) *error_out = strdup(err.c_str());
      return ULTRA_V8_EVAL_EXCEPTION;
    }
    if (out) {
      Local<Value> v;
      if (result.ToLocal(&v)) *out = FromGlobal(e, context, v);
    }
  }
  isolate->CancelTerminateExecution();
  g_native_call_context = nullptr;
  EndEval(e);
  SampleHeapPeak(e);
  return ULTRA_V8_EVAL_OK;
}

// ======================= دوال native =======================
namespace {
void NativeTrampoline(const FunctionCallbackInfo<Value>& info) {
  Isolate* isolate = info.GetIsolate();
  Local<Data> data = info.Data();
  auto* entry = data.IsEmpty()
                    ? nullptr
                    : static_cast<NativeEntry*>(External::Cast(*data)->Value(kExternalPointerTypeTagDefault));
  if (!entry || !entry->cb) {
    isolate->ThrowException(v8::Exception::Error(
        String::NewFromUtf8Literal(isolate, "native binding missing (engine teardown?)")));
    return;
  }
  // استرجاع السياق المالك عبر opaque: نبحث عن native_entries — نحتاج engine؛ يُربط عبر External بمؤشر السياق.
  // (هذا المسار لا يحتاج ultra_v8_context: info.Data يحمل NativeEntry فقط.)
  ultra_v8_context* c = g_native_call_context;  // thread_local مضبوط أثناء كل نداء
  if (c) c->pending_native_throw.clear();
  std::vector<ultra_v8_value> borrowed(static_cast<size_t>(info.Length()));
  std::vector<const ultra_v8_value*> arg_ptrs;
  arg_ptrs.reserve(borrowed.size());
  for (size_t i = 0; i < borrowed.size(); ++i) {
    Local<Context> context = isolate->GetCurrentContext();
    BorrowedFrom(c ? c->engine : nullptr, context, info[i], &borrowed[i]);
    arg_ptrs.push_back(&borrowed[i]);
  }
  ultra_v8_value* ret = entry->cb(entry->userdata, arg_ptrs.data(), arg_ptrs.size());
  for (auto& b : borrowed) { b.global.Reset(); b.context.Reset(); }
  // native fn طلبت رمي استثناء؟ نفّذ بعد العودة من cb (قبل ضبط قيمة الإرجاع)
  if (c && !c->pending_native_throw.empty()) {
    std::string msg = std::move(c->pending_native_throw);
    c->pending_native_throw.clear();
    Local<String> err = String::NewFromUtf8(isolate, msg.c_str(), v8::NewStringType::kNormal,
                                            static_cast<int>(msg.size())).ToLocalChecked();
    isolate->ThrowException(v8::Exception::Error(err));
    if (ret) ultra_v8_value_release(ret);
    return;
  }
  if (!ret) {
    info.GetReturnValue().Set(Undefined(isolate));
    return;
  }
  // أعد تبني قيمة الإعادة داخل realm الحالي بدل قطاعها من سياق آخر
  if (ValueAlive(ret)) {
    Local<Value> rv = ToLocal(ret);
    if (ret->isolate == isolate) {
      info.GetReturnValue().Set(rv);
    } else {
      info.GetReturnValue().Set(Undefined(isolate));
    }
  } else {
    info.GetReturnValue().Set(Undefined(isolate));
  }
  ultra_v8_value_release(ret);  // native fn يسلّم مرجعًا جديدًا؛ المحرك يستهلكه هنا
}
}  // namespace

extern "C" ultra_v8_value* ultra_v8_context_define_native_function(
    ultra_v8_context* c, const char* name, size_t name_len,
    ultra_v8_native_fn cb, int arity,
    void* userdata, void (*userdata_release)(void* userdata)) {
  if (!c || c->disposed || !c->engine || !c->engine->isolate || !name || !cb) return nullptr;
  ultra_v8_engine* e = c->engine;
  Isolate* isolate = e->isolate;
  if (std::this_thread::get_id() != e->thread_id) return nullptr;
  if (name_len > static_cast<size_t>(INT_MAX)) return nullptr;
  if (arity < 0) arity = 0;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = Local<Context>::New(isolate, c->context);
  Context::Scope cscope(context);

  auto* entry = new (std::nothrow) NativeEntry();
  if (!entry) return nullptr;
  entry->cb = cb;
  entry->userdata = userdata;
  entry->userdata_release = userdata_release;
  c->native_entries.push_back(entry);

  Local<External> ext = External::New(isolate, entry, kExternalPointerTypeTagDefault);
  MaybeLocal<Function> maybe_fn = Function::New(context, NativeTrampoline, ext, arity);
  Local<Function> fn;
  if (!maybe_fn.ToLocal(&fn)) {
    c->native_entries.pop_back();
    if (userdata_release && userdata) userdata_release(userdata);
    delete entry;
    SetErr(e, "Function::New failed");
    return nullptr;
  }
  Local<String> fname = String::NewFromUtf8(isolate, name, v8::NewStringType::kNormal,
                                            static_cast<int>(name_len)).ToLocalChecked();
  fn->SetName(fname);
  // عرفها في globalThis مثل QuickJS DefineNativeFunction
  Local<Object> global = context->Global();
  Maybe<bool> rc = global->Set(context, fname, fn);
  bool set_ok = false;
  if (!rc.To(&set_ok) || !set_ok) {
    SetErr(e, "failed to define native function on globalThis");
    // entry يبقى في native_entries ليُحرر عند dispose — آمن
    return FromGlobal(e, context, fn);  // القيمة صالحة حتى لو فشل الربط بالاسم
  }
  return FromGlobal(e, context, fn);
}

extern "C" void ultra_v8_string_free(char* s) {
  std::free(s);
}

// ======================= نسخ القيم والرمي من native =======================
extern "C" ultra_v8_value* ultra_v8_value_clone(const ultra_v8_value* value) {
  if (!ValueAlive(value)) return nullptr;
  Isolate* isolate = value->isolate;
  Isolate::Scope iscope(isolate);
  HandleScope hs(isolate);
  Local<Context> context = ContextOf(const_cast<ultra_v8_value*>(value));
  Local<Value> v = ToLocal(const_cast<ultra_v8_value*>(value));
  if (v.IsEmpty() || context.IsEmpty()) return nullptr;
  return FromGlobal(value->engine, context, v);
}

extern "C" void ultra_v8_context_set_native_throw(ultra_v8_context* c, const char* message,
                                                  size_t message_len) {
  if (!c || c->disposed || !message) return;
  c->pending_native_throw.assign(message, message ? message_len : 0);
}

// ======================= تحرير سياق مفرد =======================
extern "C" void ultra_v8_context_dispose(ultra_v8_context* c) {
  if (!c || c->disposed) return;
  ultra_v8_engine* e = c->engine;
  if (e) {
    for (size_t i = 0; i < e->contexts.size(); ++i) {
      if (e->contexts[i] == c) { e->contexts.erase(e->contexts.begin() + i); break; }
    }
  }
  ContextDisposeInternal(c);
}
