# apps/hello-html — أول تطبيق HTML حقيقي لـ Ultra (L2 gate)

> **الحالة الصادقة (2026-11-28):** الصفحة **مكتملة كمصدر** ومُتحقق منها نحويًا (HTML/CSS/JS/JSON سليمة).
> **لا تعمل داخل Ultra بعد** — تتطلب Blink مبنيًا وربط `blink_ultra` (بوابة L2 في `blink_ultra/VERIFICATION-GATES.md`).
> لا تُسجَّل كـ"تعمل" ولا تظهر في أي قائمة تطبيقات جاهزة. التشغيل الحالي: استعراض الملفات أي متصفح خارجي
> لأغراض مرجعية فقط (لا يُحتسب دليلًا بأي شكل).

## المحتويات
- `index.html` — صفحة عربية/إنجليزية (RTL) — عناوين وفقرات وألوان وFlexbox وCSS Grid وجدول بطاقات + نموذج + قائمة ديناميكية.
- `assets/style.css` — Flexbox (topbar) + Grid (cards) + متغيرات ثيم (نهاري/داكن) + تجاوب (@media) + حدود وظلال.
- `assets/logo.svg` + `assets/hero.svg` — صور SVG محلية (لا شبكة).
- `assets/data.json` — بيانات محلية تُحمّل عبر `fetch()` (اختبار مسار root local).
- `js/app.js` — تفاعل كامل: ثيم + عدّاد + قارئ resize + قائمة ملاحظات (createElement/appendChild/removeChild) + fetch محلي + rAF canvas + ساعة حية. **صفر مكتبات.**

## ماذا ستختبر عند اكتمال L2/L3
راجع `HELLO-HTML-ACCEPTANCE.md` — قائمة فحوص حيّة (ليست نتائج ثابتة).

## ما لن يُدَّعى أبدًا
- لا "تعمل داخل Ultra" قبل بناء Blink + ربط blink_ultra + نافذة UPAL مرئية + لقطة ReadbackRGB24.
- لا React/Vue حتى L6/L7.
