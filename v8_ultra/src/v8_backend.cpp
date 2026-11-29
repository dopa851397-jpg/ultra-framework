// Ultra V8 Engine — الجانب «Ultra» (libstdc++، g++/clang النظام).
// يستهلك نواة libultra_v8core.a حصريًا عبر ultra_v8_c.h — لا رؤوس V8 هنا،
// فلا تتسرب رطوبة libc++/sandbox إلى بقية Ultra، ولا تُعيد Ultra بناء V8.
// تصنيف الصدق: QuickJS هو المحرك الافتراضي؛ V8 يُفعّل عند ربط v8_ultra مع
// النواة (انظر tools/engine/build_v8core.sh و docs/ENGINE-MANIFEST.md).
#include "ultra/js/engine.hpp"
#include "ultra/memory.hpp"
#include "ultra/log.hpp"
#include "ultra_v8_c.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

namespace ultra::js {

// ---------- غلاف المحرك المشترك بين القيم والسياق (يرثه القيم لإبقائه حيًا) ----------
struct V8EngineWrap {
  ultra_v8_engine* engine = nullptr;   // nullptr بعد Shutdown
  std::atomic<bool> alive{true};
  size_t memory_limit_requested = 0;   // للتشخيص (V8 يثبّت حد الكومة عند إنشاء العزل)
};

struct V8NativeBinding {
  ultra_v8_context* ctx = nullptr;              // صالح طالما السياق حي (النداء دائمًا داخله)
  std::shared_ptr<V8EngineWrap> engine;         // تثبيت المحرك أثناء النداء
  std::function<Value(const std::vector<Value>&)> fn;
};

// ---------- القيمة ----------
struct V8ValueImpl : public Value::Impl {
  std::shared_ptr<V8EngineWrap> engine;
  ultra_v8_value* raw = nullptr;       // ملكية
  bool handed_off = false;             // أُخذت الملكية بواسطة Take() (قيمة إرجاع native)

  V8ValueImpl(std::shared_ptr<V8EngineWrap> e, ultra_v8_value* v)
      : engine(std::move(e)), raw(v) {}
  ~V8ValueImpl() override {
    if (raw && !handed_off) ultra_v8_value_release(raw);
  }

