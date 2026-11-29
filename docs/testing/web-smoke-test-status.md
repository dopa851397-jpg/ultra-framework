# web-smoke-test — الحالة (2026-11-27): BLOCKED (لا تُشغَّل، ولا تُدَّعى)

## التعريف المقصود

"صفحة تُرسَم وتتفاعل": تشغيل `web-smoke-test` يفتح نافذة Ultra، يبحر إلى صفحة HTML حقيقية
(محلية)، يعرض DOM+CSS عبر محرك حقيقي، ينقر عنصرًا/يشغّل JS، ويتحقق بصريًا/منطقيًا من النتيجة.

## الوضع فعليًا

| المتطلب | الحالة |
|---|---|
| Web engine (Blink أو بديل) | **غير موجود** — B1/B2 (انظر `docs/architecture/web-engine-integration.md`) |
| Skia أو معادل | **غير موجود** — B3 |
| web-smoke-test binary | **غير موجود** — لن يُكتب كود يتظاهر باختبار صفحة |
| اختبارات UI بديلة (native) | **موجودة وتعمل**: upal_tests (X11 حقيقي + حقن أحداث)، ultra_app_demo (نافذة + رسم + إغلاق)، vulkan_demo (swapchain على lavapipe) |

## ما هو مُثبَت بدلًا من ذلك (صادق، قابل لإعادة التشغيل)

1. `python3 tools/uboot/uboot.py test` → **9/9 suites PASS** (core, gfx, gfxvulkan, js [QuickJS], net, ucl, upal, **v8_js_tests [V8 حقيقي]**, webrt) — محدّثة 2026-11-28 ~17:05.
2. `xvfb-run -a ./build/vulkan_demo/vulkan_demo` → 90 إطارًا على نافذة X11؛
   لقطة الشاشة المؤرشفة: `docs/assets/vk-triangle-xvfb.png`.
3. `./build/ultra_app_demo/ultra_app_demo` → 45 إطارًا ثم إغلاق نظيف + تدقيق ذاكرة صفر تسريب.
4. `js_tests`/`webrt_tests` — ECMAScript محض يعمل؛ أي صفحة مستقبلية تعتمد على هذا الأساس.

## متى يمكن رفع هذا الحظر

البند (أ) **فُكّ في 2026-11-28 وأُعيد تأكيده 2026-11-29**: V8 أُعيد تثبيته على 16.0.137 (بين Blink) — مبني ومربوط و`v8_js_tests` خضراء (UBuild 9/9 · l1_audit 24/24) — لكن الحظر يبقى لأن Blink غير مبني و(ج) غير محسوم.
فقط بعد: ~~(أ) فك B1~~ ✅ · (ب) فك B2 (Blink يُبنى) — **BLOCKED** · (ج) قرار Skia/Dawn/ANGLE ·
(د) كتابة web-smoke-test على (أ+ب+ج) · (هـ) توثيق PASS أدناه مع مخرجات حقيقية.
**لا "PASS" هنا اليوم؛ أي "PASS" قبل (ب+ج+د+هـ) سيكون اختلاقًا.**
