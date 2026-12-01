// ultra::webrt — Web Runtime APIs حقيقية على محرك Ultra JS (QuickJS الآن).
// النطاق المعلَن بصراحة (لا تكبير ولا تصغير):
//   * console + gc()          — من js/bindings (موجود مسبقًا)
//   * atob / btoa             — base64 حقيقي (فحص Latin1، padding صارم، ASCII whitespace strip)
//   * TextEncoder/TextDecoder — UTF-8 حقيقي (مع U+FFFD للاستبدالات، رفض overlong/surrogates)
//   * URL                     — مجموعة فرعية: URLs مطلقة فقط؛ لا تحليل نسبي بقاعدة، لا
//   IDNA/punycode،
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

enum class CorsPolicy { kEnforce, kOff };  // kOff retained as a rejected legacy option

struct WebRuntimeOptions {
  bool install_base64 = true;
  bool install_textcodec = true;
  bool install_url = true;
  bool install_timers = true;
  uint32_t max_active_timers = 1024;  // حارس ضد استهلاك غير محدود — رفض صريح عند التجاوز
  std::string app_origin = "null";
  bool allow_opaque_origin =
      false;  // explicit legacy interoperability, not an app isolation boundary
  CorsPolicy cors_policy = CorsPolicy::kEnforce;  // Install rejects kOff
  std::string storage_path;  // relative to storage_root, never an ambient absolute path
  std::string storage_root;
  // Copied as a shared revocable handle at Install; null installs a DENY-ALL policy.
  // Host policy object need not outlive WebRuntime. Permission grants are never JS APIs.
  const ultra::PermissionPolicy* permissions = nullptr;
  uint32_t network_workers = 2;
  uint32_t max_pending_fetches = 32;
};

// يثبّت الـ API فوق globalThis ويُرجع كائنًا يبقي المؤقتات حية. الملكية: Context* لا تُملك —
// Install/uninstall run on the Context owner thread. Prefer WebRuntime destruction before
// Context/loop. Uninstall stops and joins workers, clears JS Values/hooks; late posts use a weak
// loop endpoint.
class WebRuntime {
 public:
  ~WebRuntime();
  WebRuntime(const WebRuntime&) = delete;
  WebRuntime& operator=(const WebRuntime&) = delete;

  static std::unique_ptr<WebRuntime> Install(ultra::js::Context* ctx, ultra::EventLoop& loop,
                                             const WebRuntimeOptions& options = {});

 public:
  struct Impl;  // معرّفة في webrt.cpp — التفاصيل مخفية عن مستهلكي الواجهة
 private:
  std::shared_ptr<Impl> impl_;  // shared مع لامبدات المؤقتات المعلّقة (لا use-after-free)
  explicit WebRuntime(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}
};

}  // namespace ultra::webrt
