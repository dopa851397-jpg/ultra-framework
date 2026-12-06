# إعادة التحقق من مجموعات المرحلة الثانية — 2026-12-03

**النطاق:** تشغيل كل مجموعات المرحلة الثانية التي لم تُشغَّل في هذه البيئة، بمنقّحاتها، وتوثيق ما يتعذر تشغيله هنا.
**الأساس:** `f2f7409` (طرف المرحلة الثانية) + `70681e6` (محرك HTML).
**البيئة:** Linux x86_64، g++ 12.2.0، Python 3.11.2، معالجان افتراضيان، 3.85 GiB RAM، بلا X server وبلا Wayland وبلا Vulkan.
**OpenSSL:** لا توجد رؤوس `openssl/ssl.h` في النظام؛ بُني OpenSSL 3.0.2 من المصدر إلى بادئة محلية خارج المستودع (`/home/user/ultra-deps/openssl`) واستُخدم عبر `CPATH` و`LIBRARY_PATH`. لم يُعدَّل أي مانيفست لهذا الغرض.

---

## 1. النتائج

الأمر الموحّد: `bash tools/testing/run_gates.sh all` — السجل: `testing/evidence/2026-12-03/phase2-gates-all.log`.

| المجموعة | عادي | ASan+UBSan+LSan | TSan | ما طبعته المجموعة |
|---|---|---|---|---|
| `core_tests` | PASS | PASS | PASS | ALL CORE TESTS PASSED |
| `gfx_tests` | PASS | PASS | — | ALL GFX TESTS PASSED |
| `js_tests` | PASS | PASS | — | ALL JS ENGINE TESTS PASSED |
| `ucl_tests` | PASS | PASS | — | ALL UCL TESTS PASSED |
| `runtime_tests` | PASS | PASS | PASS | 1972 فحصًا + C ABI، 0 إخفاق؛ 500 دورة إعادة تشغيل، 20000 مهمة متزامنة |
| `runtime_regression_tests` | PASS | PASS | — | PASS |
| `runtime_security_tests` | PASS | PASS | — | 590 فحصًا، 0 إخفاق؛ HTTP/HTTPS/CORS حقيقي، 100 عمر JS، 10 إعادات تشغيل كاملة |
| `net_tests` | PASS | PASS | PASS | 68 فحصًا، 0 إخفاق، 0 تخطٍّ |
| `webrt_tests` | PASS | PASS | PASS | 95 فحصًا، 0 إخفاق |
| `runtime_fuzz_tests` | PASS | PASS | — | بذرة `0x504832`، 100,000 تكرار، لا إخفاقات ثوابت |
| `engine_html_tests` | PASS | PASS | — | 275 فحصًا، 0 إخفاق |

- **العادي:** 11/11 PASS، 0 PARTIAL، 0 SKIP، 0 FAIL — `phase2-test-report-plain.json`.
- **ASan+UBSan+LSan:** 11/11 PASS، بلا أي تشخيص من المنقّحات في السجل — `phase2-test-report-asan-ubsan-lsan.json`.
- **TSan:** 4/4 PASS، بلا أي تحذير — `phase2-test-report-tsan.json`.
- **Python:** `tests/ubuild` 31/31، `tests/compiler` 23/23، `tests/sdk` 20/20 (ومنها `test_metadata_fuzz` و`test_registry_safety`).

**إخفاقات حقيقية:** لا يوجد. لم يُعثر على إخفاق واحد يستلزم تعديل شفرة، فلم تُكتب رقع إصلاح في هذه الجولة.

**أرقام تختلف عن تقرير المرحلة الثانية:** ذكر تقرير المرحلة الثانية «1969+» لـ`runtime_tests` و«567+» لـ`security`؛ الأعداد المطبوعة الآن 1972 و590. لم يُغيَّر أي مصدر بين القياسين، فالفرق في عدّ ما يطبعه كل إصدار من الاختبار نفسه، لا في نطاق التغطية.

---

## 2. ما لم يُشغَّل هنا (لا يُعدّ نجاحًا)

