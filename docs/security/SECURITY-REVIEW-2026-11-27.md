# مراجعة أمنية — Ultra Framework (2026-11-27)

> نطاق هذه المراجعة: ما هو **منفّذ فعليًا** في هذا المستودع الآن. لا تُقيّم مكونات غير موجودة
> (Blink/V8/شبكة) — يُصرّح بوضعها صراحةً في القسم الأخير.

## 1. سطح الهجوم الموجود اليوم

| الأصل | كيف يُهاجَم | التخفيف المُنفَّذ (مع الدليل) |
|---|---|---|
| QuickJS (المحرك) | مخطوط خبيث يستهلك الذاكرة/الزمن | حد ذاكرة لكل Runtime (يُفرَض داخل مخصصنا بعد تدقيق quickjs.c — كان التحديث السابق يثق بالافتراضي) + حد زمني عبر interrupt + `while(true){}` يُوقَف في الاختبار `TestTimeLimitAndRecovery` |
| Native bindings (`__ultra_*`) | magic index خارج الحدود / استدعاء من خيط أجنبي / قيمة من context آخر | bounds-check على `magic`؛ affinity check؛ رفض `JsValueImpl` من context مختلف؛ التقاط `std::exception` → JS exception بدل crash |
| `__ultra_timer_*` (webrt) | فيض مؤقتات (DoS) أو إبقاء مراجع ذاكرة | حد `max_active_timers=1024` (قابل للتهيئة)؛ الرفض برمز -1 → RangeError في JS؛ الإلغاء lazy مع compaction |
| URL / atob / TextDecoder | مدخلات خبيثة (payload حر) | فحوص طول/charset صارمة في atob (padding صارم، رمي TypeError)؛ TextDecoder: رفض overlong/surrogates/>U+10FFFF → U+FFFD بدل قراءة خارج |
| UPAL (النافذة) | أبعاد خبيثة من النداء البرمجي | سقف 16384×16384؛ min ≥1؛ PresentRGB24 ترفض صورة أكبر من النافذة بدل قصّ صامت |
| ICU data (icudtl.dat) | بيانات ICU مزوّرة تُحمَّل في العملية | تُحمَّل عبر ResourceManager من مسار محدد (renderer root)؛ ICU تتحقق من ترويسة الصورة نفسها (`udata_setCommonData` تفشل بأمان) |
| Vulkan (lavapipe) | استغلال في التعريف البرمجي | lvp داخل عملية واحدة، بدون IPC؛ لا بيانات من شبكة تدخل المسار |
| UCL | تقارير كاذبة تُضلل القرارات | UCL يكشف ويسجّل فقط؛ لا يُخفي فشلًا؛ hello-ultra يطبع الرفض صراحةً عند تعذر |
| اختبارات UTF/Modules (js_tests) | اجتياز مسار للوحدات: `import '../escape'` | js_tests يرفض module path traversal خارج base_dir؛ bare specifiers؛ الملفات المفقودة — كلها اختبارات PASS |

## 2. معالجة الثغرات / الدروس المستفادة هذه الجولة

1. **حد الذاكرة لم يكن مفروضًا في المخصص البديل** — QuickJS يفرض `malloc_limit` داخل مخصصه
   الافتراضي فقط؛ مخصصنا (ledger) كان يتجاهله. أُضيف الفرض الصريح + تحديث `malloc_size/count`.
   الدليل: `TestMemory` PASS (كان يفشل قبل الإصلاح).
2. **خيارات المحرك كانت تُسقَط** بين Engine→Runtime (سبب تعليق `while(true){}` إلى الأبد). أُصلحت.
3. **overlay `Object.defineProperty` على argv أُنشأ قبل تعريف الأصليات** — صمت الفشل؛ أُزيل.
4. **طلب Uint8Array المباشر من C++ مستحيل بلا API typed-array في واجهة الـ binding** — الحل:
   تطبيقات نقية في JS (لا وصلات C++ غير مدققة).

## 3. ما **لا** يغطيه الأمان حاليًا (فجوات مُعلنة)

| الفجوة | الخطر | الخطة |
|---|---|---|
| لا يوجد fetch/XHR/network في أي مكان | لا خطر شبكي اليوم؛ أي إضافة مستقبلية تفرض إعادة مراجعة كاملة (سياسة CORS، شهادات، تنزيل آمن) | مؤجلة حتى وجود web engine؛ راجع B1/B2 |
| لا تشفير (لا TLS/crypto/subtle) | لا يُدعى لا هذا ولا ذاك | عند الوصول لمرحلة Web Runtime network APIs + مراجعة |
| لا عزل عمليات بين المحتوى والتطبيق | C++ object lifetime bugs تُسكت العملية كلها | App Runtime الحالي single-process؛ عزل العمليات قرار معماري T-later (خارج هذه الجولة) |
| لا sandboxing للذاكرة داخل QuickJS (لا guard pages مخصصة) | ثغرة استخدام بعد تحرير محتملة داخل المحرك | الحدود الزمنية/الذاكرة تخفف؛ تبقى مسؤولة من upstream QuickJS |
| لا توقيع/تحقق للحزم (`uboot pack`) | tarballs بدون توقيع — MITM على قناة التوزيع ممكنة | توقيع بالـ GPG/signify خطوة CI مستقبلية |
| SBOM مولّد لكن غير مُتحقق منه بـ tooling خارجي | مكونات قد تُنسى | فحص دوري بـ cyclonedx-cli عندما تتوفر البنية |

## 4. ردود على أسئلة المراجعة المعيارية

- **Memory-safety checks**: ledger + audit على الخروج (hello-ultra exit=2 عند تسريب — حقيقي
  ومُختبَر في ultra_app_demo إبان دورة التطوير حين التقط إطارًا متبقيًا على المكدس).
- **Input validation**: انظر الجدول (1).
- **Resource limits**: حد ذاكرة JS، حد زمني، حد مؤرقات، سقف أبعاد نافذة، سقف ذاكرة الحزمة
  الافتراضية (64 MB ResourceManager).
- **Process isolation / crash isolation**: غير منفّذ (موثّق أعلاه).
- **Secure IPC**: لا يوجد IPC أصلًا.
- **عرض قواعد التصاريح**: لا صلاحيات مبنية بعد؛ عند إضافة system APIs، نموذج التصريح يجب أن
  يُصمَّم قبل أي binding.

## 5. الترخيص والامتثال

انظر `THIRD-PARTY-NOTICES.md` + `sbom.cdx.json` (CycloneDX 1.6، 26 مكوّنًا). Ultra ≠ مرخّص بعد
(اختيار واعٍ غير مُخترع) — يجب حل ذلك قبل أي توزيع.
