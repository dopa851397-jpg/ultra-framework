// Ultra JavaScript Engine Interface — المستوى العلوي الموحّد لمحركات JavaScript في Ultra.
// أي محرك (QuickJS الآن، V8 لاحقاً) ينفذ هذه الواجهة؛ النواة لا تستورد أي رأس محرك بعينه.
//
// عقود الواجهة:
//  * الخيوط: Context غير thread-safe. كل استدعاء Context يُصرح بأنه يجب أن يجري على
//    خيط إنشاء الـ Context؛ الاستدعاء من خيط آخر يفشل بأمان (false + خطأ مسجل).
//  * الملكية: Value قيم خفيفة المشاركة؛ إبطالها يتطلب إبطال كل النسخ (RAII آمن).
//  * الحدود: حد الذاكرة وحد الزمن في Eval قابلان للتهيئة لكل محرك (تنفيذ حقيقي عبر
//    آليات المحرك، لا مؤقتات شكلية).
//  * الأخطاء: لا استثناءات C++ تعبر الحدود لأخطاء JavaScript؛ الأخطاء ترجع كـ string.
#pragma once
#include "ultra/file_service.hpp"
#include "ultra/memory.hpp"  // Ultra MemoryLedger (JS heap muhasebe burada)
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ultra::js {

class Engine;  // forward declaration — Context::Owner() references it

enum class EngineKind : uint8_t { kQuickJS, kV8 };
const char* ToString(EngineKind kind);

enum class PromiseState : uint8_t { kPending, kFulfilled, kRejected };
const char* ToString(PromiseState s);

enum class ValueType : uint8_t {
  kUndefined,
  kNull,
  kBoolean,
  kNumber,
  kString,
  kBigInt,
  kObject,
  kFunction,
  kSymbol,
  kPromise,
  kError,
};
const char* ToString(ValueType t);

// قدرات المحرك الفعلية (تُقاس، لا تُفترض).
struct EngineCapabilities {
  std::string engine_name;
  std::string engine_version;
  bool supports_modules = false;  // ES modules (eval + import)
  bool supports_promises = false;
  bool supports_bigint = false;
  bool supports_wasm = false;    // يُعلن فقط عند توفر WebAssembly فعليًا
  bool supports_gc_api = false;  // واجهة GC يدوية (JS_RunGC..)
  bool supports_memory_limit = false;
  bool supports_time_limit = false;  // إيقاف تنفيذي حقيقي (interrupt)
  bool supports_top_level_await = false;
  size_t max_heap_limit_hint = 0;  // 0 = بلا حد موثق
};

struct EngineOptions {
  std::shared_ptr<FileService>
      module_files;  // explicit rooted, revocable file service; null denies module file reads
  std::shared_ptr<MemoryLedger>
      ledger;                     // optional per-app accounting; null = legacy process ledger
  size_t memory_limit_bytes = 0;  // 0 = بلا حد؛ يُترسخ عبر JS_SetMemoryLimit في QuickJS
  uint64_t time_limit_ms = 0;     // 0 = بلا حد؛ حد زمني لكل عملية Eval عبر interrupt
  std::string diagnostic_name;    // "ultra.app.<id>" — تُطبع في تقارير/الأعطال
};

class Context;
class Value;

// Value — shared lifetime; access and last-reference destruction require its creator thread.
// Context/Engine destruction is owner-thread-only. RequestInterrupt is synchronized.
// Values may outlive Context; Context::Owner requires the Engine object to remain alive.
class Value {
 public:
  Value() = default;
  bool IsValid() const { return impl_ != nullptr; }
  ValueType Type() const;
  bool IsUndefined() const { return Type() == ValueType::kUndefined; }
  bool IsNull() const { return Type() == ValueType::kNull; }
  bool IsBoolean() const { return Type() == ValueType::kBoolean; }
  bool IsNumber() const { return Type() == ValueType::kNumber; }
  bool IsString() const { return Type() == ValueType::kString; }
  bool IsObject() const { return Type() == ValueType::kObject; }
  bool IsFunction() const { return Type() == ValueType::kFunction; }
  bool IsPromise() const { return Type() == ValueType::kPromise; }

  bool AsBoolean() const;        // false إن لم يكن boolean
  double AsNumber() const;       // NaN إن لم يكن رقمًا
  std::string AsString() const;  // "" إن لم يكن نصًا
  std::string TypeOf() const;    // نتيجة typeof في JS

  // محرك-خاص: تُنفذه كل backend (QuickJS / V8). تعريف الواجهة هنا (لا في .cpp)
  // حتى تتشارك المحركات نفس Value accessors بلا رمز مشترك لكل backend.
  struct Impl {
    virtual ~Impl() = default;
    virtual ValueType TypeOfValue() const = 0;
    virtual bool AsBool() const = 0;
    virtual double AsNum() const = 0;
    virtual std::string AsStr() const = 0;
    virtual std::string TypeOfStr() const = 0;
  };

 public:
  // --- سطح داخلي للمحركات فقط (تطبيقات Ultra تستخدم factories في Context) ---
  static Value Wrap(std::shared_ptr<Impl> impl) { return Value(std::move(impl)); }
  const std::shared_ptr<Impl>& Raw() const { return impl_; }

 private:
  explicit Value(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
  std::shared_ptr<Impl> impl_;
};

class Context {
 public:
  virtual ~Context() = default;
  std::weak_ptr<void> Lifetime() const { return lifetime_; }
  virtual EngineKind Kind() const = 0;
  virtual Engine& Owner() = 0;

  // الخيط: الاستدعاءات أدناه يجب أن تجري على خيط الإنشاء.
  virtual std::thread::id ThreadId() const = 0;
  virtual bool CheckThreadAffinity() const = 0;  // false + خطأ مسجل عند مخالفة الخيط

  // تنفيذ نص كمخطوط (script) كلاسيكي.
  virtual bool EvalScript(const std::string& source, std::string* result, std::string* error) = 0;
  // تنفيذ وحدة ES (module) مع تحميل الاستيرادات من نظام الملفات بأمان (مسارات داخل base_dir فقط).
  virtual bool EvalModule(const std::string& source, const std::string& module_name,
                          const std::string& base_dir, std::string* result, std::string* error) = 0;

  // مصانع قيم (مطلوبة للـ native bindings)
  virtual bool CreateUndefined(Value* out) = 0;
  virtual bool CreateNull(Value* out) = 0;
  virtual bool CreateBoolean(bool b, Value* out) = 0;
  virtual bool CreateNumber(double d, Value* out) = 0;
  virtual bool CreateString(const std::string& s, Value* out) = 0;

  // قيم وعناصر عامة
  virtual Value GlobalObject() = 0;
  virtual Value DefineNativeFunction(const std::string& name,
                                     std::function<Value(const std::vector<Value>& args)> fn,
                                     int arity) = 0;  // binding دالة C++ كـ JS native function
  virtual bool SetGlobal(const std::string& name, const Value& v) = 0;
  virtual bool GetGlobalString(const std::string& name, std::string* out) = 0;
  virtual bool GetProperty(const Value& obj, const std::string& key, Value* out) = 0;
  virtual bool SetProperty(const Value& obj, const std::string& key, const Value& v) = 0;
  virtual bool Call(const Value& function, const Value& receiver, const std::vector<Value>& args,
                    Value* out, std::string* error) = 0;

  // Promises + microtasks
  virtual size_t PumpMicrotasks(size_t max_jobs = 1024) = 0;  // يُرجع عدد المهام المنفذة
  virtual PromiseState GetPromiseState(const Value& promise, Value* out_value,
                                       std::string* error) = 0;

  // أخطاء JS → نص
  virtual std::string ExceptionToString(const Value& exception) = 0;

 protected:
  std::thread::id thread_id_;

 private:
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
};

class Engine : public std::enable_shared_from_this<Engine> {
 public:
  virtual ~Engine() = default;

  static std::unique_ptr<Engine> Create(EngineKind kind, const EngineOptions& options = {});
  static bool Available(EngineKind kind);            // probe بلا إنشاء سياق
  static EngineCapabilities Probe(EngineKind kind);  // قدرات فعلية مكتشفة
  static std::vector<EngineKind> Enumerate();        // المرتبة حسب التوفر

  virtual EngineKind Kind() const = 0;
  virtual EngineCapabilities Capabilities() const = 0;
  virtual const EngineOptions& Options() const = 0;

  // دورة الحياة
  virtual std::unique_ptr<Context> NewContext() = 0;
  virtual void CollectGarbage() = 0;         // full GC عند المحرك
  virtual size_t HeapSizeBytes() const = 0;  // MU accounting (بايت)
  virtual size_t HeapPeakBytes() const = 0;

  // الحدود والتنفيذ
  virtual void SetMemoryLimit(size_t bytes) = 0;
  virtual void SetTimeLimitMs(uint64_t ms) = 0;
  virtual void RequestInterrupt() = 0;  // thread-safe: إيقاف التنفيذ الجاري
  virtual bool InterruptPending() const = 0;

  // Shutdown releases engine-owned references; surviving Context/Value handles retain their
  // runtime.
  virtual void Shutdown() = 0;
};

}  // namespace ultra::js
