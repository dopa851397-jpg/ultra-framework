# دعم محركات الويب في Ultra — الوضع المعماري (محدّثة 2026-11-28)

> **الحكم المختصر**: لا يوجد دعم web engine مكتمل. لا Blink، لا Gecko، لا WebKit، لا CEF، لا WebView.
> Ultra يشغّل اليوم **QuickJS** (ECMAScript فقط — ليس متصفحًا، ليس DOM).
> **تحديث 2026-11-28 (نهاية اليوم)**: V8 16.0.0 **مبني ومربوط ومُختبر** على مضيف التطوير —
> `v8_js_tests` PASS (نفس مجموعة js_tests على V8 الحقيقي) وUBuild الكاملة 9/9 PASS (انظر `../REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` للأرقام والقياسات).
> دمجه خلف `ultra::js::Engine` يعمل عبر `v8_ultra` + ABI C في `v8_ultra/core/` — QuickJS ما زال المحرك الافتراضي.
> الحالة الدقيقة تُقرأ من التقرير والبيان (`../ENGINE-MANIFEST.md`) — لا من هذا الملف وحده. أي ادعاء آخر كذب.

## ما هو قائم فعليًا (Phase 1)

- واجهة `ultra::js::Engine` engine-agnostic (`js/include/ultra/js/engine.hpp`) تنفذها
  **QuickJS 2024-01-13** (مُترجمة من upstream، صفر تعديلات): EvalScript، EvalModule مع
  حماية traversal، Promise state/result، memory limit (مفروضة)، time limit (interrupt)،
  GC API، thread affinity، native bindings آمنة (bounds/context checks)، MemoryLedger.
- واجهات Web Runtime APIs (Phase 5) — انظر `docs/integration/web-runtime-apis.md`.
- اختبارات توافق: `js/tests/js_tests.cpp` (10 مجموعات) + `webrt/tests/webrt_tests.cpp` (34 فحصًا).

## لماذا Blink/V8/Skia لا تُبنى هنا (B1/B2/B3 — تفاصيل كاملة في `docs/blockers/blockers-2026-11-27.md`)

1. لا توجد GN/Ninja/BUILD.gn في my-web-renderer (إزالة متعمدة، `BUILD_SYSTEM_REMOVAL.md`).
2. V8 يتطلب codegen إلزاميًا (Torque/builtins/mksnapshot) + 1,716 ملفًا ينتظر ترويسات مولّدة.
3. الموارد: ~1.4 GB RAM متاحة، نواتان — لا كفاية تجميعيًا V8/Skia/ANGLE.
4. لا يوجد sysroots لـ glibc 2.31/Windows/macOS — لا MSV gate حقيقي هنا.

## المطلوب لفك أي من ذلك (بالترتيب)

1. Runner ≥ 16 CPU / 32 GB + استعادة أو كتابة بديل codegen كامل لـ V8 (قرار معماري بمقياس أشهر).
2. بناء Blink بنفس السلسلة.
3. Skia (CPU backend أولًا ثم Dawn/ANGLE) + GL/Vulkan surface عبر UPAL.
4. WebIDL bindings + mojo + cc/viz — أسابيع-شهور هندسية.
5. tests: web-smoke-test (Phase 8) يصبح ممكنًا **فقط** هنا.

## بدائل **ممنوعة** صراحةً وفق قواعد الجولة

- WebView على أي منصة. نسخ Blink جزئيًا وتسميته «Blink». QuickJS وتقديمه على أنه «V8-ready".
  أي ادعاء "مدمج مع الويب" قبل build+link+run فعلي.

## ما تفعله الواجهة اليوم لأنها الحد الفاصل بين "JS engine" و"web engine"

`ultra::js::Engine` لا يعرف شيئًا عن DOM/CSS/network. ترقية مستقبلية إلى Blink تتطلب تطبيق
هذه الواجهة من طرف محرك قادر أو **واجهة جديدة** (`ultra::web::WebEngine`) داخل طبقة عليا —
القرار المعماري مؤجل بحق حتى رفع B1، وليس مستعجلًا.