| البند | السبب الفعلي | الدليل | أين يُتحقق منه |
|---|---|---|---|
| `upal_tests` | رؤوس X11/Wayland/xkbcommon مفقودة؛ لا `Xvfb` ولا مركّب Wayland. الاختبار نفسه يطبع SKIP صريحًا بلا X. | `phase2-upal-gfxvulkan-blocked.log` | مهمة `build-and-test-linux` في GitHub Actions (مع Xvfb) |
| `gfxvulkan_tests` | `vulkan/vulkan.h` مفقود ولا يوجد مشغّل Vulkan (lavapipe). | `phase2-upal-gfxvulkan-blocked.log` | مهمة `build-and-test-linux` في GitHub Actions |
| `tests/sdk/sdk_flow_test.sh` | `registry/blobs/` غير موجودة في git عمدًا. إعادة توليدها تحتاج `pack_sdk.py` الذي يتطلب `icudtl.dat` من مستودع المحرك ورؤوس UPAL/Vulkan. | `phase2-sdk-flow-blocked.log` | لم يُشغَّل على GitHub أيضًا (مهمة `hello-ultra-end-to-end` متخطاة لأن متغير المستودع غير مضبوط) |
| `hello_ultra` | يحتاج مصدر ICU و`icudtl.dat` من مستودع المحرك. | — | مهمة `hello-ultra-end-to-end` (متخطاة) |

---

## 3. نتيجة GitHub Actions للفرع المرفوع

تشغيل `47687980403` على `70681e6` (حدث `pull_request`): `conclusion = success`.

| المهمة | النتيجة |
|---|---|
| `build-and-test-linux` | success (3 د 4 ث) — تبني وتختبر `core/gfx/js/ucl/net/webrt/upal/gfxvulkan` مع Xvfb وlavapipe |
| `msv-symbol-gate-ubuntu2004` | success (59 ث) |
| `compat-report` | success |
| `hello-ultra-end-to-end` | skipped (متغير المستودع غير مضبوط) |
| `nightly-physical-lab` | skipped (جدولة ليلية + متغير غير مضبوط) |

سجلات المهام والتحف المرفوعة تُخدم من مضيفي تخزين لا تصل إليهم هذه البيئة، فالمسجَّل هنا هو حالة التشغيل والمهام من واجهة GitHub فقط: `github-actions-run-47687980403.json`. **لم يُراجع نص السجل التفصيلي لتلك المهام.**

---

## 4. بوابات مانعة للتكرار أُضيفت في هذه الجولة

1. **`tools/testing/run_gates.sh`** — نقطة دخول واحدة: المجموعات العادية، ثم ASan+UBSan+LSan، ثم TSan، ثم مجموعات Python. وضع المنقّحات لا يغيّر UBuild؛ يضع غلافًا لـ`g++/gcc` يضيف أعلام المنقّح في مقدمة `PATH` ويبني في مجلد إخراج مستقل. يفحص OpenSSL ويقبل بادئة محلية عبر `ULTRA_DEPS_OPENSSL`. يخرج بقيمة غير صفرية عند أي FAIL/PARTIAL/SKIP.
2. **`.github/workflows/github-actions-ucl.yml`:**
   - أُضيفت `engine_html_tests` إلى خطوة Unit tests، فصار محرك HTML الجديد محكومًا بـCI.
   - مهمة جديدة `sanitizers-linux` تشغّل `run_gates.sh asan` ثم `run_gates.sh tsan`.

---

## 5. حدود الادعاء

- نجاح المجموعات على Linux headless لا يقول شيئًا عن Windows، ولا عن Wayland، ولا عن تشغيل تطبيقات حقيقية.
- المنقّحات نظيفة على هذه المدخلات فقط؛ ليست إثباتًا لخلوّ الشفرة من العيوب.
- الاختبار العشوائي `runtime_fuzz_tests` حتمي البذرة وليس coverage-guided.
- `sdk_flow` لم يُعَد تشغيله في هذه البيئة؛ نتيجة 32/32 في تقرير المرحلة الثانية لم تُعدَّ التحقق منها هنا.
