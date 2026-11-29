# THIRD-PARTY NOTICES — Ultra Framework

> آخر تحديث: 2026-11-27. يُولَّد جزء هذا الملف يدويًا ويُدقَّق بواسطة `uboot sbom` عند كل تغيير في
> `third_party/` أو وحدات الاعتماديات الخارجية. أي كود Ultra نفسه مشمول بترخيص المستودع
> (غير مرخّص بعد — انظر «حالة ترخيص Ultra» أدناه).

---

## 1. QuickJS 2024-01-13 — `third_party/quickjs/`

- **المصدر**: https://bellard.org/quickjs/quickjs-2024-01-13.tar.xz (Fabrice Bellard / Charlie Gordon)
- **الترخيص**: MIT (النص الكامل في `third_party/quickjs/LICENSE`)
- **الاستخدام في Ultra**: تُبنى ككود مصدر (`quickjs` static library) وتُربَط ساكنة داخل `js_ultra`.
  **لم تُعدَّل أي ملفات upstream.** التهيئة/الضبط يتم من كود Ultra فقط.
- **SBOM ref**: `pkg:generic/quickjs@2024-01-13` (ليس رسميًا على purl — موثّق كـ generic).

## 2. ICU 78.2 — من `my-web-renderer/icu/` (يُبنى في وحدة `icu_ultra`)

- **المصدر**: نسخة ICU المضمّنة داخل مستودع `my-web-renderer` (Chromium-158)، أرقام الإصدار 78.2.
- **الترخيص**: UNICODE LICENSE V3 (النص الكامل في `my-web-renderer/icu/LICENSE`) — يتطلب إبقاء
  إشعار حقوق النشر مرفقًا؛ هذا الملف يحققه تفصيليًا.
- **الاستخدام في Ultra**: `modules/icu_ultra` تُرجِم مصادر ICU (common + i18n) ساكنة داخل
  `libicu_ultra.a`؛ تُحمَّل بيانات `icudtl.dat` (10.8 MB) عبر ResourceManager مع توثيق أن
  الأرقام العربية تتطلب `ar@numbers=arab` صراحةً (B6 في `docs/blockers/blockers-2026-11-27.md`).
- **تحديثات Unicode المستقبلية**: تُحدَّث عبر تحديث نسخة المستودع الأب، لا بتعديل ملفات ICU.

## 3. my-web-renderer (Chromium 158 — كمرجع وكود بيانات ICU فقط)

- **المصدر**: https://github.com/dopa851397-jpg/my-web-renderer (فرع المستخدم)
- **الترخيص**: مختلط (Apache-2.0 للأغلبية + تراخيص Chromium متنوعة أخرى) — انظر
  `my-web-renderer/THIRD_PARTY_LICENSES.md`.
- **ما تستهلكه Ultra منه فعليًا اليوم**: مصادر **ICU** ومستودع **V8/Blink كمصدر للتدقيق فقط**
  (لا يُبنى، ولا يُربَط، ولا يُشحن — انظر B1/B2 في `docs/blockers/blockers-2026-11-27.md`). لا تُشحن أي أجزاء من
  Blink/V8/Skia في أي ثنائي Ultra اليوم.
- **icudtl.dat**: بيانات Unicode مشتقة — UNICODE LICENSE V3.

## 4. مكتبات النظام المُربَطة (تُقدَّم من نظام التشغيل، لا من Ultra)

| المكتبة | الترخيص | لماذا تُذكَر |
|---|---|---|
| libX11 / libxcb (و libX11-xcb) | MIT/X11 | UPAL (نافذة أصلية) |
| libvulkan.so.1 + lavapipe (lvp) | MIT (Vulkan/Mesa headers), MIT/X11 (Mesa) | gfxvulkan_ultra عند الاختيار |
| glibc / libstdc++ | LGPL-2.1 / GPL-3 مع استثناء الربط | وقت التشغيل |
| ICU runtime data (icudtl.dat) | UNICODE LICENSE V3 | مذكورة في §2 |

## 5. أدوات التطوير فقط (لا تُشحن ولا ترتبط بالمنتج)

- glslangValidator / spirv-val (Khronos SPIRV-Tools) — توليد SPIR-V (مرّة واحدة، committed في
  `gfxvulkan/shaders/*.spv` و `include/ultra/gfxvulkan/triangle_spv.hpp`).
- Python 3 — UBuild نفسه. لا ارتباط بالمنتج.

## حالة ترخيص Ultra نفسه

مستودع Ultra Framework لا يحمل ملف ترخيص بعد؛ جميع كود Ultra الأصلي (core, ucl, gfx, upal,
gfxvulkan, js, webrt, uboot) **لا يجوز توزيعه خارج المؤسسة قبل اختيار ترخيص**. هذا مقصود:
لا نخترع ترخيصًا بالنيابة. علامة SBOM: `NOASSERTION`.
