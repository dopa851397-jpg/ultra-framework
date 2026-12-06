// QuickJS backend for the Ultra JavaScript Engine Interface.
// محرك فعلي (ES2020+، BigInt، Modules، Promises، GC صريح) — لكنه ليس V8.
// كل بايت JS يُحاسب على MemoryLedger عبر JS_NewRuntime2.
extern "C" {
#include "quickjs.h"
}
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>
#include <mutex>
#include <algorithm>

#include "ultra/js/engine.hpp"
#include "ultra/log.hpp"

namespace ultra::js {

namespace {

// IsPromise: محيط عملي — لا يوجد JS_CLASS_PROMISE مكشوف في هذه النسخة.
// وسم + دالة `then` هي المرشحة؛ موثق في docs/integration/js-engine.md:
// كائن خبيث بـ then صالحة يُصنَّف وعدًا (مقايضة مقبولة في طبقات interop).
inline bool LooksLikePromise(JSContext* ctx, JSValueConst v) {
  if (!JS_IsObject(v)) return false;
  JSValue then = JS_GetPropertyStr(ctx, v, "then");
  const bool is_fn = JS_IsFunction(ctx, then) != 0;
  JS_FreeValue(ctx, then);
  return is_fn;
}

// ---------- ledger-backed allocators with REAL limit enforcement ----------
// ملاحظة تصميمية (مدققة من quickjs.c): حد الذاكرة الافتراضي يُفرَض داخل مخصّص quickjs
// الافتراضي (js_def_malloc) — مستبدِلو المخصص الكامل يتحملون فرض `s->malloc_limit` بأنفسهم.
// لذلك نفرض الحد هنا يدويًا ونحدّث s->malloc_size/s->malloc_count بدقة.
struct alignas(std::max_align_t) AllocationHeader {
  size_t size;
};
MemoryLedger& Ledger(JSMallocState* s) { return *static_cast<MemoryLedger*>(s->opaque); }
size_t qjs_usable(const void* ptr) {
  return ptr ? (static_cast<const AllocationHeader*>(ptr) - 1)->size : 0;
}
void* qjs_malloc(JSMallocState* s, size_t size) {
  if (!size || size > SIZE_MAX - sizeof(AllocationHeader) || s->malloc_size > s->malloc_limit ||
      size > s->malloc_limit - s->malloc_size)
    return nullptr;
  auto* h = static_cast<AllocationHeader*>(
      Ledger(s).TrackAlloc(size + sizeof(AllocationHeader), "js-heap"));
  if (!h) return nullptr;
  h->size = size;
  ++s->malloc_count;
  s->malloc_size += size;
  return h + 1;
}
void qjs_free(JSMallocState* s, void* ptr) {
  if (!ptr) return;
  --s->malloc_count;
  s->malloc_size -= qjs_usable(ptr);
  Ledger(s).TrackFree(static_cast<AllocationHeader*>(ptr) - 1, 0);
}
void* qjs_realloc(JSMallocState* s, void* ptr, size_t size) {
  if (!size) {
    qjs_free(s, ptr);
    return nullptr;
  }
  if (!ptr) return qjs_malloc(s, size);
  auto old = qjs_usable(ptr);
  if (size > SIZE_MAX - sizeof(AllocationHeader) || s->malloc_size - old > s->malloc_limit ||
      size > s->malloc_limit - (s->malloc_size - old))
    return nullptr;
  auto* h = static_cast<AllocationHeader*>(
      Ledger(s).TrackAlloc(size + sizeof(AllocationHeader), "js-heap"));
  if (!h) return nullptr;
  h->size = size;
  std::memcpy(h + 1, ptr, std::min(size, old));
  Ledger(s).TrackFree(static_cast<AllocationHeader*>(ptr) - 1, 0);
  s->malloc_size = s->malloc_size - old + size;
  return h + 1;
}
const JSMallocFunctions kMallocFns = {qjs_malloc, qjs_free, qjs_realloc, qjs_usable};

// ---------- shared runtime wrapper (keeps JSRuntime/JSContext alive for Values) ----------
struct RuntimeWrap : std::enable_shared_from_this<RuntimeWrap> {
  std::shared_ptr<MemoryLedger> ledger;
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  std::thread::id thread_id;
  EngineOptions options;
  std::atomic<bool> interrupt{false};
  uint64_t eval_deadline_ms = 0;  // 0 = بلا حد؛ تُعين حول Eval فقط
  std::atomic<uint64_t> interrupt_count{0};
  std::atomic<size_t> heap_peak{0};
  std::atomic<size_t> alloc_failures{0};
  std::atomic<bool> context_closed{false};
  std::vector<std::function<Value(const std::vector<Value>&)>>
      native_fns;  // جدول native bindings (يُشار إليه من context opaque)

