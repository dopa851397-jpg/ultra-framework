# blink_ultra — طبقة دمج Blink مع Ultra (PREPARED — لا كود تنفيذي بعد)

> **الحالة الصادقة (2026-11-28):** هذه الوحدة **معمارية موثقة + عقود تصميمية + خطة بناء قابلة للتكرار**.
> لا يوجد هنا أي كود يحاكي Blink، ولا DOM/CSS/Layout مبني من الصفر، ولا ادعاء "Blink مدمج".
> **السبب:** مضيف التطوير الحالي (2 CPU / 1,982 MB RAM / ~7 GB قرص حر) لا يبني Chromium —
> أي ادعاء بناء Blink هنا سيكون اختلاقًا. المسار المعتمد هو CI/Remote (انظر `../.github/workflows/ultra-engine.yml`
> ووظيفة `build-blink` ذات الـ self-hosted runner `engine-linux-x64`).
>
> **ما اكتمل فعليًا:** L1 (V8 حقيقي مبني+مربوط+مختبَر). **ما لم يُنجز:** L2 فما بعد.

## ماذا سيكون في هذه الوحدة عند الدمج الحقيقي؟

| الملف/المجلد (مستهدف) | المحتوى | الحالة |
|---|---|---|
| `include/ultra/blink/adapter.hpp` | عقد الواجهة الضيقة بين Ultra وBlink (LoadURL/Evaluate/Input/ObserveFrames/Close) | تصميم موثق في ARCHITECTURE.md — لا تنفيذ |
| `src/blink_adapter.cc` (Blink-side, libc++) | تنفيذ العقد فوق Blink/content primitives | غير مبني |
| `src/blink_ultra_bridge.cpp` (Ultra-side) | تنفيذ `ultra::blink::IRuntime` فوق العقد | غير مبني |
| `blink_ultra/` module في UBuild | مكتبة ساكنة اختيارية (`requires` = مخرجات Blink الحقيقية) | غير مفعّل |
| `../apps/hello-html/` | أول صفحة HTML/CSS/JS حقيقية (L2 gate) | المصدر مكتوب ومُتحقق منه نحويًا — لا يعمل داخل Ultra بعد |

## القواعد الحاكمة (من الطلب الأصلي، ملزمة)

1. Ultra **لا يعرف** تفاصيل Blink الداخلية (لا `blink::` في رؤوس Ultra العامة).
2. Blink **لا يعرف** منطق التطبيق الخاص بـ Ultra؛ التكامل عبر عقد ضيق ثنائي الاتجاه.
3. **لا Chrome Browser Process** — إلا بدليل موثق لضرورة مكون محدد (مع أثره المعماري مكتوبًا صراحةً). الافتراض: `content::ContentBrowserClient` مخصّص بحد أدنى، لا `chrome/`.
4. **لا CEF / WebView / Electron.**
5. Blink وV8 بإصدار Chromium نفسه (V8 `3cf8db6c` = 16.0.137 — أُعيد بناءه لهذا السبب تحديدًا).
6. بناء التطبيقات **لا يحتاج** GN/Ninja/depot_tools/checkouts — كلها محصورة في Engine Build Pipeline.

## المسار إلى أول صفحة تعمل (L2)

1. مضيف/CI بموارد موثقة → `.github/workflows/ultra-engine.yml` وظيفة `build-blink` (يدوية، `build_blink=true`).
2. ناتج البناء: مكتبات Blink الساكنة + `args.gn` + السجلات + `sha256` manifest.
3. تنفيذ `blink_ultra` فوقها هنا + عقد Ultra ↔ Blink.
4. `apps/hello-html` داخل نافذة UPAL حقيقية (Xvfb/X11) → لقطة + تلاعب DOM مُختبَر (سطر `[PASS] hello-html L2` في سجل التشغيل).
5. تحديث `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` بالأدلة الفعلية فقط.

انظر `ARCHITECTURE.md` و`COMPONENT-MAP.md` و`INTEGRATION-UPAL-ULTRAGFX.md` و`VERIFICATION-GATES.md`.
