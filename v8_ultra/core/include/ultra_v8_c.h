// Ultra V8 Engine — واجهة C (ABI ثابتة) بين Ultra (libstdc++) و V8 (libc++ هيرميتيكي).
// v8_ultra (جانب Ultra) لا يتضمن أي رأس V8؛ هذا هو الحد الوحيد للعبور.
// كل ما هنا extern "C"؛ لا أنواع C++ تعبر هذا الحد.
//
// دلالات التملك:
//   * ultra_v8_value* قيمة ذات refcount يبدأ من 1. retain يزيد، release ينقص ويحرّر عند الصفر.
//   * كل دالة تعيد ultra_v8_value* تسلّم ref جديدة للمستدعي.
//   * السلاسل char* المملوكة تُحرر بـ ultra_v8_string_free.
//   * ultra_v8_engine مرتبطة بخيط إنشائها (السياقات)؛ النداءات من خيط آخر تُرفض بأمان.
//   * ultra_v8_engine_last_error صالحة (مؤشر داخلي) حتى النداء التالي من نفس الخيط.
//
// الرؤية: كل رمز عام في الواجهة مُعلّم ULTRA_V8_EXPORT؛ باقي النواة يُبنى بـ -fvisibility=hidden.
#pragma once
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) || defined(__clang__)
#define ULTRA_V8_EXPORT __attribute__((visibility("default")))
#else
#define ULTRA_V8_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ultra_v8_engine ultra_v8_engine;
typedef struct ultra_v8_context ultra_v8_context;
typedef struct ultra_v8_value ultra_v8_value;

// ValueType ordinals — تطابق ultra::js::ValueType في جانب Ultra (خاصة بالترتيب!).
enum {
  ULTRA_V8_TYPE_UNDEFINED = 0,
  ULTRA_V8_TYPE_NULL = 1,
  ULTRA_V8_TYPE_BOOLEAN = 2,
  ULTRA_V8_TYPE_NUMBER = 3,
  ULTRA_V8_TYPE_STRING = 4,
  ULTRA_V8_TYPE_BIGINT = 5,
  ULTRA_V8_TYPE_OBJECT = 6,
  ULTRA_V8_TYPE_FUNCTION = 7,
  ULTRA_V8_TYPE_SYMBOL = 8,
  ULTRA_V8_TYPE_PROMISE = 9,
  ULTRA_V8_TYPE_ERROR = 10,
};

// PromiseState ordinals — تطابق ultra::js::PromiseState.
enum {
  ULTRA_V8_PROMISE_PENDING = 0,
  ULTRA_V8_PROMISE_FULFILLED = 1,
  ULTRA_V8_PROMISE_REJECTED = 2,
};

// رموز ok_out لدوال التقييم.
#define ULTRA_V8_EVAL_EXCEPTION 0
#define ULTRA_V8_EVAL_OK 1
#define ULTRA_V8_EVAL_INTERNAL -1

// ---------- المحرك ----------
ULTRA_V8_EXPORT ultra_v8_engine* ultra_v8_engine_create(const char* diagnostic_name,
                                                        size_t memory_limit_bytes,
                                                        uint64_t time_limit_ms);
ULTRA_V8_EXPORT void ultra_v8_engine_destroy(ultra_v8_engine* engine);   // shutdown + تحرير
ULTRA_V8_EXPORT void ultra_v8_engine_shutdown(ultra_v8_engine* engine);  // idempotent
ULTRA_V8_EXPORT const char* ultra_v8_engine_last_error(ultra_v8_engine* engine);
ULTRA_V8_EXPORT const char* ultra_v8_engine_version(void);              // مثال: "16.0.0"
ULTRA_V8_EXPORT size_t ultra_v8_engine_heap_size_bytes(ultra_v8_engine* engine);
ULTRA_V8_EXPORT size_t ultra_v8_engine_heap_peak_bytes(ultra_v8_engine* engine);
ULTRA_V8_EXPORT void ultra_v8_engine_collect_garbage(ultra_v8_engine* engine);
ULTRA_V8_EXPORT void ultra_v8_engine_set_memory_limit(ultra_v8_engine* engine, size_t bytes);
ULTRA_V8_EXPORT void ultra_v8_engine_set_time_limit_ms(ultra_v8_engine* engine, uint64_t ms);
ULTRA_V8_EXPORT void ultra_v8_engine_request_interrupt(ultra_v8_engine* engine);  // thread-safe
ULTRA_V8_EXPORT int ultra_v8_engine_interrupt_pending(ultra_v8_engine* engine);
ULTRA_V8_EXPORT uint64_t ultra_v8_engine_interrupt_count(ultra_v8_engine* engine);
ULTRA_V8_EXPORT uint64_t ultra_v8_engine_oom_near_limit_count(ultra_v8_engine* engine);

// ---------- السياق ----------
ULTRA_V8_EXPORT ultra_v8_context* ultra_v8_context_new(ultra_v8_engine* engine);  // NULL عند الفشل
// يحرّر سياقًا مفردًا (native slots + وحدات)؛ المحرك يبقى حيًا. idempotent.
ULTRA_V8_EXPORT void ultra_v8_context_dispose(ultra_v8_context* ctx);
// يعيد نتيجة ToString(القيمة الناتجة) كمخزن malloc'd (أو NULL)، ok_out ∈ {1,0,-1}،
// error_out مخزن malloc'd عند استثناء/خطأ داخلي (أو NULL).
ULTRA_V8_EXPORT char* ultra_v8_context_eval_script(ultra_v8_context* ctx, const char* source, size_t source_len,
                                                   int* ok_out, char** error_out);