  explicit RuntimeWrap(const EngineOptions& opts) : ledger(opts.ledger), options(opts) {
    rt = JS_NewRuntime2(&kMallocFns, ledger ? ledger.get() : &MemoryLedger::Instance());
    if (!rt) return;
    JS_SetInterruptHandler(rt, &InterruptCb, this);
    ctx = JS_NewContext(rt);
  }
  ~RuntimeWrap() {
    if (thread_id != std::thread::id{} && thread_id != std::this_thread::get_id()) std::terminate();
    if (ctx) JS_FreeContext(ctx);
    if (rt) JS_FreeRuntime(rt);
  }
  static int InterruptCb(JSRuntime*, void* opaque) {
    auto* self = static_cast<RuntimeWrap*>(opaque);
    if (self->interrupt.load(std::memory_order_relaxed)) return 1;
    if (self->eval_deadline_ms != 0 && MonotonicMs() >= self->eval_deadline_ms) {
      self->interrupt_count.fetch_add(1, std::memory_order_relaxed);
      return 1;
    }
    return 0;
  }
  static uint64_t MonotonicMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
  }
  bool Alive() const { return rt && ctx; }
};

std::string ExceptionText(JSContext* ctx, JSValueConst exception) {
  size_t len = 0;
  const char* s = JS_ToCStringLen(ctx, &len, exception);
  std::string out = s ? std::string(s, len) : std::string("<unprintable exception>");
  if (s) JS_FreeCString(ctx, s);
  if (JS_IsObject(exception)) {
    JSValue stack = JS_GetPropertyStr(ctx, exception, "stack");
    if (!JS_IsUndefined(stack) && !JS_IsException(stack)) {
      size_t sl = 0;
      const char* ss = JS_ToCStringLen(ctx, &sl, stack);
      if (ss) {
        out += "\n";
        out += std::string(ss, sl);
        JS_FreeCString(ctx, ss);
      }
    }
    JS_FreeValue(ctx, stack);
  }
  return out;
}

Value MakeValue(std::shared_ptr<RuntimeWrap> wrap, JSValue v);

struct JsValueImpl : public Value::Impl {
  std::shared_ptr<RuntimeWrap> wrap;
  JSValue value;
  JsValueImpl(std::shared_ptr<RuntimeWrap> w, JSValue v) : wrap(std::move(w)), value(v) {}
  ~JsValueImpl() override {
    if (wrap && wrap->thread_id != std::this_thread::get_id()) std::terminate();
    if (wrap && wrap->ctx) JS_FreeValue(wrap->ctx, value);
  }
  bool Affine() const { return wrap && wrap->thread_id == std::this_thread::get_id(); }
  ValueType TypeOfValue() const override {
    if (!Affine() || !wrap->ctx) return ValueType::kUndefined;
    const int tag = JS_VALUE_GET_TAG(value);
    switch (tag) {
      case JS_TAG_UNDEFINED:
        return ValueType::kUndefined;
      case JS_TAG_NULL:
        return ValueType::kNull;
      case JS_TAG_BOOL:
        return ValueType::kBoolean;
      case JS_TAG_INT:
      case JS_TAG_FLOAT64:
        return ValueType::kNumber;
      case JS_TAG_STRING:
        return ValueType::kString;
      case JS_TAG_BIG_INT:
        return ValueType::kBigInt;
      case JS_TAG_SYMBOL:
        return ValueType::kSymbol;
      case JS_TAG_OBJECT: {
        if (JS_IsFunction(wrap->ctx, value)) return ValueType::kFunction;
        if (JS_IsError(wrap->ctx, value)) return ValueType::kError;
        if (LooksLikePromise(wrap->ctx, value)) return ValueType::kPromise;
        return ValueType::kObject;
      }
      case JS_TAG_EXCEPTION:
        return ValueType::kError;
      default:
        return ValueType::kUndefined;
    }
  }
  bool AsBool() const override {
    if (!Affine() || !wrap->ctx) return false;
    return JS_ToBool(wrap->ctx, value) != 0;
  }
  double AsNum() const override {
    if (!Affine() || !wrap->ctx) return std::nan("");
    double d = 0;
    if (JS_ToFloat64(wrap->ctx, &d, value) < 0) return std::nan("");
    return d;
  }
  std::string AsStr() const override {
    if (!Affine() || !wrap->ctx) return "";
    size_t len = 0;
    const char* s = JS_ToCStringLen(wrap->ctx, &len, value);
    std::string out = s ? std::string(s, len) : "";
    if (s) JS_FreeCString(wrap->ctx, s);
    return out;
  }
  std::string TypeOfStr() const override {
    // مواءمة typeof في JS بدقة (null === "object")
    switch (TypeOfValue()) {
      case ValueType::kUndefined:
        return "undefined";
      case ValueType::kNull:
        return "object";
      case ValueType::kBoolean:
        return "boolean";
      case ValueType::kNumber:
        return "number";
      case ValueType::kString:
        return "string";
      case ValueType::kBigInt:
        return "bigint";
      case ValueType::kSymbol:
        return "symbol";
      case ValueType::kFunction:
        return "function";
      case ValueType::kPromise:
      case ValueType::kError:
      case ValueType::kObject:
        return "object";
    }
    return "undefined";
  }
};

Value MakeValue(std::shared_ptr<RuntimeWrap> wrap, JSValue v) {
  try {
    return Value::Wrap(std::make_shared<JsValueImpl>(wrap, v));
  } catch (...) {
    JS_FreeValue(wrap->ctx, v);
    throw;
  }
}

Value BorrowJsValue(RuntimeWrap* wrap, JSValueConst v) {
  // Native bindings may retain arguments (e.g. timers); retain the real runtime owner.
  return MakeValue(wrap->shared_from_this(), JS_DupValue(wrap->ctx, v));
}

const JsValueImpl* UnwrapImpl(const Value& v) {
  return v.Raw() ? dynamic_cast<const JsValueImpl*>(v.Raw().get()) : nullptr;
}
JsValueImpl* UnwrapImpl(Value& v) {
  return v.Raw() ? dynamic_cast<JsValueImpl*>(v.Raw().get()) : nullptr;
}
JSValue Unwrap(const Value& v) {
  const auto* j = UnwrapImpl(v);
  return j ? j->value : JS_UNDEFINED;
}

// Module specifiers resolve lexically in a virtual root. All I/O goes through
// the descriptor-relative FileService (no realpath/open TOCTOU or ambient access).
char* JsNormalize(JSContext* ctx, const char* base_name, const char* name, void* opaque) {
  try {
    auto* wrap = static_cast<RuntimeWrap*>(opaque);
    if (!wrap || !wrap->options.module_files || !name) return nullptr;
    std::string spec = name, base = base_name ? base_name : "index.mjs";
    if (spec.rfind("./", 0) != 0 && spec.rfind("../", 0) != 0) return nullptr;
    auto slash = base.find_last_of('/');
    auto combined = (slash == std::string::npos ? "" : base.substr(0, slash + 1)) + spec;
    std::vector<std::string> parts;
    std::istringstream stream(combined);
    std::string part;
    while (std::getline(stream, part, '/')) {
      if (part == ".") continue;
      if (part == "..") {
        if (parts.empty()) return nullptr;
        parts.pop_back();
      } else {
        if (part.empty()) return nullptr;
        parts.push_back(part);
      }
    }
    std::string path;
    for (const auto& p : parts) {
      if (!path.empty()) path += '/';
      path += p;
    }
    if (!FileService::ValidPath(path)) return nullptr;
    return js_strdup(ctx, path.c_str());
  } catch (...) {
    JS_ThrowOutOfMemory(ctx);
    return nullptr;
  }
}
JSModuleDef* JsModuleLoader(JSContext* ctx, const char* name, void* opaque) {
  try {
    auto* wrap = static_cast<RuntimeWrap*>(opaque);
    std::vector<uint8_t> data;
    std::string error;
    if (!wrap || !wrap->options.module_files || !name ||
        !wrap->options.module_files->Read(name, 8u * 1024u * 1024u, &data, &error)) {
      JS_ThrowReferenceError(ctx, "module read denied/unavailable");
      return nullptr;
    }
    std::string source(data.begin(), data.end());
    JSValue function = JS_Eval(ctx, source.c_str(), source.size(), name,
                               JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(function)) return nullptr;
    auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(function));
    JS_FreeValue(ctx, function);
    return module;
  } catch (...) {
    JS_ThrowOutOfMemory(ctx);
    return nullptr;
  }
}

}  // namespace

