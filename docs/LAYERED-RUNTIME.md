# Ultra — الطبقات العشر (Layered Runtime) — الحالة الحقيقية 2026-11-28

القاعدة: **لا module = لا وجود للطبقة؛ لا ادعاء بدون اختبار.** كل طبقة تُذكر بوضعها
المقاس: `TESTED` = بناء+تشغيل+فحوص خضراء؛ `RUNS` = تشغيل مؤكد بلا فحوص شاملة؛
`IMPLEMENTED` = كود مكتمل لكن غير مُختبَر كاملًا على كل الحدود؛ `BLOCKED` = لا عتاد/أدوات؛
`NOT IMPLEMENTED` = غير موجودة (تُذكر صراحة).

| # | الطبقة | Module | الحالة | الدليل |
|---|---|---|---|---|
| 1 | **Ultra Core** — ApplicationContext، EventLoop (+ SetMicrotaskHook)، MemoryLedger، log، version، embedded resources، **PermissionPolicy** | `ultra_core` | **TESTED** | core_tests: كل الفحوص خضراء (شامل PermissionPolicy — deny by default)؛ تصريف الـ microtasks أُضيف خارج القفل (لا deadlock) مع سجل كامل في التقرير |
| 2 | **Ultra Application Runtime** — دورة حياة التطبيق، الخيارات، أمثلة التطبيقات | `ultra_core` + `apps/*` | **IMPLEMENTED/RUNS** (لا module مستقل — قرار معماري: الفريق لا يملك حدود Han لا سينفذها فوق core بلا داعٍ) | hello-ultra / ultra-app-demo يعملان ويخرجان تقارير JSON |
| 3 | **HTML/DOM/CSS/Layout Engine** | — | **NOT IMPLEMENTED — ولا نية تلفيق** (مصدر Blink renderer @ 44de5024 مجلوب للفحص — انظر `docs/BLINK-V8-PREP.md`) | المسار الحقيقي: Blink عبر مرحلة التحضير المعزولة؛ لن يُبنى بديل DOM/CSS |
| 4 | **JavaScript Engine Interface** — واجهة تجريد (Engine/Context/Value) مع خلفية QuickJS وخلفية V8 | `js_ultra` + `quickjs` + `v8_ultra` | **TESTED** (QuickJS و**V8**) | js_tests خضراء على المحركين (UBuild 9/9 PASS؛ V8 عبر `v8_js_tests`) + webrt_tests (**95 فحصًا**) تضرب QuickJS فعليًا؛ V8 16.0.0 بُني ورُبط واختُبر على هذا المضيف 2026-11-28 (تفاصيل وقياسات: `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`) |
| 5 | **Graphics Runtime** — CPU framebuffer + Vulkan backend + UCL (اختيار الـ backend) | `gfx_ultra` + `gfxvulkan_ultra` + `ucl` | gfx: **TESTED**؛ Vulkan: **TESTED على lavapipe** (instance→device→queue→fence→frame) | gfx_tests، gfxvulkan_tests (15 فحصًا) |
| 6 | **Networking Runtime** — DNS + HTTP/HTTPS + TLS (system OpenSSL، SSL_VERIFY_PEER) + WebSocket + عميل blocking على خيوط؛ مربوط بـ **Fetch API** الحقيقي + **CORS (preflight+استجابة) + Cookies عند حدود C++** | `net_ultra` + `webrt_ultra` | **TESTED** | net_tests 58/0/0؛ webrt_tests **95/0** (+CORS/preflight/credentials/Secure cookies/Max-Age=0/إخفاء Set-Cookie عن JS) — تفاصيل: `docs/WEBRT-CORS-COOKIES-LOCALSTORAGE-2026-11-28.md` |
| 7 | **Native Platform Abstraction** — X11 **و** Wayland (shm buffers، xdg-shell، xkbcommon) | `upal_ultra` | **TESTED على Linux فقط** — X11 20/0، Wayland 16/0 | upal_tests؛ بقية المنصات: **BLOCKED** (لا Windows/macOS/Android/iOS هنا) |
| 8 | **Application Resource System** — ResourceManager (budgets+ledger) + **الموارد المضمّنة** (blob مولَّد، registration عبر بانيّ ساكن — لا weak symbols) | `ultra_core` (embedded_resources) + `tools/ultrapack` | **TESTED end-to-end** | hello-ultra يعمل ببيئة `env -i` بلا renderer خارجي: `ICU data from embedded blob (10824576 bytes)` → RESULT: PASS |
| 9 | **Security & Permissions** — PermissionPolicy deny-by-default + فرض عند حدود الشبكة/CORS/Cookies/localStorage في webrt؛ بقية المفاتيح معلنة (indexeddb/fs-write/downloads/background/window-creation/external-url/system-apis) بلا خدمات تستهلكها؛ لا حوارات UI بعد | `ultra_core` (permissions.*) + فرض في `webrt_ultra` | **TESTED** (fetch→TypeError، WS→error+close(1006)، cookies بلا kCookies→لا تخزين، localStorage بلا kLocalStorage→SecurityError، CORS→TypeError) — **غير مفروضة حيث لا خدمة** | core_tests (PermissionPolicy) + webrt_tests deny-policy/CORS/cookies/LS |
| 10 | **Native Packaging System** — A:Single Executable، B:Native Bundle (Linux portable+.deb)، C:Adaptive Package + Dependency Analyzer (قرار محافِظ: المجموعة الفائضة، droppable=∅ دائمًا دون إثبات)، D:Library Mode (libultra_runtime.so + demo خارجي) | `tools/ultrapack/ultrapack.py` | **TESTED على Linux** (A/B/C/D كلها) — Windows/macOS/Android/iOS: **BLOCKED** | `docs/packaging/2026-11-27/` (أدلة كاملة: sizes، measurements، reports) |

