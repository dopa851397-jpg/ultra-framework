# T0 — تدقيق `my-web-renderer`: ما الذي يمكن إعادة استخدامه *فعليًا*

**التاريخ:** 2026-11-27 · **الفرع:** `main` · **HEAD:** `28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48` (2026-11-27T12:19:37Z)

## 1. حجم المستودع وقياس البيئة

| القياس | القيمة (مقيسة 2026-11-27) |
|---|---|
| الملفات المتتبعة في git | **71,762** (`git ls-files`) |
| حجم شجرة العمل (بدون `.git`) | **1.1 GB** |
| `.git` وحده | 215 MB (shallow clone) |
| ملفات تتضمن `#include` ناقصة (مُولّدة آليًا أساسًا) | **1,716** (`MISSING_INCLUDES.txt`) — تُذكر في المصادر الأصلية كـ 3,612 استدعاء ترويسة ناقصة |
| مراجع بناء GN/Ninja | **صفر** (أُزيلت منظومة البناء بالكامل — `BUILD_SYSTEM_REMOVAL.md`) |
| بيئة البناء المتاحة | Linux x86_64 (Debian)، 2×CPU، **~2 GB RAM** (1367 MB متاح)، 19 GB قرص، g++ 14.2.0، **بلا cmake/gn/ninja** |

## 2. المنهج

التدقيق ليس قراءة أسماء مجلدات. قاعدة T0 المعتمدة: **لا يُصنَّف مكوّن «قابل للاستخدام» إلا إذا (أ) وصلت شيفرته المصدرية مع الترويسات، (ب) أُثبتت ترجمتها فعليًا، أو (ج) وُثّقت العوائق بدقة.** كل صف في جدول القرار يحمل دليلًا: إما ناتج بناء/اختبار حقيقي في `ultra-framework/`، أو سببًا محددًا للاستحالة في هذه البيئة.

## 3. خريطة المكونات (المقيسة)

| المكوّن | المسار | الحجم | الحالة في المستودع | الحُكم |
|---|---|---|---|---|
| ICU 78.2 | `icu/` | 144 MB (البيانات `icudtl.dat` = **10.8 MB**، magic `90 00 da 27…` + `"CmnD"`) | مصدر كامل + بيانات كاملة، بلا أي ملف بناء | ✅ **أُعيد استخدامه فعليًا** (القسم 4) |
| V8 15.8.62.31 | `v8/` | 79 MB | مصدر كامل (`include/v8-version.h`: MAJOR=15 MINOR=8)، بدون ملفات بناء مثبتة عمليًا، وTorque/builtins يتطلب codegen | ❌ محظور هنا — انظر `docs/blockers/blockers-2026-11-27.md` |
| Blink | `blink/` | 118 MB | مصدر كامل تقريبًا؛ `#include` فارغة/ناقصة كثيرة لملفات مُولّدة | ❌ محظور هنا — انظر `docs/blockers/blockers-2026-11-27.md` |
| Skia | `skia/` (+ `third_party/skia` فارغ) | 60 MB | مصدر كامل (+ Graphite/Dawn backend أُضيف) | ⚠️ مصادر موجودة؛ البناء مستحيل هنا (GN/codegen، >2k ملف، ~1 GB اعتياطي link) |
| ANGLE | `angle/` (+ `third_party/angle` فارغ) | 47 MB | مصدر كامل | ⚠️ نفس القيد: يتطلب GN/codegen + driver headers |
| Dawn | `third_party/dawn/` | 26 MB | مصدر كامل (~2,464 ملف: Dawn native + Tint) | ⚠️ نفس القيد؛ Alloy-side أمل واقعي لمستقبل، ليس هنا |
| SwiftShader | `third_party/swiftshader/` | — | موجود (انظر `COMPONENT_INVENTORY.md`) | ⚠️ نفس القيد (GN) |
| content / cc / viz / gpu | `content/` 30M، `cc/` 8.1M، `viz/` 5.1M، `gpu/` 13M | ~56 MB | مصدر | ❌ يتطلب V8+Blink+Skia أولًا |
| base / net / media / gin / mojo / ipc | `base/` 19M، `net/` 46M، `media/` 21M، `gin/`، `mojo/` 4.3M، `ipc/` | ~95 MB | مصدر | ❌ نفس السلسلة (و`net/` يحتاج BoringSSL/QUIC codegen) |
| HarfBuzz / FreeType / SPIRV-Tools / SPIRV-Cross / BoringSSL / FFmpeg | `harfbuzz/` 8.4M، `third_party/*` | — | مصادر | ⚠️ نظريًا قابلة للبناء بجهود كبيرة، خارج نطاق هذه الجلسة |
| وثائق المستودع نفسه | `*.md`, `*.txt` | ~3.5 MB | تدقيق سابق كامل (COMPONENT_INVENTORY، BUILD_SYSTEM_REMOVAL، MISSING_INCLUDES…) | مرجع إلزامي — محفوظة |