// ================= Context (QuickJS) =================
class QuickContext final : public Context {
 public:
  QuickContext(std::shared_ptr<RuntimeWrap> wrap, Engine* owner)
      : wrap_(std::move(wrap)), owner_(owner) {
    thread_id_ = std::this_thread::get_id();
    wrap_->thread_id = thread_id_;
    JS_SetContextOpaque(wrap_->ctx, wrap_.get());  // trampolines recover the wrap from here
    JS_SetModuleLoaderFunc(wrap_->rt, &JsNormalize, &JsModuleLoader, wrap_.get());
  }

  ~QuickContext() override {
    if (std::this_thread::get_id() != thread_id_) std::terminate();
    // Break native-callback -> Value -> RuntimeWrap ownership cycles explicitly.
    wrap_->native_fns.clear();
    wrap_->context_closed.store(true);
  }
  bool Belongs(const Value& v) const {
    const auto* j = UnwrapImpl(v);
    return !v.IsValid() || (j && j->wrap.get() == wrap_.get());
  }
  EngineKind Kind() const override { return EngineKind::kQuickJS; }
  Engine& Owner() override { return *owner_; }
  std::thread::id ThreadId() const override { return thread_id_; }
  bool CheckThreadAffinity() const override {
    const bool ok = std::this_thread::get_id() == thread_id_;
    if (!ok)
      ULTRA_LOG_ERROR("js", "Context called from a foreign thread — refused (affinity contract)");
    return ok;
  }

