// ultra::webrt — Web Runtime APIs حقيقية على محرك Ultra JS (QuickJS الآن).
// النطاق المعلَن بصراحة (لا تكبير ولا تصغير):
//   * console + gc()          — من js/bindings (موجود مسبقًا)
//   * atob / btoa             — base64 حقيقي (فحص Latin1، padding صارم، ASCII whitespace strip)
//   * TextEncoder/TextDecoder — UTF-8 حقيقي (مع U+FFFD للاستبدالات، رفض overlong/surrogates)
//   * URL                     — مجموعة فرعية: URLs مطلقة فقط؛ لا تحليل نسبي بقاعدة، لا IDNA/punycode،
//                               لا تطبيع percent-encoding. غير ذلك → TypeError صريح.
//   * setTimeout/clearTimeout/setInterval/clearInterval — مؤقتات عبر Ultra EventLoop نفسه
//     (ليست setInterval وهمية داخل JS؛ تُدار بواسطة C++ على الحلقة). حد 1024 مؤقتًا نشطًا.
// المنفَّذ: atob/btoa، TextEncoder/TextDecoder، URL (مجموعة فرعية)، المؤقتات، fetch (شبكة حقيقية)،
//   WebSocket، localStorage (persistent أو جلسة)، CORS + Preflight + Cookies عند الحدود C++.
// غير المنفَّذ عمدًا: XHR، Workers، IndexedDB، crypto — انظر docs/blockers.md.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "ultra/event_loop.hpp"
#include "ultra/permissions.hpp"
#include "ultra/js/engine.hpp"

namespace ultra::webrt {

enum class CorsPolicy { kEnforce, kOff };

struct WebRuntimeOptions {
  bool install_base64 = true;
  bool install_textcodec = true;
  bool install_url = true;
  bool install_timers = true;
  uint32_t max_active_timers = 1024;   // حارس ضد استهلاك غير محدود — رفض صريح عند التجاوز
  // أصل التطبيق — التطبيقات الأصلية أصلها "null" (opaque origin) كما في متصفحات للملفات المحلية.
  // يُرسل كترويسة Origin في كل طلب؛ يُطابق ضد Access-Control-Allow-Origin في الاستجابة/الـ preflight.
  std::string app_origin = "null";
  // CORS مفعّل بالافتراضي (kEnforce). الإلغاء kOff قرار صريح من التطبيق — لا يحدث ضمنيًا.
  CorsPolicy cors_policy = CorsPolicy::kEnforce;
  // مسار ملف localStorage (JSON). فارغ ⇒ تخزين جلسة فقط في الذاكرة (لا يُكتب شيء على القرص).
  std::string storage_path;
  // سياسة الصلاحيات (اختياري، لا تُملك — يجب أن تعيش أطول من WebRuntime).
  // nullptr ⇒ بدون إنفاذ (واجهات تُثبَّت بلا سياسة). عند الإرفاق:
  // fetch/WebSocket يتطلبان Permission::kNetwork؛ الكوكيز Permission::kCookies؛ localStorage kLocalStorage.
  const ultra::PermissionPolicy* permissions = nullptr;
};

// يثبّت الـ API فوق globalThis ويُرجع كائنًا يبقي المؤقتات حية. الملكية: Context* لا تُملك —
// يجب أن يعيش Context أطول من WebRuntime ومن مؤقتاتها المعلّقة (افرض Quit للحلقة أولًا).
class WebRuntime {
 public:
  ~WebRuntime();
  WebRuntime(const WebRuntime&) = delete;
  WebRuntime& operator=(const WebRuntime&) = delete;

  static std::unique_ptr<WebRuntime> Install(ultra::js::Context* ctx, ultra::EventLoop& loop,
                                             const WebRuntimeOptions& options = {});

 public:
  struct Impl;                    // معرّفة في webrt.cpp — التفاصيل مخفية عن مستهلكي الواجهة
 private:
  std::shared_ptr<Impl> impl_;   // shared مع لامبدات المؤقتات المعلّقة (لا use-after-free)
  explicit WebRuntime(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
};

}  // namespace ultra::webrt