## 4. ما أُثبت فعليًا في هذه الجلسة (أدلة قابلة لإعادة التنفيذ)

كل ما يلي مبنيّ بـ **UBuild** (`tools/uboot/uboot.py`) من شيفرة `my-web-renderer` أو فوقها — لا GN، لا Ninja، لا CMake:

1. **ICU 78.2 كاملًا** — 202 ملف `common/` + 254 ملف `i18n/` + `stubdata.cpp` تُبنى كلها (457 ملفًا) بـ defines صريحة (`U_COMMON_IMPLEMENTATION=1`, `U_I18N_IMPLEMENTATION=1`, `U_STATIC_IMPLEMENTATION=1`, `U_USING_ICU_NAMESPACE=0`). الناتج `libicu_ultra.a`. **أُثبت تشغيليًا**: تطبيق `hello-ultra` يحمّل `icudtl.dat` الحقيقي (10,824,576 بايت) **عبر Ultra ResourceManager ثم `udata_setCommonData(buffer)`** (صفر نسخ) ويطبع النتيجة:
   - `ICU 78.2.0 | common data: loaded | ar(1234.5) => '١٬٢٣٤٫٥' => OK`
   - ملاحظة CLDR مدققة: اللقب المجرّد `"ar"` يعيد `'1,234.5'` (latin) في هذه البيانات، و`"ar@numbers=arab"` يعيد `'١٬٢٣٤٫٥'`. البيانات **مفلترة** (618 لغة متاحة فقط؛ `uloc_countAvailable()=618`).
2. **UCL داخل Ultra Native Core** — يُبنى ويُجتاز الاختبار داخل `core_tests` ويُختار فيه الـ backend حيًا (`os=linux … vulkan=yes … webgpu=yes → dawn-vulkan`) ويُكتب `ultra-ucl-report.json`. (شرط بوابة T1 — انظر `docs/integration/native-core-ucl-integration.md`.)
3. **QuickJS 2024-01-13** (مرفقة في `third_party/quickjs` وليست من `my-web-renderer`) — محرك JS فعلي يُبنى ويُجتاز `js_tests` (حساب، lambdas، exceptions، JSON) مع **JS heap محاسب على Ultra MemoryLedger**، بتوافق كامل مع `UCL`/`core`.
4. **UltraGFX** — إطار برمجي حقيقي (framebuffer + alpha blending + 5×7 font + PPM) ينتج `out/ultra-frame.ppm` (640×360، 691,215 بايت) — أُثبت بصريًا.

## 5. ما الذي كان سيكون غير صادق لو أُعلن «مُنجزًا»