  bool EvalScript(const std::string& source, std::string* result, std::string* error) override {
    if (!CheckThreadAffinity() || !wrap_->Alive()) {
      if (error) *error = "engine not available / wrong thread";
      return false;
    }
    BeginEval();
    JSValue v = JS_Eval(wrap_->ctx, source.c_str(), source.size(), "<eval>", JS_EVAL_TYPE_GLOBAL);
    const bool ok = FinishEval(v, result, error);
    EndEval();
    return ok;
  }

  bool EvalModule(const std::string& source, const std::string& module_name,
                  const std::string& base_dir, std::string* result, std::string* error) override {
    if (!CheckThreadAffinity() || !wrap_->Alive()) {
      if (error) *error = "engine not available / wrong thread";
      return false;
    }
    if (!wrap_->options.module_files || wrap_->options.module_files->RootName() != base_dir ||
        !FileService::ValidPath(module_name)) {
      if (error) *error = "module file service/root not authorized";
      return false;
    }
    BeginEval();
    JSValue v = JS_Eval(wrap_->ctx, source.c_str(), source.size(), module_name.c_str(),
                        JS_EVAL_TYPE_MODULE);
    const bool ok = FinishEval(v, result, error);
    EndEval();
    return ok;
  }

  bool CreateUndefined(Value* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    *out = MakeValue(wrap_, JS_UNDEFINED);
    return true;
  }
  bool CreateNull(Value* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    *out = MakeValue(wrap_, JS_NULL);
    return true;
  }
  bool CreateBoolean(bool b, Value* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    *out = MakeValue(wrap_, JS_NewBool(wrap_->ctx, b));
    return true;
  }
  bool CreateNumber(double d, Value* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    *out = MakeValue(wrap_, JS_NewFloat64(wrap_->ctx, d));
    return true;
  }
  bool CreateString(const std::string& str, Value* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    JSValue value = JS_NewStringLen(wrap_->ctx, str.c_str(), str.size());
    if (JS_IsException(value)) {
      JS_FreeValue(wrap_->ctx, JS_GetException(wrap_->ctx));
      return false;
    }
    *out = MakeValue(wrap_, value);
    return true;
  }

  Value GlobalObject() override {
    if (!CheckThreadAffinity()) return Value{};
    return MakeValue(wrap_, JS_GetGlobalObject(wrap_->ctx));
  }