  ValueType TypeOfValue() const override {
    switch (ultra_v8_value_type(raw)) {
      case ULTRA_V8_TYPE_UNDEFINED: return ValueType::kUndefined;
      case ULTRA_V8_TYPE_NULL: return ValueType::kNull;
      case ULTRA_V8_TYPE_BOOLEAN: return ValueType::kBoolean;
      case ULTRA_V8_TYPE_NUMBER: return ValueType::kNumber;
      case ULTRA_V8_TYPE_STRING: return ValueType::kString;
      case ULTRA_V8_TYPE_BIGINT: return ValueType::kBigInt;
      case ULTRA_V8_TYPE_OBJECT: return ValueType::kObject;
      case ULTRA_V8_TYPE_FUNCTION: return ValueType::kFunction;
      case ULTRA_V8_TYPE_SYMBOL: return ValueType::kSymbol;
      case ULTRA_V8_TYPE_PROMISE: return ValueType::kPromise;
      case ULTRA_V8_TYPE_ERROR: return ValueType::kError;
      default: return ValueType::kUndefined;
    }
  }
  bool AsBool() const override { return ultra_v8_value_as_boolean(raw) != 0; }
  double AsNum() const override { return ultra_v8_value_as_number(raw); }
  std::string AsStr() const override {
    char* s = ultra_v8_value_as_string(raw);
    if (!s) return "";
    std::string out(s);
    ultra_v8_string_free(s);
    return out;
  }
  std::string TypeOfStr() const override {
    char* s = ultra_v8_value_typeof(raw);
    if (!s) return "undefined";
    std::string out(s);
    ultra_v8_string_free(s);
    return out;
  }
  // ينقل الملكية إلى المرمّي (قيمة إرجاع native fn). يستدعى مرة واحدة.
  ultra_v8_value* Take() {
    handed_off = true;
    ultra_v8_value* r = raw;
    raw = nullptr;
    return r;
  }
};

static ultra_v8_value* ToRaw(const Value& v) {
  if (!v.IsValid()) return nullptr;
  auto* impl = dynamic_cast<V8ValueImpl*>(v.Raw().get());
  return impl ? impl->raw : nullptr;
}
// يعيد قيمة Ultra مملوكة تحجب المرجع المعطى (تستهلك الملكية).
static Value TakeOwned(std::shared_ptr<V8EngineWrap> engine, ultra_v8_value* raw) {
  if (!raw) return {};
  return Value::Wrap(std::make_shared<V8ValueImpl>(std::move(engine), raw));
}

// ---------- Trampoline: native binding يُستدعى من داخل JS ----------
static ultra_v8_value* V8NativeTrampoline(void* userdata, const ultra_v8_value* const* args,
                                          size_t argc) {
  auto* binding = static_cast<V8NativeBinding*>(userdata);
  if (!binding || !binding->ctx || !binding->engine) return nullptr;   // undefined
  auto engine = binding->engine;   // تثبيت محلي للمحرك أثناء النداء
  auto* ctx = binding->ctx;
  try {
    std::vector<Value> js_args;
    js_args.reserve(argc);
    for (size_t i = 0; i < argc; ++i) {
      const ultra_v8_value* a = args ? args[i] : nullptr;
      if (!a) { js_args.emplace_back(); continue; }
      // نسخ مستقل (مرجع جديد للقشرة) — لا اقتران أعمار مع الـ trampoline
      js_args.push_back(TakeOwned(engine, ultra_v8_value_clone(a)));
    }
    Value out = binding->fn(js_args);
    if (!out.IsValid()) return nullptr;  // undefined
    if (auto* impl = dynamic_cast<V8ValueImpl*>(out.Raw().get())) {
      if (impl->engine == engine) return impl->Take();
    }
    const char* msg = "native binding returned a value from a different engine/context";
    ultra_v8_context_set_native_throw(ctx, msg, std::strlen(msg));
    return nullptr;
  } catch (const std::exception& e) {
    const std::string msg = std::string("native binding threw: ") + e.what();
    ultra_v8_context_set_native_throw(ctx, msg.data(), msg.size());
    return nullptr;
  } catch (...) {
    const char* msg = "native binding threw an unknown exception";
    ultra_v8_context_set_native_throw(ctx, msg, std::strlen(msg));
    return nullptr;
  }
}

// ---------- السياق (V8) ----------
class V8Context final : public Context {
 public:
  V8Context(std::shared_ptr<V8EngineWrap> engine, ultra_v8_context* ctx, Engine* owner)
      : engine_(std::move(engine)), ctx_(ctx), owner_(owner) {
    thread_id_ = std::this_thread::get_id();
  }
  ~V8Context() override {
    // المحرك الحي يحرر السياق مباشرة؛ بعد Shutdown العزل مات — لا تلمس شيئًا
    if (ctx_ && engine_ && engine_->alive.load(std::memory_order_relaxed) && engine_->engine)
      ultra_v8_context_dispose(ctx_);
    ctx_ = nullptr;
  }

  EngineKind Kind() const override { return EngineKind::kV8; }
  Engine& Owner() override { return *owner_; }

  std::thread::id ThreadId() const override { return thread_id_; }
  bool CheckThreadAffinity() const override {
    if (std::this_thread::get_id() == thread_id_) return true;
    ULTRA_LOG_ERROR("js", "Context called from a foreign thread — refused (affinity contract)");
    return false;
  }

  bool EvalScript(const std::string& source, std::string* result, std::string* error) override {
    if (!CheckThreadAffinity() || !engine_->alive) {
      if (error) *error = "engine not available / wrong thread";
      return false;
    }
    int ok = ULTRA_V8_EVAL_INTERNAL;
    char* err = nullptr;
    char* r = ultra_v8_context_eval_script(ctx_, source.data(), source.size(), &ok, &err);
    if (ok == ULTRA_V8_EVAL_OK) {
      if (result) *result = r ? r : "";
      if (r) ultra_v8_string_free(r);
      if (err) ultra_v8_string_free(err);
      return true;
    }
    if (error) *error = err ? err : "unknown V8 error";
    if (err) ultra_v8_string_free(err);
    if (r) ultra_v8_string_free(r);
    return false;
  }