// تقييم وحدة ES. base_dir: جذر المسارات المسموحة (رفض الإفلات عبر ../ والأسماء المجردة).
ULTRA_V8_EXPORT char* ultra_v8_context_eval_module(ultra_v8_context* ctx, const char* source, size_t source_len,
                                                   const char* module_name, const char* base_dir,
                                                   int* ok_out, char** error_out);
ULTRA_V8_EXPORT size_t ultra_v8_context_pump_microtasks(ultra_v8_context* ctx, size_t max_jobs);

// ---------- القيم ----------
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_undefined(ultra_v8_context* ctx);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_null(ultra_v8_context* ctx);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_boolean(ultra_v8_context* ctx, int v);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_number(ultra_v8_context* ctx, double v);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_string(ultra_v8_context* ctx, const char* s, size_t len);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_retain(ultra_v8_value* v);
ULTRA_V8_EXPORT void ultra_v8_value_release(ultra_v8_value* v);
ULTRA_V8_EXPORT int ultra_v8_value_type(const ultra_v8_value* v);              // ULTRA_V8_TYPE_*
ULTRA_V8_EXPORT int ultra_v8_value_as_boolean(const ultra_v8_value* v);        // 0/1
ULTRA_V8_EXPORT double ultra_v8_value_as_number(const ultra_v8_value* v);      // NaN عند الفشل
ULTRA_V8_EXPORT char* ultra_v8_value_as_string(const ultra_v8_value* v);       // malloc أو NULL
ULTRA_V8_EXPORT char* ultra_v8_value_typeof(const ultra_v8_value* v);          // malloc
ULTRA_V8_EXPORT char* ultra_v8_exception_to_string(ultra_v8_context* ctx, const ultra_v8_value* exception);  // malloc
// تنسخ قيمة (مرجع جديد مملوك) — للاحتفاظ بمؤشرات args داخل cb native بلا مشاكل أعمار.
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_value_clone(const ultra_v8_value* value);

ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_global_object(ultra_v8_context* ctx);
ULTRA_V8_EXPORT int ultra_v8_object_get(ultra_v8_context* ctx, const ultra_v8_value* obj,
                                        const char* key, size_t key_len,
                                        ultra_v8_value** out);                 // 1 ok / 0 exception / -1
ULTRA_V8_EXPORT int ultra_v8_object_set(ultra_v8_context* ctx, const ultra_v8_value* obj,
                                        const char* key, size_t key_len,
                                        const ultra_v8_value* value);          // 1 ok / 0 exception / -1
ULTRA_V8_EXPORT int ultra_v8_set_global(ultra_v8_context* ctx, const char* name, size_t name_len,
                                        const ultra_v8_value* value);
ULTRA_V8_EXPORT int ultra_v8_get_global_string(ultra_v8_context* ctx, const char* name, size_t name_len,
                                               char** out);                    // malloc'd utf8، NULL عند الفشل

// Promise: يعيد ULTRA_V8_PROMISE_* أو -1 إن لم تكن promise. إن out_value غير NULL
// يُملأ بمخزن القيمة المحلولة/المرفوضة (مملوك للمستدعي، يحرر بـ release).
ULTRA_V8_EXPORT int ultra_v8_value_promise_state(ultra_v8_context* ctx, const ultra_v8_value* promise,
                                                 ultra_v8_value** out_value);

// ---------- الاستدعاء ----------
// out: قيمة الإعادة (مملوكة للمستدعي). عند استثناء: out=NULL وerror_out مملوء.
ULTRA_V8_EXPORT int ultra_v8_context_call(ultra_v8_context* ctx, const ultra_v8_value* fn,
                                          const ultra_v8_value* receiver,
                                          const ultra_v8_value* const* args, size_t argc,
                                          ultra_v8_value** out, char** error_out);

// ---------- دوال native ----------
// cb: تستقبل userdata + مصفوفة مؤشرات قيم (صالحة فقط أثناء النداء — الناسخ ultra_v8_value_clone للاحتفاظ بها)
//     + argc. تعيد ref مملوكًا للمستدعي (المحرك) أو NULL = نتيجة undefined.
// userdata_release: تُستدعى مرة واحدة عند تحرير السياق (أو المحرك) — قد تكون NULL.
typedef ultra_v8_value* (*ultra_v8_native_fn)(void* userdata,
                                              const ultra_v8_value* const* args,
                                              size_t argc);
ULTRA_V8_EXPORT ultra_v8_value* ultra_v8_context_define_native_function(
    ultra_v8_context* ctx, const char* name, size_t name_len,
    ultra_v8_native_fn cb, int arity,
    void* userdata, void (*userdata_release)(void* userdata));
// تلتقط رسالة خطأ ليرميها V8 كاستثناء JS بعد عودة cb native مباشرة (اختياري).
ULTRA_V8_EXPORT void ultra_v8_context_set_native_throw(ultra_v8_context* ctx, const char* message,
                                                       size_t message_len);

ULTRA_V8_EXPORT void ultra_v8_string_free(char* s);

#ifdef __cplusplus
}  // extern "C"
#endif