  Value DefineNativeFunction(const std::string& name,
                             std::function<Value(const std::vector<Value>&)> fn,
                             int arity) override {
    if (!CheckThreadAffinity() || !fn || name.empty() || name.find('\0') != std::string::npos ||
        arity < 0 || arity > 255 || wrap_->native_fns.size() >= 32768)
      return Value{};
    const int index = static_cast<int>(wrap_->native_fns.size());
    wrap_->native_fns.push_back(std::move(fn));
    JSValue f = JS_NewCFunctionMagic(wrap_->ctx, &NativeTrampoline, name.c_str(), arity,
                                     JS_CFUNC_generic_magic, index);
    if (JS_IsException(f)) {
      wrap_->native_fns.pop_back();
      JS_FreeValue(wrap_->ctx, JS_GetException(wrap_->ctx));
      return {};
    }
    JSValue global = JS_GetGlobalObject(wrap_->ctx);
    int result = JS_SetPropertyStr(wrap_->ctx, global, name.c_str(), JS_DupValue(wrap_->ctx, f));
    JS_FreeValue(wrap_->ctx, global);
    if (result < 0) {
      JS_FreeValue(wrap_->ctx, f);
      JS_FreeValue(wrap_->ctx, JS_GetException(wrap_->ctx));
      return {};
    }
    return MakeValue(wrap_, f);
  }

  bool SetGlobal(const std::string& name, const Value& v) override {
    if (!CheckThreadAffinity() || !Belongs(v)) return false;
    JSValue global = JS_GetGlobalObject(wrap_->ctx);
    JSValue val = JS_DupValue(wrap_->ctx, Unwrap(v));
    const int rc = JS_SetPropertyStr(wrap_->ctx, global, name.c_str(), val);
    JS_FreeValue(wrap_->ctx, global);
    return rc >= 0;
  }

  bool GetGlobalString(const std::string& name, std::string* out) override {
    if (!CheckThreadAffinity() || !out) return false;
    JSValue global = JS_GetGlobalObject(wrap_->ctx);
    JSValue v = JS_GetPropertyStr(wrap_->ctx, global, name.c_str());
    JS_FreeValue(wrap_->ctx, global);
    if (JS_IsException(v)) {
      JS_FreeValue(wrap_->ctx, JS_GetException(wrap_->ctx));
      return false;
    }
    if (JS_IsUndefined(v)) {
      JS_FreeValue(wrap_->ctx, v);
      return false;
    }
    *out = ToUtf8(v);
    JS_FreeValue(wrap_->ctx, v);
    return true;
  }

  bool GetProperty(const Value& obj, const std::string& key, Value* out) override {
    if (!CheckThreadAffinity() || !out || !Belongs(obj)) return false;
    JSValue v = JS_GetPropertyStr(wrap_->ctx, Unwrap(obj), key.c_str());
    if (JS_IsException(v)) {
      JS_FreeValue(wrap_->ctx, JS_GetException(wrap_->ctx));
      return false;
    }
    *out = MakeValue(wrap_, v);
    return true;
  }

  bool SetProperty(const Value& obj, const std::string& key, const Value& v) override {
    if (!CheckThreadAffinity() || !Belongs(obj) || !Belongs(v)) return false;
    const int rc =
        JS_SetPropertyStr(wrap_->ctx, Unwrap(obj), key.c_str(), JS_DupValue(wrap_->ctx, Unwrap(v)));
    return rc >= 0;
  }

  bool Call(const Value& function, const Value& receiver, const std::vector<Value>& args,
            Value* out, std::string* error) override {
    if (!CheckThreadAffinity()) {
      if (error) *error = "wrong thread";
      return false;
    }
    if (!Belongs(function) || !Belongs(receiver)) {
      if (error) *error = "foreign context value";
      return false;
    }
    for (const auto& arg : args)
      if (!Belongs(arg)) {
        if (error) *error = "foreign context argument";
        return false;
      }
    std::vector<JSValue> js_args;
    js_args.reserve(args.size());
    for (const auto& a : args) js_args.push_back(JS_DupValue(wrap_->ctx, Unwrap(a)));
    BeginEval();
    JSValue v = JS_Call(wrap_->ctx, Unwrap(function), Unwrap(receiver),
                        static_cast<int>(js_args.size()), js_args.data());
    EndEval();
    for (auto& a : js_args) JS_FreeValue(wrap_->ctx, a);
    if (JS_IsException(v)) {
      JSValue ex = JS_GetException(wrap_->ctx);
      if (error) *error = ExceptionText(wrap_->ctx, ex);
      JS_FreeValue(wrap_->ctx, ex);
      JS_FreeValue(wrap_->ctx, v);
      return false;
    }
    if (out)
      *out = MakeValue(wrap_, v);
    else
      JS_FreeValue(wrap_->ctx, v);
    return true;
  }