  bool EvalModule(const std::string& source, const std::string& module_name,
                  const std::string& base_dir, std::string* result, std::string* error) override {
    if (!CheckThreadAffinity() || !engine_->alive) {
      if (error) *error = "engine not available / wrong thread";
      return false;
    }
    int ok = ULTRA_V8_EVAL_INTERNAL;
    char* err = nullptr;
    char* r = ultra_v8_context_eval_module(ctx_, source.data(), source.size(), module_name.c_str(),
                                           base_dir.c_str(), &ok, &err);
    if (ok == ULTRA_V8_EVAL_OK) {
      if (result) *result = r ? r : "";
      if (r) ultra_v8_string_free(r);
      if (err) ultra_v8_string_free(err);
      return true;
    }
    if (error) *error = err ? err : "unknown V8 error";
    if (err) ultra_v8_string_free(err);
    if (r) ultra_v8_string_free(r);
    return false;
  }

  bool CreateUndefined(Value* out) override { return MakeSimple(out, ultra_v8_value_undefined(ctx_)); }
  bool CreateNull(Value* out) override { return MakeSimple(out, ultra_v8_value_null(ctx_)); }
  bool CreateBoolean(bool b, Value* out) override { return MakeSimple(out, ultra_v8_value_boolean(ctx_, b ? 1 : 0)); }
  bool CreateNumber(double d, Value* out) override { return MakeSimple(out, ultra_v8_value_number(ctx_, d)); }
  bool CreateString(const std::string& s, Value* out) override {
    return MakeSimple(out, ultra_v8_value_string(ctx_, s.data(), s.size()));
  }

  Value GlobalObject() override {
    if (!CheckThreadAffinity()) return {};
    return TakeOwned(engine_, ultra_v8_global_object(ctx_));
  }

  Value DefineNativeFunction(const std::string& name,
                             std::function<Value(const std::vector<Value>&)> fn,
                             int arity) override {
    if (!CheckThreadAffinity() || !engine_->alive) return {};
    auto binding = std::make_shared<V8NativeBinding>();
    binding->ctx = ctx_;
    binding->engine = engine_;
    binding->fn = std::move(fn);
    bindings_.push_back(binding);
    ultra_v8_value* raw = ultra_v8_context_define_native_function(
        ctx_, name.data(), name.size(), &V8NativeTrampoline, arity, binding.get(),
        /*userdata_release=*/nullptr);
    if (!raw) {
      bindings_.pop_back();
      return {};
    }
    return TakeOwned(engine_, raw);
  }

  bool SetGlobal(const std::string& name, const Value& v) override {
    if (!CheckThreadAffinity()) return false;
    return ultra_v8_set_global(ctx_, name.data(), name.size(), ToRaw(v)) == ULTRA_V8_EVAL_OK;
  }
  bool GetGlobalString(const std::string& name, std::string* out) override {
    if (!out) return false;
    if (!CheckThreadAffinity()) return false;
    char* s = nullptr;
    const int rc = ultra_v8_get_global_string(ctx_, name.data(), name.size(), &s);
    if (rc != ULTRA_V8_EVAL_OK) {
      if (s) ultra_v8_string_free(s);
      return false;
    }
    *out = s ? std::string(s) : std::string();
    if (s) ultra_v8_string_free(s);
    return true;
  }
  bool GetProperty(const Value& obj, const std::string& key, Value* out) override {
    if (!out) return false;
    if (!CheckThreadAffinity()) return false;
    ultra_v8_value* raw = nullptr;
    const int rc = ultra_v8_object_get(ctx_, ToRaw(obj), key.data(), key.size(), &raw);
    if (rc != ULTRA_V8_EVAL_OK) {
      if (raw) ultra_v8_value_release(raw);
      return false;
    }
    *out = TakeOwned(engine_, raw);
    return true;
  }
  bool SetProperty(const Value& obj, const std::string& key, const Value& v) override {
    if (!CheckThreadAffinity()) return false;
    return ultra_v8_object_set(ctx_, ToRaw(obj), key.data(), key.size(), ToRaw(v)) == ULTRA_V8_EVAL_OK;
  }