- ❌ **«جرى بناء Blink/V8»** — لم يحدث ولا يمكن في هذه البيئة: إزالة منظومة البناء كانت متعمدة في المصدر، الترويسات المُولّدة مفقودة (1,716 ملف)، الذاكرة ~1.4 GB المتاحة لا تكفي لـ V8 codegen (Torque/mksnapshot/builtins)، ولا يوجد GN/Ninja ولا sysroot.
- ❌ **«Skia/Dawn مُدمجة»** — المصادر موجودة لكن لم تُبنَ؛ UCL يختار `dawn-vulkan` بناءً على probing وليس لأن Dawn مبني أو مربوط.
- ❌ **«MSV مدعوم»** — كل قيم MSV تبقى **PROPOSED / NOT TESTED**؛ اجتاز الجهاز llvmpipe فقط.
- ❌ **"ar" عربي السياق مضلع بشكل عام** — نجاح التنسيق أُثبت فقط للبيانات المفلترة وبتحديد نظام الأرقام.

## 6. القرار لكل فئة

| الفئة | المكونات | القرار |
|---|---|---|
| **يُبنى ويُدمج الآن** | ICU (من المستودع حرفيًا)، UCL (مرجعي داخلي)، QuickJS (بديل مؤقت موثق) | منفَّذ — يعمل في `hello-ultra` |
| **يُبنى لاحقًا على هذه البيئة أو على sysroots** | HarfBuzz، FreeType، SPIRV-Tools/Cross (بحاجة إلى patchset بناء خاص) | مؤجل — لا يُدّعى اليوم |
| **يتطلب بيئة أخرى/موارد أكبر (CI/مختبر)** | V8، Blink، content/cc/viz/gpu، Skia، ANGLE، Dawn، media، net | محظور هنا — `docs/blockers/blockers-2026-11-27.md` |
| **يُستبدل ببدائل Ultra** | حلقة الحدث/الذاكرة/الموارد/الخيوط (أُعيد بناؤها نظيفة)، JS مؤقتًا بـ QuickJS | منفَّذ |

## 7. الخلاصة للتخطيط (T1→T5)

- **T1 (دمج UCL إنتاجيًا):** مُنجز بقدر ما تسمح به هذه البيئة — UCL يُستدعى من قلب Ultra (Initialize → ProbeOnce → SelectBackend → report) ويجتاز الاختبار داخل Native Core وفي `hello-ultra`. **غير مُنجز:** اختبار على Windows/macOS/Android حقيقي؛ مختبر توافق آلي (T3) ما زال يحتاج sysroots/أجهزة.
- **T2 (Ultra Native Core حقيقي):** منفَّذ عمليًا — Application/EventLoop/ThreadPool/MemoryLedger/ResourceManager/Logging/Time + 8 ملفات اختبار وحدة + `hello-ultra` كأول تطبيق.
- **T3 (مختبر التوافق):** جزئي — CI محدّثة لتبني بـ UBuild وتشغّل كل الاختبارات وتُخرج القطعة `ultra-report.json`/`ultra-ucl-report.json`/`ultra-frame.ppm` ( Linux فقط؛ باقي المنصات تلزم أجهزة/sysroots غير متوفرة هنا).
- **T4 (دمج تدريجي لـ Blink/V8):** لن يبدأ قبل بيئة بناء V8 حقيقية (قرار تجاري/هندسي؛ انظر blockers.md).
- **T5 (GA):** مشروط بـ T3 + قرارات ADR-002..008 + اجتياز S01 (soak 72h) — كلها مُوثقة كـ NOT TESTED.

## 8. مآخذ وقيود على هذا التدقيق نفسه

- الأرقام صالحة لشظية المصدر HEAD `28d1a80…` فقط؛ أي مزامنة upstream تبطلها.
- قياس الذاكرة لحظة التدقيق (1367 MB متاح) وليس حدًا ثابتًا؛ التجميعات الحقيقية لـ V8 تحتاج أكبر بكثير مع جداول full code cache.
- ملف `MISSING_INCLUDES.txt` أُنتج من بيئة بلا بناء (مجرد فحص ترويسات نصي)؛ الأرقام (1,716) قد ترتفع/تنخفض مع أي محاولة بناء فعلية.
- `icudtl.dat` مُفلتر من قبل Chromium؛ ما لم تُضف بيانات كاملة يظل دعم اللغات subsetًا (618 لغة).