  size_t PumpMicrotasks(size_t max_jobs) override {
    if (!CheckThreadAffinity()) return 0;
    BeginEval();
    size_t n = 0;
    for (; n < max_jobs; ++n) {
      JSContext* pctx = nullptr;
      const int rc = JS_ExecutePendingJob(wrap_->rt, &pctx);
      if (rc <= 0) {
        if (rc < 0 && pctx) {
          JSValue ex = JS_GetException(pctx);
          ULTRA_LOG_ERROR("js", "uncaught exception in microtask: %s",
                          ExceptionText(pctx, ex).c_str());
          JS_FreeValue(pctx, ex);
        }
        break;
      }
    }
    EndEval();
    return n;
  }

  PromiseState GetPromiseState(const Value& promise, Value* out_value,
                               std::string* error) override {
    if (!CheckThreadAffinity()) {
      if (error) *error = "wrong thread";
      return PromiseState::kPending;
    }
    if (!Belongs(promise)) {
      if (error) *error = "foreign promise";
      return PromiseState::kPending;
    }
    const JSPromiseStateEnum st = JS_PromiseState(wrap_->ctx, Unwrap(promise));
    if (out_value && st != JS_PROMISE_PENDING) {
      JSValue res = JS_PromiseResult(wrap_->ctx, Unwrap(promise));
      *out_value = MakeValue(wrap_, res);
    }
    switch (st) {
      case JS_PROMISE_PENDING:
        return PromiseState::kPending;
      case JS_PROMISE_FULFILLED:
        return PromiseState::kFulfilled;
      case JS_PROMISE_REJECTED:
        return PromiseState::kRejected;
    }
    return PromiseState::kPending;
  }

  std::string ExceptionToString(const Value& exception) override {
    if (!wrap_->Alive()) return "<engine destroyed>";
    if (!CheckThreadAffinity() || !Belongs(exception)) return "foreign exception";
    return ExceptionText(wrap_->ctx, Unwrap(exception));
  }

 private:
  friend class QuickJsEngine;
  std::shared_ptr<RuntimeWrap> wrap_;
  Engine* owner_;

  static JSValue NativeTrampoline(JSContext* ctx, JSValueConst /*this_val*/, int argc,
                                  JSValueConst* argv, int magic) {
    auto* wrap = static_cast<RuntimeWrap*>(JS_GetContextOpaque(ctx));
    if (!wrap || magic < 0 || static_cast<size_t>(magic) >= wrap->native_fns.size())
      return JS_ThrowInternalError(ctx, "native binding index out of range");
    try {
      std::vector<Value> args;
      args.reserve(static_cast<size_t>(argc));
      for (int i = 0; i < argc; ++i) args.push_back(BorrowJsValue(wrap, argv[i]));
      auto callback =
          wrap->native_fns[static_cast<size_t>(magic)];  // safe if binding redefines another native
      Value out = callback(args);
      if (!out.IsValid()) return JS_UNDEFINED;
      if (auto* j = UnwrapImpl(out); j && j->wrap && j->wrap->ctx == ctx)
        return JS_DupValue(ctx, j->value);
      JS_ThrowTypeError(ctx, "native binding returned a value from a different engine/context");
      return JS_EXCEPTION;
    } catch (const std::exception& e) {
      return JS_ThrowInternalError(ctx, "native binding threw: %s", e.what());
    } catch (...) {
      return JS_ThrowInternalError(ctx, "native binding threw an unknown exception");
    }
  }