  bool Call(const Value& function, const Value& receiver, const std::vector<Value>& args,
            Value* out, std::string* error) override {
    if (!CheckThreadAffinity() || !engine_->alive) {
      if (error) *error = "engine not available / wrong thread";
      return false;
    }
    std::vector<const ultra_v8_value*> argv;
    argv.reserve(args.size());
    for (const auto& a : args) argv.push_back(ToRaw(a));
    ultra_v8_value* raw_out = nullptr;
    char* err = nullptr;
    const int rc = ultra_v8_context_call(ctx_, ToRaw(function), ToRaw(receiver), argv.data(),
                                         argv.size(), out ? &raw_out : nullptr, &err);
    if (rc != ULTRA_V8_EVAL_OK) {
      if (out) *out = {};
      if (error) *error = err ? err : "call failed";
      if (err) ultra_v8_string_free(err);
      return false;
    }
    if (err) ultra_v8_string_free(err);
    if (out) *out = TakeOwned(engine_, raw_out);
    else if (raw_out) ultra_v8_value_release(raw_out);
    return true;
  }

  size_t PumpMicrotasks(size_t max_jobs) override {
    if (!CheckThreadAffinity() || !engine_->alive) return 0;
    return ultra_v8_context_pump_microtasks(ctx_, max_jobs);
  }

  PromiseState GetPromiseState(const Value& promise, Value* out_value, std::string* error) override {
    if (!CheckThreadAffinity() || !engine_->alive) {
      if (error) *error = "wrong thread / engine shut down";
      return PromiseState::kPending;
    }
    ultra_v8_value* raw_out = nullptr;
    const int st = ultra_v8_value_promise_state(ctx_, ToRaw(promise), out_value ? &raw_out : nullptr);
    switch (st) {
      case ULTRA_V8_PROMISE_FULFILLED:
        if (out_value) *out_value = TakeOwned(engine_, raw_out);
        return PromiseState::kFulfilled;
      case ULTRA_V8_PROMISE_REJECTED:
        if (out_value) *out_value = TakeOwned(engine_, raw_out);
        return PromiseState::kRejected;
      case ULTRA_V8_PROMISE_PENDING: return PromiseState::kPending;
      default:
        if (error) *error = "value is not a promise";
        return PromiseState::kPending;
    }
  }

  std::string ExceptionToString(const Value& exception) override {
    if (!engine_->alive) return "<engine destroyed>";
    char* s = ultra_v8_exception_to_string(ctx_, ToRaw(exception));
    if (!s) return "<exception?>";
    std::string out(s);
    ultra_v8_string_free(s);
    return out;
  }

 private:
  bool MakeSimple(Value* out, ultra_v8_value* raw) {
    if (!out) {
      if (raw) ultra_v8_value_release(raw);
      return false;
    }
    if (!raw) return false;
    *out = TakeOwned(engine_, raw);
    return true;
  }

  std::shared_ptr<V8EngineWrap> engine_;
  ultra_v8_context* ctx_ = nullptr;
  Engine* owner_ = nullptr;
  std::vector<std::shared_ptr<V8NativeBinding>> bindings_;
};

// ---------- المحرك (V8) ----------
class V8Engine final : public Engine {
 public:
  explicit V8Engine(const EngineOptions& opts) : options_(opts) {
    auto wrap = std::make_shared<V8EngineWrap>();
    wrap->memory_limit_requested = opts.memory_limit_bytes;
    wrap->engine = ultra_v8_engine_create(opts.diagnostic_name.empty() ? "ultra.app"
                                                                       : opts.diagnostic_name.c_str(),
                                          opts.memory_limit_bytes, opts.time_limit_ms);
    wrap_ = std::move(wrap);
  }
  ~V8Engine() override { Shutdown(); }