## فواصل التبديل (Swappability seams) — لا الـ Blink/V8 استثناء
1. **JS**: `ultra::js::Engine`/`Context` — QuickJS اليوم؛ V8 نفس الواجهة غدًا (نفس js_tests تُعاد عليها).
2. **النظام**: `upal` يجرد الأشغال: X11 ↔ Wayland داخل نفس الـ API؛ Windows/macOS لاحقًا بنفس الواجهة.
3. **الرسوميات**: `ucl` يكتشف ويختار (dawn-vulkan على هذا المضيف)؛ `gfx` (CPU) مستقل عن `gfxvulkan`.
4. **الشبكة**: `net.hpp` عقد واحد (ExecuteRequest/WebSocket) — webrt لا تعرف OpenSSL ولا المقابس.
5. **الموارد**: embedded-resources عقد registration — مولد الحزم يصل إلى core دون تعديله (لا weak symbols).
6. **Microtasks**: `EventLoop::SetMicrotaskHook` — الـ loop لا يعرف QuickJS؛ webrt يسجل التصريف.

## الفجوات الصريحة (لا تجملها)
- **لا DOM/CSS/Layout** — أي حديث عن "تطبيق Ultra ويب كامل" اليوم غير صادق حتى يُنجز Blink المسار.
- **Ultra Application Runtime ليست module مستقلًا** — frameworkublueprint يفسح المجال لاحقًا.
- **Security & Permissions**: الفرض محصور بحدود الشبكة؛ لا طبقة موافقة مستخدم (UI prompt) بعد.
- **لا آلية تحديث/توقيع للتوزيع** (update/distribution integrity) — غير منفذة بعد؛ لأنها تتطلب
  أولًا Native Bundle مستقر لكل المنصات (Linux فقط جاهزة ولم تُوقَّع رقميًا).
- **لا SUPPORTED لغير Linux** — ولا لواجهات Wayland تفاعلية (الاختبار headless).
- React/Vue — **لا يُدَّعى تشغيلهما** قبل اختبار Blink حقيقي يمر (docs/BLINK-V8-PREP.md).