  void BeginEval() {
    SampleHeapPeak();
    wrap_->interrupt.store(false, std::memory_order_relaxed);
    wrap_->eval_deadline_ms = wrap_->options.time_limit_ms
                                  ? RuntimeWrap::MonotonicMs() + wrap_->options.time_limit_ms
                                  : 0;
  }
  void EndEval() {
    wrap_->eval_deadline_ms = 0;
    SampleHeapPeak();
  }
  void SampleHeapPeak() {
    JSMemoryUsage usage;
    JS_ComputeMemoryUsage(wrap_->rt, &usage);
    const size_t cur = static_cast<size_t>(usage.malloc_size);
    size_t peak = wrap_->heap_peak.load(std::memory_order_relaxed);
    while (cur > peak &&
           !wrap_->heap_peak.compare_exchange_weak(peak, cur, std::memory_order_relaxed)) {
    }
  }
  bool FinishEval(JSValue v, std::string* result, std::string* error) {
    SampleHeapPeak();
    if (JS_IsException(v)) {
      JSValue ex = JS_GetException(wrap_->ctx);
      if (error) *error = ExceptionText(wrap_->ctx, ex);
      JS_FreeValue(wrap_->ctx, ex);
      JS_FreeValue(wrap_->ctx, v);
      return false;
    }
    if (result) *result = ToUtf8(v);
    JS_FreeValue(wrap_->ctx, v);
    return true;
  }
  std::string ToUtf8(JSValueConst v) {
    size_t len = 0;
    const char* s = JS_ToCStringLen(wrap_->ctx, &len, v);
    std::string out = s ? std::string(s, len) : std::string("<unprintable>");
    if (s) JS_FreeCString(wrap_->ctx, s);
    return out;
  }
};

// ================= Engine (QuickJS) =================
class QuickJsEngine final : public Engine {
 public:
  explicit QuickJsEngine(const EngineOptions& opts) : options_(opts) {}
  ~QuickJsEngine() override {
    if (!OwnerThread()) std::terminate();
    Shutdown();
  }

  EngineKind Kind() const override { return EngineKind::kQuickJS; }
  const EngineOptions& Options() const override { return options_; }
  EngineCapabilities Capabilities() const override {
    EngineCapabilities c;
    c.engine_name = "QuickJS";
#ifdef CONFIG_VERSION
    c.engine_version = CONFIG_VERSION;
#else
    c.engine_version = "2024-01-13";
#endif
    c.supports_modules = true;
    c.supports_promises = true;
    c.supports_bigint = true;
    c.supports_wasm = false;  // No WebAssembly implementation is linked in this backend.
    c.supports_gc_api = true;
    c.supports_memory_limit = true;
    c.supports_time_limit = true;
    c.supports_top_level_await = false;
    c.max_heap_limit_hint = 0;
    return c;
  }

  std::unique_ptr<Context> NewContext() override {
    if (!OwnerThread()) return nullptr;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    contexts_.erase(std::remove_if(contexts_.begin(), contexts_.end(),
                                   [](const auto& w) { return w->context_closed.load(); }),
                    contexts_.end());
    auto wrap = std::make_shared<RuntimeWrap>(options_);
    if (!wrap->Alive()) {
      ULTRA_LOG_ERROR("js", "QuickJS runtime/context creation failed");
      return nullptr;
    }
    wrap->options = options_;  // حدود المحرك تُورَّث للسياق (كان هذا سبب تعليق while(true))
    if (options_.memory_limit_bytes) JS_SetMemoryLimit(wrap->rt, options_.memory_limit_bytes);
    contexts_.push_back(wrap);  // engine keeps a strong ref for diagnostics/shutdown
    return std::make_unique<QuickContext>(wrap, this);
  }

  void CollectGarbage() override {
    if (!OwnerThread()) return;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    for (auto& w : contexts_)
      if (w->rt) JS_RunGC(w->rt);
  }
  size_t HeapSizeBytes() const override {
    if (!OwnerThread()) return 0;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    size_t total = 0;
    for (const auto& w : contexts_) {
      JSMemoryUsage usage;
      JS_ComputeMemoryUsage(w->rt, &usage);
      total += static_cast<size_t>(usage.malloc_size);
    }
    return total;
  }
  size_t HeapPeakBytes() const override {
    if (!OwnerThread()) return 0;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    size_t peak = 0;
    for (const auto& w : contexts_)
      peak = std::max(peak, w->heap_peak.load(std::memory_order_relaxed));
    return peak;
  }
  void SetMemoryLimit(size_t bytes) override {
    if (!OwnerThread()) return;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    options_.memory_limit_bytes = bytes;
    for (auto& w : contexts_) JS_SetMemoryLimit(w->rt, bytes);
  }
  void SetTimeLimitMs(uint64_t ms) override {
    if (!OwnerThread()) return;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    options_.time_limit_ms = ms;
    for (auto& w : contexts_) w->options.time_limit_ms = ms;
  }
  void RequestInterrupt() override {
    std::lock_guard<std::mutex> lock(contexts_mu_);
    for (auto& w : contexts_) w->interrupt.store(true, std::memory_order_relaxed);
  }
  bool InterruptPending() const override {
    std::lock_guard<std::mutex> lock(contexts_mu_);
    for (const auto& w : contexts_)
      if (w->interrupt_count.load(std::memory_order_relaxed) > 0) return true;
    return false;
  }
  void Shutdown() override {
    if (!OwnerThread()) return;
    std::lock_guard<std::mutex> lock(contexts_mu_);
    for (auto& w : contexts_) {
      w->interrupt.store(true, std::memory_order_relaxed);
    }
    contexts_
        .clear();  // المراجع الأخيرة قد تعيش في Values — الملكية المشتركة تضمن عدم use-after-free
  }