  EngineKind Kind() const override { return EngineKind::kV8; }
  EngineCapabilities Capabilities() const override {
    EngineCapabilities c;
    c.engine_name = "V8";
    c.engine_version = ultra_v8_engine_version();   // "16.0.0"
    c.supports_modules = true;                      // ES modules (اختبار js_tests)
    c.supports_promises = true;
    c.supports_bigint = true;                       // V8 يدعم BigInt منذ الإصدار 6.6
    c.supports_wasm = false;                        // لم تُفعل/تُختبر بعد — صادق
    c.supports_gc_api = true;                       // Engine::CollectGarbage → LowMemoryNotification
    c.supports_memory_limit = true;                 // NearHeapLimitCallback → TerminateExecution
    c.supports_time_limit = true;                   // DeadlineGuard → TerminateExecution
    c.supports_top_level_await = false;             // sync FFI: pending TLA → خطأ صادق (موثق)
    c.max_heap_limit_hint = 0;
    return c;
  }
  const EngineOptions& Options() const override { return options_; }

  bool Available() const { return wrap_ && wrap_->alive && wrap_->engine; }

  std::unique_ptr<Context> NewContext() override {
    if (!Available()) {
      ULTRA_LOG_ERROR("js", "V8 engine not available (isolate failed or shut down)");
      return nullptr;
    }
    ultra_v8_context* ctx = ultra_v8_context_new(wrap_->engine);
    if (!ctx) {
      ULTRA_LOG_ERROR("js", "V8 context creation failed: %s", ultra_v8_engine_last_error(wrap_->engine));
      return nullptr;
    }
    return std::make_unique<V8Context>(wrap_, ctx, this);
  }

  void CollectGarbage() override {
    if (!Available()) return;
    ultra_v8_engine_collect_garbage(wrap_->engine);
  }
  size_t HeapSizeBytes() const override {
    return Available() ? ultra_v8_engine_heap_size_bytes(wrap_->engine) : 0;
  }
  size_t HeapPeakBytes() const override {
    return Available() ? ultra_v8_engine_heap_peak_bytes(wrap_->engine) : 0;
  }
  void SetMemoryLimit(size_t bytes) override {
    if (!Available()) return;
    // V8 يثبّت قيد الكومة عند إنشاء العزل فقط — تغييره بعد فوات الأوان غير ممكن؛
    // نُمرّر الطلب ونسجّل بصدق (انظر ultra_v8_engine_set_memory_limit).
    ultra_v8_engine_set_memory_limit(wrap_->engine, bytes);
    if (bytes != options_.memory_limit_bytes) {
      ULTRA_LOG_ERROR("js",
                      "V8: memory limit is isolate-creation-time; pass via EngineOptions before NewContext");
    }
  }
  void SetTimeLimitMs(uint64_t ms) override {
    if (!Available()) return;
    options_.time_limit_ms = ms;
    ultra_v8_engine_set_time_limit_ms(wrap_->engine, ms);
  }
  void RequestInterrupt() override {
    if (!Available()) return;
    ultra_v8_engine_request_interrupt(wrap_->engine);
  }
  bool InterruptPending() const override {
    return Available() && ultra_v8_engine_interrupt_pending(wrap_->engine) != 0;
  }
  void Shutdown() override {
    if (!wrap_) return;
    auto* eng = wrap_->engine;
    if (wrap_->alive.exchange(false, std::memory_order_acq_rel)) {
      if (eng) ultra_v8_engine_destroy(eng);
    }
    wrap_->engine = nullptr;
  }

 private:
  EngineOptions options_;
  std::shared_ptr<V8EngineWrap> wrap_;
};

// ---------- factory المشتركة بين backends (تُطلق من quickjs_backend.cpp كرمز weak) ----------
std::unique_ptr<Engine> CreateV8Engine(const EngineOptions& options) {
  auto e = std::make_unique<V8Engine>(options);
  if (!e->Available()) {
    ULTRA_LOG_ERROR("js", "V8 backend requested but isolate could not start (see docs/ENGINE-MANIFEST.md)");
    return nullptr;
  }
  return e;
}

}  // namespace ultra::js