 private:
  const std::thread::id owner_thread_ = std::this_thread::get_id();
  bool OwnerThread() const { return owner_thread_ == std::this_thread::get_id(); }
  mutable std::mutex contexts_mu_;
  EngineOptions options_;
  std::vector<std::shared_ptr<RuntimeWrap>> contexts_;
};

// ================= Engine factory =================
// مُعرّف في v8_ultra/src/v8_backend.cpp (الوحدة اختيارية). weak: إن لم تُربط v8_ultra
// فالرمز يحل إلى nullptr ونعود لرسالة «غير متاح» بدل فشل الربط.
std::unique_ptr<Engine> CreateV8Engine(const EngineOptions& options) __attribute__((weak));

std::unique_ptr<Engine> Engine::Create(EngineKind kind, const EngineOptions& options) {
  switch (kind) {
    case EngineKind::kQuickJS: {
      auto e = std::make_unique<QuickJsEngine>(options);
      if (!e->Capabilities().supports_promises) return nullptr;  // sanity — never happens
      return e;
    }
    case EngineKind::kV8:
      if (&CreateV8Engine) {  // رمز weak: يُعرَّف فقط عند ربط v8_ultra
        auto e = CreateV8Engine(options);
        if (e) return e;
        // الإنشاء فشل (isolate غير متاح) — سجّل وأعد nullptr بدل تعطل
        ULTRA_LOG_ERROR(
            "js", "V8 backend linked but isolate failed to start — انظر docs/ENGINE-MANIFEST.md");
        return nullptr;
      }
      ULTRA_LOG_ERROR(
          "js",
          "V8 backend غير مربوط في هذه النسخة — QuickJS هو المحرك المُدمج. "
          "للتفعيل: tools/engine/build_v8core.sh ثم اربط v8_ultra (انظر docs/ENGINE-MANIFEST.md).");
      return nullptr;
  }
  return nullptr;
}

bool Engine::Available(EngineKind kind) {
  switch (kind) {
    case EngineKind::kQuickJS:
      return true;
    case EngineKind::kV8: {
      if (!&CreateV8Engine) return false;  // غير مربوط — بلا ضجيج
      // probe حقيقي بلا سياق دائم: محرك مؤقت + تقييم 0+0 ثم تدمير
      auto probe = CreateV8Engine(EngineOptions{});
      if (!probe) return false;
      auto ctx = probe->NewContext();
      const bool ok = ctx && ctx->EvalScript("0+0", nullptr, nullptr);
      probe->Shutdown();
      return ok;
    }
  }
  return false;
}

EngineCapabilities Engine::Probe(EngineKind kind) {
  switch (kind) {
    case EngineKind::kQuickJS: {
      EngineCapabilities c;
      c.engine_name = "QuickJS";
      c.engine_version = "2024-01-13";
      c.supports_modules = true;
      c.supports_promises = true;
      c.supports_bigint = true;
      c.supports_wasm = false;
      c.supports_gc_api = true;
      c.supports_memory_limit = true;
      c.supports_time_limit = true;
      c.supports_top_level_await = false;
      return c;
    }
    case EngineKind::kV8: {
      if (!&CreateV8Engine) {
        EngineCapabilities c;
        c.engine_name = "V8";
        c.engine_version = "unavailable (v8_ultra not linked)";
        return c;  // كل supports_* = false — صادق
      }
      auto probe = CreateV8Engine(EngineOptions{});
      if (!probe) {
        EngineCapabilities c;
        c.engine_name = "V8";
        c.engine_version = "linked but isolate failed to start";
        return c;
      }
      EngineCapabilities caps = probe->Capabilities();
      probe->Shutdown();
      return caps;
    }
  }
  return EngineCapabilities{};
}

std::vector<EngineKind> Engine::Enumerate() { return {EngineKind::kQuickJS, EngineKind::kV8}; }

}  // namespace ultra::js
