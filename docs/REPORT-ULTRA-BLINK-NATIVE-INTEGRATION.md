# تقرير التكامل — Blink Native داخل Ultra (التدقيق والإعدادات والقياسات)

**التاريخ:** 2026-11-28 (الأصل) · 2026-11-29 (§27 — جولة التنفيذ الحالية) · **المضيف:** Debian 13 (trixie) x86-64 · 2 CPU × 2.60 GHz · RAM 1,982 MB (+8 GB swap يدوي عبر `/swapfile-ultra`) · قرص ~7 GB حر · lavapipe · Xvfb
**القواعد الحاكمة (لم تُنتهك):** QuickJS يبقى المحرك الافتراضي؛ لا Blink مزيف؛ لا DOM/CSS/Layout من الصفر؛ لا CEF/Electron/WebView؛ لا ادعاء مرحلة دون بناء+تشغيل+قياس؛ لا push؛ لا حذف لتغييرات غير محفوظة.
**آخر تقرير:** `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` (V8 مبني+مربوط+مختبَر @554b79fc).

> **خلاصة تنفيذية بثلاثة أسطر:**
> 1. **V8 16.0.137 @3cf8db6c** (نفس بين Chromium @44de5024 الذي يثبّت Blink) — **أُعيد بناءه وربطه واختباره على هذا المضيف بدل 16.0.0 السابقة**: js_tests PASS · UBuild 9/9 · l1_audit **24/24** · bench مُعاد القياس (على الثنائي النهائي بعد إصلاحات التدقيق). لأن استخدام V8 لا يطابق بين Blink يخالف شرط التوافق الملزم.
> 2. **Blink لا يمكن بناؤه على هذا المضيف** (قرص حر ~7 GB vs ~120 GB مطلوبة، وذاكرة 2 GB vs ≥32 GB) — **مُعدّ pipeline كاملة وقابلة للتكرار في CI** (`.github/workflows/ultra-engine.yml`، وظيفة `build-blink` يدوية على runner `engine-linux-x64`)، مع قفل بين موحّد (`tools/engine/blink-build-lock.json`) وخريطة مكونات دنيا (`blink_ultra/COMPONENT-MAP.md`). **أي بناء Blink على هذا المضيف سيكون معروف الفشل — لم يُبدأ.**
> 3. **L2–L7 = BLOCKED بموارد CI**، مع كل ما هو مستقل عن البناء مُنجز: الصفحة hello-html مكتملة ومُتحققة نحويًا، طبقة التكامل مصممة، بوابات التحقق معرفة، والتدقيق التوثيقي كامل.

---

## 1) خط الأساس (إعادة التحقق — 2026-11-28)

قبل أي تعديل في هذه الجولة:

| الفحص | النتيجة |
|---|---|
| `uboot test` (قبل هذه الجولة) | **9/9 PASS** (core, gfx, gfxvulkan, js[QuickJS], net, ucl, upal, v8_js_tests, webrt) |
| V8 js_tests | ALL JS ENGINE TESTS PASSED (10 مجموعات) |
| bench مقابل QuickJS | V8: eval_1k 2.576ms · fib24 1.909ms · loop200k 11.762ms · heap 3.93 MB |
| bench QuickJS | eval_1k 14.943ms · fib24 10.279ms · loop200k 257.090ms · heap 61 KB |
| upal_tests تحت الحمل | فُحصت وشخصت: XOpenDisplay يُرفض مؤقتًا عند امتلاء backlog قبول X تحت حمل البناء (أُثبت ببرنامج C من 40 سطرًا: alternates fail بدون تأخير، 30/30 OK مع 50ms)؛ أُصلح بـ retry (3×60ms) — PASS تحت الحمل لاحقًا |

بعد تعديلات هذه الجولة (2026-11-28 ~20:45):
- `uboot test`: **9/9 PASS** على البين 16.0.137 (v8_js_tests PASS؛ QuickJS افتراضي).
- `tools/engine/l1_audit` — **24/24 PASS** على 16.0.137 (جدول §2.2).

## 2) حالة V8 (L1 — أُعيد التحقق)

### 2.1 تغيير البين: من 554b79fc (16.0.0) إلى 3cf8db6c (16.0.137)
- **السبب الملزم:** `chromium-deps-resolved.json` (DEPS الجذر لChromium @44de5024) يثبّت `src/v8` على `3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c` = **V8 16.0.137**. بناء Blink الذي سيُبنى لاحقًا في CI سيحمل V8 هذا نفس البين — استخدام 554b79fc كان سيعني V8×2 مختلفين داخل نفس المنتج.
- ICU: **نفس البين** في V8 وChromium DEPS (`d3c612f4414600bd06a68db89944df130b5bc248`) — تحقق إلزامي ناجح.
- أدوات/مكتبات V8 DEPS عند 3cf8db6c: build @f0af8264 · buildtools @9810deff · partition_alloc @d74c139b · perfetto @76ca4916 · tools/clang @9101666 · libc++ @3630ae89 (بلا تغيير) — كامل القائمة في `tools/engine/blink-build-lock.json` + `v8-deps-report-3cf8db6c.json`.
- المجلدات القديمة نُقلت إلى `/home/user/ultra-prep/v8-deps-backup-554b79fc/` (لا حذف)؛ المخرجات القديمة إلى `out/Release-v8-16.0.0-554b79fc/` (monolith+d8+icudtl.dat محفوظة).
- بناء جديد من نفس gn args الموثقة — `ninja v8_monolith d8` **مكتمل وموثق في §8** (NINJA_EXIT=0).

### 2.2 قائمة التحقق التفصيلية (من الطلب §3)
يُنفَّذ عبر `tools/engine/l1_audit.cpp` — فحص مباشر لكل بند عبر واجهة C (بدون أي رأس V8):

| البند | الفحص | النتيجة (2026-11-28 على 16.0.137) |
|---|---|---|
| Isolate lifecycle / Context lifecycle | create/new/dispose/destroy + `shutdown` مرتين | **PASS** (l1_audit `engine-create` · `context-new` · إتلاف نظيف بلا انهيار) |
| Isolate::Scope / HandleScope | كل استدعاء لواجهة V8 متداخل في Scope | **PASS** (التدقيق داخل l1_audit؛ صفر Crash/FatalProcessOutOfMemory عبر كامل التشغيل) |
| Thread affinity | تقييم من خيط أجنبي يُرفض، والأصل حي | **PASS** — `thread-affinity-refused` (ok=-1) · `engine-alive-after-foreign-thread` → `42` |
| Memory limits | محرك بحد 1MB: bomb يُرفض + `oom_near_limit_count ≥ 1` | **PASS** — `memory-limit-enforced` (oom ×1) — **بلا FatalProcessOutOfMemory** |
| set_memory_limit بعد الإنشاء | no-op موثق — `last_error` يبلّغ بأمانة | **PASS** — الرسالة: «memory limit applies to engines created after this call…» |
| Microtasks / Promise | ضخ صريح ≥1، حالة FULFILLED، القيمة 42 | **PASS** — `microtask-pump` (pumped=1) · `promise-fulfilled-via-c-api` (type=9 state=1 value=42) |
| Promise rejection | رفض بدون معالج بجانب مهمة مجدولة — لا إجهاض | **PASS** (بعد تصحيح الاختبار نفسه — انظر الملاحظة أسفل) |
| TerminateExecution + التعافي | حد زمني 150ms → `while(true){}` يُنهي؛ `6*7` → 42 | **PASS** — `time-limit-terminate-and-recover` (interrupted=1 recovery=42) |
| GC | collect_garbage حقيقي + peak ≥ current > 0 | **PASS** — heap=2,621,440 B peak=4,194,304 B |
| Native bindings | ultraNativeAdd → 42؛ NaN للمدخلات السيئة؛ رمي native → JS catch | **PASS** — `native-function-call`=42 · `caught:boom-from-native` |
| Error propagation | خطأ نحوي + RangeError | **PASS** — «SyntaxError: Unexpected identifier 'is'» · «RangeError: Invalid array length» |
| ES modules | `export` + أثر جانبي في globalThis | **PASS** — `module-eval` + `module-side-effect-visible`=42 |
| Value release | retain/release/clone/تحرير من خيط أجنبي | **PASS** — `value-retain-release-clone` · `value-release-from-foreign-thread` |
| Shutdown idempotency | shutdown ×2 + destroy | **PASS** — بلا انهيار (l1_audit يُنهي العملية سليمة، rc=0) |

**نتيجة l1_audit الكاملة:** **24/24 PASS** (`/home/user/ultra-framework/build/l1_audit`، 2026-11-28 ~20:34، `ULTRA_ICU_DATA_DIR=.../out/Release`).

**تصحيحات صادقة أثناء الجولة (ليسا تجميلًا — علتان حقيقيتان وُجدتا بالتدقيق):**
1. **اختبار التدقيق نفسه كان مخطئًا في حالة «رفض بلا معالج»**: `Promise.reject(...)` وحده لا يُنشئ أي microtask (لا معالجات ⇒ لا مهام)، فكان الفحص يطالب بضخ≥1 وهو مستحيل دلاليًا. أُعيد كتابة الفحص: رفض غير معالج **بجانب** `Promise.resolve(42).then(...)` — يثبت أن الرفض لا يجهض العملية وأن المجدولة تُنفَّذ (pumped=1 و`__p=42`). V8 سليم؛ التوقعات هي التي صُححت.
2. **علة حقيقية في دلالات الإنهاء على V8 16**: استثناء `TerminateExecution` نصيّه "null" و`IsExecutionTerminating()` تُقرأ **false** لحظة الالتقاط عبر `TryCatch` — فكانت `err` تعود «null» رغم أن الإنهاء عمل (recovery=42 كانت تنجح). المعالجة (معتمدة في eval_script وeval_module): عند الفشل، الاستعانة بعلم المحرك `interrupt_requested` (يضبطه `DeadlineGuard`/`request_interrupt`) لرسالة «execution terminated (time limit or interrupt requested)» — **مقروءة لحظة الفشل لا قبل التنفيذ** (نسخة أولى قرأتها قبل eval → استمرت الفشلة، اكتُشفت وأُصلحت فورًا). QuickJS unaffected (مسار منفصل).
3. **علة في الواجهة C — `ultra_v8_context_dispose` موثقة idempotent لكنها حذفت `ultra_v8_context` عند أول نداء** ⇒ النداء الثاني كان يقرأ ذاكرة محررة (UAF فعلي؛ اكتُشف كـ SEGFAULT في `double-dispose-shutdown-idempotent` بعد `l1_audit` بحدود 24 فحصًا). **الإصلاح:** `engine.all_contexts` — سجل هياكل لا يُمسح عند dispose؛ `ContextDisposeInternal` يُعلِّم `disposed=true` فقط؛ الحذف الحقيقي الوحيد في `ultra_v8_engine_destroy`. النداءات المكررة بعد الإصلاح: no-op آمنة (تحقق حي).
4. **علة في الواجهة C — `ultra_v8_engine_shutdown` موثقة idempotent لكنها كانت تنفذ `Isolate::Scope(nullptr)` في النداء الثاني** ⇒ انهيار فعلي (نفس SEGFAULT بعد dispose). **الإصلاح:** حارس `if (!e->isolate) return;` في رأس الدالة. بعد الإصلاح: `double-dispose-shutdown-idempotent` PASS واختبار UBuild 9/9 سليم.

**ملاحظة رعاية:** هاتان العلتان (3 و4) عاشتا منذ تكامل v8_ultra في الجولة السابقة، ولم تُكتشفا إلا بأداة التدقيق المباشر الجديدة (`tools/engine/l1_audit.cpp`) — مثالان عمليان على أن البناء الناجح + الاختبارات الخضراء لا يكفيان دون تدقيق مباشر لعقد C.

`l1_audit` لا يستبدل js_tests العشر — يُكمّلها بفحص مباشر للواجهة C.

### 2.3 ما تغيّر في الكود هذه الجولة (v8_ultra)
1. `ultra_v8_engine_version()` — صارت مشتقة من `V8_MAJOR_VERSION/MINOR/BUILD_NUMBER` (كانت "16.0.0" مثبتة يدويًا؛ ستبقى صحيحة عند أي تغيير بين — درس البين الجديد).
2. `upal/x11_window.cpp` — `OpenDisplayWithRetry()` (3×60ms) — موثق أعلاه (ليس تجميلًا: أُثبت ببرنامج probe).
3. `js_tests.cpp` — إصلاح تعريف مكرر لـ `kEngine` (كان يكسر بناء js_tests الافتراضي منذ جولة سابقة).
4. `ultra_v8_core.cpp` — (أ) `ultra_v8_engine_version()` مشتقة من رؤوس V8 (كانت «16.0.0» مثبتة) — صارت «16.0.137» تلقائيًا. (ب) **علة الإنهاء على V8 16** (أعلاه §2.2-2). (ج) **علة dispose غير المطابق لتوثيقها** (أعلاه §2.2-3). (د) **علة shutdown غير المطابق لتوثيقه** (أعلاه §2.2-4). (هـ) `upal/x11_window.cpp` — `OpenDisplayWithRetry` (أعلاه §24-3).

## 3) إصدار Blink (المُعدّ — غير مبني)

- **Chromium/Blink:** `chromium/src @ 44de502460558dfb607c2a8054500cdc0e4607ad` — `third_party/blink/renderer` (sparse، 195 MB، 7,189 ملف `.cc`) — المصدر الفعلي (Blink ليس مستودعًا منفصلًا).
- **V8:** 3cf8db6c (16.0.137) — مطابق لبين DEPS الجذر ✔.
- **ICU:** d3c612f4 — مطابق في DEPS الجذر وDEPS الخاصة بـ V8 ✔.
- **Skia:** `61778decce68b2ffe1da862f16b0c535a6526e3f` (DEPS الجذر — يلزم Blink).
- كامل القائمة: `tools/engine/blink-build-lock.json`.

## 4) توافق Blink وV8 (التدقيق الإلزامي)

| العنصر | وضعه | الدليل |
|---|---|---|
| بين V8 في DEPS الجذر مقابل المبني هنا | **3cf8db6c = 3cf8db6c** — متطابق | §2.1 |
| ICU | d3c612f4 في الجذر وV8 | §2.1 |
| libc++/libc++abi | الجذر `94b3fb7c` ≠ V8 DEPS `3630ae89` — متوقع: شجرة Blink تُبنى ببين الجذر دفعة واحدة؛ standalone v8 ببين V8 — لا خلط عبر الحدود | COMPONENT-MAP |
| partition_alloc | in-tree في Chromium | COMPONENT-MAP |
| GN/Ninja | مثبتة من المصدر (موثقة) — لا شيء من apt | ENGINE-MANIFEST |
| clang | hermetic `llvmorg-24-init-22088-g7ba4f04e-3` + lld — نفسه لـ V8 وللشجرة | engine-lock/blink-build-lock |
| التوافق الثنائي (Blink↔V8 headers) | **يُثبت عند أول بناء فعلي فقط** — لا يمكن إثباته قبل gn+ninja على runner بموارد كافية؛ لا تُدَّعى اليوم | build-blink job |

## 5) Build Host المستخدم

- **المضيف الحالي غير صالح لبناء Blink** — القياس: 2 CPU · 1,982 MB RAM · ~7 GB قرص حر (du/df أعلاه)؛ المتطلب الفعلي ~≥120 GB قرص و≥16–32 GB RAM (توصية upstream) — أي محاولة هنا **معروفة الفشل سلفًا ولم تُنفَّذ**.
- **المسار المعتمد:** `.github/workflows/ultra-engine.yml` → وظيفة `build-blink` على runner self-hosted باسم `engine-linux-x64` (≥8 CPU مُلزمة بالحارس، ≥30 GB RAM، ≥110 GB قرص) — تُشغَّل **يدويًا فقط** عبر `workflow_dispatch build_blink=true` بعد توثيق توفر الـ runner. لا تُشغَّل افتراضيًا ولا على runner عام.
- **V8 (monolith)** — يُبنى على هذا المضيف (بطيء لكنه يعمل؛ ~4.5 ساعات بتبديل البين).

## 6) متطلبات البناء الفعلية (من القياس والتسجيلات)

انظر `.github/workflows/ultra-engine.yml` (JOB: build-blink) — الخطوات المثبتة نصًا: DEPS كاملة (~435 مدخل محلول في `chromium-deps-resolved.json`)، `gclient sync --nohooks --no-history -r src@<pin>`، gclient_args.gni الانحرافات نفسها، GN من المصدر @e533b592، sysroot=false (glibc النظام — انحراف موثق)، python 3.13.18 عبر symlink موثق، ثم gn gen (args مسودة في `blink-build-lock.json §gn_args_blink_draft` — تُثبَت بعد أول بناء) ثم `ninja v8_monolith d8 blink_platform blink_bindings blink_core`.
القرص المتوقع للشجرة كاملة: ~90–110 GB (checkout + out). الزمن المتوقع: 3–8 ساعات على 16 نواة (تقديري من معدل بناء v8_monolith هنا × حجم blink_core — **ليس قياسًا**؛ يُسجَّل القياس الفعلي عند أول تشغيل).

## 7) مكوّنات Blink المستهدفة للدمج

`blink_ultra/COMPONENT-MAP.md` — الحد الأدنى الهندسي: blink_core · blink_platform · blink_bindings (مولّدة آليًا) · wtf · V8 monolith (بين مطابق) · PartitionAlloc · base · Skia · ICU · HarfBuzz · FreeType · woff2 · libpng/libjpeg_turbo/libwebp · zlib · ANGLE/SwiftShader **مستثناة** (CPU raster أولًا). content/ وmojo — **غير مُدرجة** في الافتراض؛ تُقيَّم بعد أول بناء فعلي ولا تُضاف إلا بدليل موثق.

## 8) الملفات المولّدة + نتائج بناء V8 (مكتمل — 2026-11-28 20:25)

- `ninja v8_monolith d8` على 3cf8db6c: **`NINJA_EXIT=0`** — 2307/2307 خطوة، بلا FAILED واحد (12:14→20:25، حمل 2 CPU/2 GB + swap 8 GB، `-j2`).
- المخرجات (sha256 محسوبة 20:26):
  - `out/Release/obj/libv8_monolith.a` = **131,106,466 B** — `9b2baa14485dfc70a4fbb8131a9ee8c9de1d697cd43959792f5b098b11d66b86`
  - `out/Release/d8` = **76,536,512 B** — `cb00e128c821a8250533aa7f84ea8603466702ed10a1133bd6834b8b8b23630b` — `d8 --version` → **`V8 version 16.0.137`**
  - `out/Release/icudtl.dat` = **10,686,384 B** — `eccdb4c815b98d90dba72c85f156ca3ced5a2625923655f50d8702217951d15c` (ICU d3c612f4 — بين مطابق لDEPS الجذر وV8 ✔)
  - `out/Release` النهائي ≈ **530 MB** (يشمل objs + monolith + d8). ملاحظة: الغلاف النصي للبناء فحص مسارًا خاطئًا (`out/Release/libv8_monolith.a` بدل `obj/…`) وطبع «cannot access» رغم نجاح ninja — لا خطأ في البناء؛ المسار الصحيح هو `obj/libv8_monolith.a` (محاذاة ultra.ub.json).
- سابقًا في نفس اليوم اكتُشف أن البين السابق 16.0.0 (554b79fc) مؤرشف في `out/Release-v8-16.0.0-554b79fc/` (530 MB) مع DEPS في `/home/user/ultra-prep/v8-deps-backup-554b79fc/` — **لا شيء حُذف**.
- `tools/engine/l1_audit` — بُني مع libc++ المحكمة (كما v8_ultra) ورُبط بـ lld: **24/24 PASS** (§2.2 جدول كامل).
- bench مقابل QuickJS (نفس المضيف، `tools/engine/run_engine_bench.sh both` — القياس النهائي بعد إصلاحات التدقيق):

| المقياس | QuickJS | V8 16.0.137 | النسبة |
|---|---|---|---|
| eval_1k_ms | 15.138 | **2.387** | ≈6.3× أسرع |
| fib24_ms | 10.297 | **1.303** | ≈7.9× أسرع |
| loop200k_ms | 241.432 | **9.549** | ≈25.3× أسرع |
| heap_bytes | 61,437 | **4,194,304** | V8 أكبر بـ ≈68× (متوقع — JIT/code cage) |
| create_destroy_ms_avg | — | 1.704 | — |
| gc_ms | 0.018 | 1.833 | — |

- `uboot test` الكامل بعد البين الجديد: **9/9 PASS** (core, gfx, gfxvulkan, js[QuickJS], net, ucl, upal, v8_js_tests, webrt). QuickJS افتراضي بلا مسّة سلوكي.
- `d8` smoke: `--version` + eval + Promise + `--expose-gc` — سليم (وهذه الرموز نفسها مُدرجة في `.github/workflows/ultra-engine.yml build-v8-linux-x64`).
- الدمج خلف JS Engine Interface (`js_ultra` → `v8_ultra` → `libultra_v8core.a` → monolith) — رُبط واختُبر على البين الجديد: v8_js_tests PASS، وUBuild 9/9 PASS.

## 9) طريقة التكامل (التصميم)

`blink_ultra/ARCHITECTURE.md` — ثلاثة أصحاب مسؤولية بعقد ضيق واحد:
- Ultra: دورة حياة التطبيق، UPAL (نوافذ X11/Wayland)، EventLoop + `SetMicrotaskHook`، net_ultra (الشبكة كلها)، PermissionPolicy (deny-by-default)، MemoryLedger، ultrapack.
- blink_ultra: IRuntime (Ultra-side, g++ بلا رؤوس Blink) ↔ BlinkAdapter (Blink-side, libc++) — LoadURL/EvaluateScript/DispatchInputEvent/Resize/FrameReady/ConsoleMessage/Close — `file://` أولًا.
- Blink داخل الشجرة: LocalFrame/Page/Document/StyleEngine/Layout/Paint؛ ResourceFetcher ← جسر net_ultra (L4).
قيود صريحة: لا Browser UI، لا content browser process إلا بدليل موثق، Isolate واحد لكل Page، rAF مربوط بـ UPAL frame callback، microtasks عبر SetMicrotaskHook الموجود (`core/src/event_loop.cpp`).

## 10) نتائج أول صفحة HTML (hello-html)

الصفحة جاهزة كمصدر: `apps/hello-html/` (HTML+CSS+SVG+JSON+JS بلا مكتبات).
التحقق المنجز اليوم: HTML parser بلا أخطاء · كل ids المستخدمة من app.js موجودة · CSS 54 كتلة متوازنة الأقواس · data.json صالح · JS يجتاز فحص النحو (d8 `new Function`، parse-only).
التحقق غير المنجز (يتطلب L2): فتحها في نافذة Ultra وعرضها عبر Blink — انظر `apps/hello-html/HELLO-HTML-ACCEPTANCE.md` (16 فحصًا حيًا).
**لا تُسجَّل الصفحة «تعمل» قبل نافذة مرئية + `ReadbackRGB24` + جدول قبول مملوء بالمخرجات.**

## 11) نتائج CSS وDOM وLayout
— كلها **BLOCKED** على L2 (لا Blink مبني). التصميم والتحقق النحوي فقط منجزان.

## 12) نتائج JavaScript
— js_tests/V8 (اليوم، بين جديد): يُسجَّل في §2.2/§8. js/DOM داخل Blink: **BLOCKED** (L3).

## 13) نتائج Networking
— البنية (net_ultra + CORS + cookies + localStorage + PermissionPolicy) **قائمة ومُختبرة في طبقة Ultra** (webrt 95/0 هذه الجولة). جسر Blink↔net_ultra **مصمم** (ARCHITECTURE §5) ولم يُنفَّذ (L4 — BLOCKED على L2/L3).

## 14) نتائج Security
— اليوم (طبقة Ultra): CORS preflight حقيقي، HttpOnly/Secure، محو Set-Cookie عن JS، storage quota 2 MiB، deny-by-default، عزل السياقات V8 (js_tests)، حد ذاكرة + terminate — كلها **PASS** هذه الجولة.
— داخل Blink (SecurityOrigin↔PermissionPolicy، صلاحيات deny-by-default، عزل تقريبي للتطبيق كوحدة): **BLOCKED** (L4) — لا تُدَّعى.
— الاختبارات الجديدة المطلوبة (Malformed HTML/CSS/JS، infinite loops، memory exhaustion، cross-origin، storage limits، navigation errors، window shutdown، تكرار إنشاء/تدمير الصفحات): تُضاف في L2–L4 — القائمة مكتملة في blink_ultra/VERIFICATION-GATES.md.

## 15) نتائج React/Vue
— **BLOCKED** — لا L2/L3 بعد؛ أي بناء React/Vue اليوم يُنتج نتائج غير قابلة للتحقق في Ultra (يُمنع ادعاءه). عند توفر L2/L3: React production ثم Vue production ثم Astro/Preact (العقد نفسه).

**bench QuickJS↔V8 النهائي (16.0.137):** eval_1k 15.138→**2.387ms** · fib24 10.297→**1.303ms** · loop200k 241.432→**9.549ms** (للسجل؛ لا يغير افتراضية QuickJS).

## 16) نتائج SDK
— بلا تغيير سلوكي هذه الجولة (لم تُمس SDK/CLI). الحزم المخططة عند L5: Ultra Core SDK + Ultra JavaScript Engine (QuickJS/V8) + **Ultra Web Engine (Blink+Skia+ICU — حزمة جديدة)** + Ultra Graphics + Platform SDKs — مع checksums/offline/install كما اليوم. **لا تُضاف حزمة Blink إلى أي SDK قبل L5 حقيقي.**

## 17) نتائج UltraPack
— لم تُمس. L5 **BLOCKED**. التغليف الحالي (A/B/C/D) ما زال يعمل على Ultra Native Runtime (QuickJS) كما هو موثق في SDK-ARCHITECTURE.

## 18) حجم التطبيق / 19) RAM / 20) الأداء
- bench V8 مقابل QuickJS (16.0.137): eval_1k **2.387ms** · fib24 **1.303ms** · loop200k **9.549ms** · heap 4,194,304 B (§8 — القياس النهائي).
- أحجام SDK/Blink/V8 النهائية: **غير مقاسة** — تُقاس بعد L2 حقيقي (لا يُدَّعى اليوم).
- لا ادعاء «أخف من Electron» دون قياس متكافئ (Ultra Native Runtime مقابل Electron مسجل مسبقًا؛ Ultra Web Runtime لم يُقس بعد).

## 21) الاختبارات (ماذا أُعيد تشغيله هذه الجولة)
- `uboot test` بعد تعديلات الجولة وعلى البين الجديد: core ✔ gfx ✔ gfxvulkan ✔ js[QJS] ✔ net ✔ ucl ✔ upal ✔ webrt ✔ **v8_js_tests ✔** — **9/9 PASS** (2026-11-28 ~20:32).
- `js_tests` (QuickJS الافتراضي): PASS — **QuickJS لم يُستبدل ولم يُعدَّل سلوكيًا**.
- `upal_tests`: أُصلح تقلب XOpenDisplay (retry) — PASS تحت حمل البناء (3× + مرة مباشرة 20/20).
- `d8 --version` بعد البين الجديد → **`V8 version 16.0.137`** (ليس مرشحًا).
- `tools/engine/l1_audit` — **24/24 PASS** على البين الجديد (§2.2؛ صححت أثناء الجولة — موثق).

## 22) التراخيص وSBOM
— `THIRD-PARTY-NOTICES-ENGINE.md` (مسودة Phase 12) — حُدِّثت ببين V8 الجديد (16.0.137/3cf8db6c) هذه الجولة (pin + ICU مطابق + partition_alloc/perfetto). القائمة الكاملة لتراخيص Blink/Skia/HarfBuzz/FreeType/… **لم تُجمَّع** — إجراء إلزامي قبل أي توزيع (L5+). SBOM (CycloneDX) للحالة الحالية لم يتغير (لا مكونات Blink runtime مضمنة اليوم).

## 23) المنصات المختبرة
— Linux x86_64 فقط (مضيف التطوير). Windows/macOS/Android/iOS: **NOT IMPLEMENTED/NOT TESTED** — بلا تغيير.

## 24) المشاكل المتبقية (مرتبة)
1. **Blink غير مبني** — لا يمكن تفاديه على هذا المضيف؛ الحل: `build-blink` على runner موثق (handoff CI). كل ما عليه بناء Blink متوقف عنده: L2→L7، قياسات الحجم/RAM/startup، hello-html قبول، React/Vue.
2. **X backlog** على هذا المضيف: أُثبت وشخص وأُصلح في UPAL (retry) — يُسجَّل كخبرة بيئية (ليس عيب Blink).
3. **upal_tests flakiness — مُغلقة**: كان XOpenDisplay يُرفَض مؤقتًا عند امتلاء backlog قبول X تحت حمل البناء (مشخّص ببرنامج C مخصص)؛ أُصلح في `upal/src/x11_window.cpp` (`OpenDisplayWithRetry` 3×60ms، تعليق عربي موثق)؛ PASS تحت الحمل 3× + 20/20 مباشرًا بعد الإصلاح. يُراقب في الجولات القادمة.
4. **TLA/wasm/top-level await** في مسار v8_ultra: كما هي (موثقة — لا تزال خارج النطاق).
5. **THIRD-PARTY-NOTICES النهائي + SBOM لBlink**: مفتوح (Phase 12) — THIRD-PARTY-NOTICES-ENGINE.md حدّثت 2026-11-29 (الحزمة تُرفق التراخيص؛ Chromium's مازال معلقًا على build-blink).
6. **عرض hello-html لا يجوز تقديمه كدليل** قبل L2 — القاعدة قائمة والمراجعة تطبق.
7. **مستودع my-web-renderer غير صالح كقاعدة بناء Blink** (بلا نظام بناء، V8 15.8.62.31 ≠ 16.0.137، 0 workflows) — موثق بالأدلة في §27.1؛ المسار الوحيد build-blink على runner موثّق.
8. **لم يُنفَّذ workflow `ultra-engine` على GitHub حتى الآن** — لا gh CLI ولا push مصرح؛ الإجراء الخارجي الوحيد موثق في §27.5 و`docs/ENGINE-BUILD-RUNBOOK.md`.

## 25) الحالة حسب المراحل (L0–L7)

| المرحلة | المطلوب | الحالة (2026-11-28) |
|---|---|---|
| L0 — بيئة البناء مثبتة | gn+ninja+clang+DEPS | **PREPARED** (V8-side BUILT؛ Blink: PREPARED بالكامل + قفل موحّد + CI جاهز) |
| L1 — V8 حقيقي يجتاز الاختبارات | js_tests + audit | **BUILT+LINKED+TESTED** (16.0.137 — `v8_js_tests` PASS · UBuild 9/9 · `l1_audit` 24/24 — §2.2/§8) |
| L2 — صفحة HTML في نافذة Native | نافذة UPAL + لقطة + قبول | **BLOCKED** (موارد Blink) |
| L3 — DOM bindings/أحداث/rAF | 16 فحص حي | **BLOCKED** |
| L4 — شبكة/CORS/Cookies/Storage | جسر net_ultra + اختبارات | **BLOCKED** |
| L5 — UltraPack مع المحرك | حزمة بلا Node/أدوات Chromium | **BLOCKED** |
| L6 — React Production | تطبيق تفاعلي في النافذة | **BLOCKED** |
| L7 — Vue Production | نفسه | **BLOCKED** |

**ملاحظة صدق نهائية:** هذا التقرير لا يدّعي "Blink يعمل". الحقيقة القابلة للتحقق اليوم: V8 (بين موحّد مع Blink) مبني ومُختبر داخل Ultra؛ Blink **مُعدٌّ للبناء في CI ببين موحّد وقفل موثّق واختبارات تعريف واضحة** — والمراحل L2–L7 محظورة على موارد runner أكبر، لا على قرار أو كود.

## 26) قرار `my-web-renderer` (أُضيف بعد فحص مكتملاته — 2026-11-28)

يوجد في مساحة العمل مستودع سابق: `/home/user/my-web-renderer` — **Chromium 158.0.8127.89** @ `1de57fa19722fa6d6841d4f596c394d015580656`، مُقلّم وموثّق (49 MB بلا `.git`)، V8 **15.8.62.31**، ICU 78.2 (يستخدم فعليًا في Ultra اليوم كمصدر `icu4c` في `sbom.cdx.json`)، وفيل السجل: البُعد عن هدف **Content/Embedder** (`app://` scheme + `ContentMainParts` + لا واجهة متصفح) — وهو مخطط Embedder جاهز نعتمده كمبدأ معماري عند L4/L5.

**لماذا لا يُعتمَد كقاعدة بناء Blink اليوم:**
1. **نسخة مختلفة** عن البين المعتمد (Chromium @`44de5024` + V8 16.0.137) — الرؤوس لن تطابق V8 المبني والمُختبَر في Ultra.
2. **منظومة البناء أُزيلت عمدًا** (`BUILD_SYSTEM_REMOVAL.md`) — يتطلب إعادة إنشاء نظام بناء مستقل (مهمة بأسابيع، لا مُقاسة ولا موثّقة الخطوات) — بينما مسار البين `gclient sync + gn + ninja` **مُنفذ فعليًا وناجح لـ V8 على هذا المضيف** وموثّق في `.github/workflows/ultra-engine.yml`.
3. لم تُبنَ ولو مرة واحدة — لا تحقق من سلامة الشجرة المقلّمة (1،245 فريدًا من القواطع الساكنة).
4. خلطه مع البين 16.0.137 يكسر معيار «Blink↔V8 برؤوس واحدة».

**ما يُستفاد منه فورًا:** (أ) بنية Embedder عبر `content/public` مع `app://` كمخطط تحميل لتطبيقات Ultra (يُراجَع عند تصميم L4 جسر الشبكة + L5 UltraPack)، (ب) `THIRD_PARTY_LICENSES.md` مرجع تراخيص للمقارنة، (ج) مصدر `icu4c` المستخدم اليوم في بناء Ultra.
**لا يُحذف ولا يُعدّل** هذه الجولة؛ يُعتمد كهدف مراجعة معمارية عند وصول L2/L4. تغيير البين المعتمد إلى 158/1de57fa1 قرار هندسي أكبر (إعادة بناء V8 كاملة + إعادة توثيق) ولا يُتخذ قبل عرضه على مالك المشروع.

## 27) جولة التنفيذ 2026-11-29 — «بناء Blink ودمجه فعليًا» (فحص + أدوات + CI — Blink لا يزال BLOCKED بمصادقة)

**القاعدة الحاكمة لهذه الجولة:** لا ادعاء «Blink مبني/مدمج/يعمل» — فقط ما نفّذ فعليًا يُسجَّل.

### 27.1) قرار المصدر (#4 من خطة التنفيذ) — حُسم بالفحص لا بالافتراض

المهمة حدّدت المستودع `https://github.com/dopa851397-jpg/my-web-renderer` كمصدر. فحصنا (عام، عبر `git ls-remote` وGitHub API للأشجار — لا حاجة لصلاحيات) أثبت ما يلي:

| الفحص | النتيجة |
|---|---|
| الفرع الافتراضي | `main` @ `28d1a809b2a1ee6ec9434d8b9c56c205c3ae48` (HEA D محلي مطابق)؛ فرع `main-pruned` @ `2ce4bd7bc838890c304c21239117c6876668f490` |
| آخر دفع | 2026-11-27T13:01:59Z؛ الترخيص `Other`؛ اللغة C++؛ `size=203201` (KB) ≈ 198 MB |
| Workflows | **`0` — لا يوجد `.github/workflows` إطلاقا**؛ لا يمكن تشغيل أي CI داخله حاليًا |
| نظام البناء | README: «أُزيلت منظومة بناء Chromium بالكامل»؛ `0` ملف GN/Ninja/gclient/depot_tools؛ إزالة موثّقة في `BUILD_SYSTEM_REMOVAL.md` |
| بين Chromium | **158.0.8127.89** @ `1de57fa19722fa6d6841d4f596c394d015580656` |
| بين V8 | **15.8.62.31** — لا يطابق بين Ultra المُثبت والمُختبر (**16.0.137** @ `3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c` — التوافق الإلزامي مع DEPS Chromium الجذر @`44de5024…`) |
| حالة `third_party/blink/renderer` | موجودة لكنها جزء من شجرة **بلا نظام بناء**؛ بناء Blink من هنا مستحيل كما هي (لا DEPS، لا GN، لا codegen ما قبل البناء) |
| النسخة المحلية | sparse-checkout على `icu/` فقط؛ working tree يحوي **تغييرات Phase 1 غير محفوظة من المستخدم** (4,795 ملف تغيير — 4,162,223 حذف سطر في `icu/source/data/**` + تعديل `icu/scripts/make_data_assembly.py` و`icu/source/common/rbbicst.pl` و…) — **تُركت كما هي دون مسح أو تعديل** (قيد المهمة) |

**القرار (مُبرَّر بالدليل، لا بتقدير):** لا يمكن بناء Blink تجاريًا موثوقًا من `my-web-renderer` — ليس بسبب موارد، بل لأن الشجرة غير قابلة للبناء إنتاجيًا (نظام البناء أُزيل) وبينّها V8 لا يطابق بين Ultra المُختبر. المسار الوحيد الذي يحترم قيد «Blink↔V8 برؤوس واحدة = DEPS الجذر» هو `gclient sync` لـ **Chromium @44de5024** مع بين V8 `3cf8db6c` — أي ما يطبّقه `.github/workflows/ultra-engine.yml` `build-blink` على runner موثّق. `my-web-renderer` يبقى مصدرًا مرجعيًا (بنية Embedder عبر `content/public` + `app://` — يُستفاد منه في L4/L5) ولا يُعتمد كشجرة بناء.

**تنبيه ملكية:** لأن البين الفعلي في ذلك المستودع مختلف، أي قرار بالبناء حرفيًا من `my-web-renderer` يستلزم إما (أ) إعادة إنشاء منظومة بناء Chromium كاملة داخله (غير مقاسة، غير موثّقة الخطوات) **وإمّا** (ب) تغيير بين Ultra المعتمد إلى 158/1de57fa1 وإعادة بناء V8 كله — قرار للمالك، لا يُتخذ هنا.

### 27.2) الموارد المحلية (Phase A) — لا بناء محلي ممكن (بالأدلة)

| المورد | المطلوب لـ Blink | الفعلي هنا | القرار |
|---|---|---|---|
| CPU | ≥8 | 2 | ✗ |
| RAM | ≥30 GB | ~1.9 GB | ✗ |
| القرص | ≥110 GB حر | ~6 GB (5.5 بعد أدوات هذه الجولة) | ✗ |
| الأدوات | git/ninja/python3/curl | متوفرة ✔ | — |
| `gh` CLI | للتشغيل من الطرفية | **غير مثبت** (`which gh hub git-lfs` فارغ) | لا يمكن dispatch/مراقبة Actions من هنا |

أُنشئت الأداة `tools/engine/preflight.sh` (v8/blink/sdk) — على هذه البيئة تخرج **FAIL** لـBlink (2<8 CPU، 1<30 GB، 6<110 GB) بنفس الرسالة الحاسمة؛ على GitHub-hosted ستخرج FAIL لـBlink أيضًا (موارد غير كافية) — وهذا هو السلوك المطلوب: لا بناء مُdoomed، فقط إيقاف مبكر برسالة واضحة.

### 27.3) ما اكتمل فعليًا هذه الجولة (لا يحتاج runner)

1. **`tools/engine/preflight.sh`** — حارس موارد قابل لإعادة الاستخدام (yخرج 0/1 مع `PREFLIGHT-RESULT=PASS|FAIL` ورسالة السبب)؛ رُبط في الـ workflow للـ V8 وBlink.
2. **حزمة Ultra Web Engine SDK الحقيقية + متحققها** — أُنشأ وصُرّف ونُفّذ:
   - `tools/sdk/pack_engine_sdk.py` — يحزّم V8 monolith + `icudtl.dat` + `libultra_v8core.a` + `include/ultra_v8_c.h` + `tools/d8` + التراخيص، مع MANIFEST.json (بين V8 + حالة Blink الصريحة) وSHA256SUMS.txt وقراءته مجمّعة بدون depot_tools/GN عند الاستهلاك.
   - `tools/sdk/verify_sdk_artifact.py` — تحقق إلزامي: sha256 للtarball، بنية MANIFEST، تطابق كل ملف، LICENSES غير فارغة، رواسب نظيفة؛ يخرج 1 عند أي فشل.
   - **الناتج الحقيقي:** `build/engine-sdk-dist/ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` — **48,094,917 بايت**، sha256 `d8daca6e552f3fb0273e3f959fda8a6c9881226c5cb949122c206ade4172496a`؛ `blink.status=NOT_BUILT` (صراحةً — لم يُدعَ أي شيء آخر)؛ `VERIFY-ENGINE-SDK-RESULT=PASS`؛ اختبار تشويه متعمد (بايت 100 من الـ tarball) → **FAIL** كما يجب.
3. **`tools/engine/build_l1_audit.sh`** — بناء حتمي لـ l1_audit بالclang الهرميتيكي (أُعيد بناءه ونُفّذ: **24/24 PASS** مرة أخرى — `=== L1-AUDIT-SUMMARY passed=24 failed=0 ===`).
4. **`.github/workflows/ultra-engine.yml` صار جاهزًا كاملاً** (لم يُنفَّذ بعد على GitHub — لا يوجد push من هنا):
   - مدخلات `build_v8` / `build_sdk` / `run_tests` / `build_blink` (choice, افتراضيات true/true/true/false)؛
   - وظائف: `build-v8-linux-x64` (تتسلسل V8 → نواة Ultra → v8_js_tests + l1_audit → حزم/تحقق Engine SDK → رفع artifact `ultra-engine-sdk-linux-x64`)، `blink-prepare-audit`، `build-blink` (يدوية، self-hosted `engine-linux-x64`، 720 دقيقة)؛
   - **preflight إلزامي** في بداية كل وظيفة (لا بناء مُdoomed)؛
   - **ccache** مشحون في كلتا الوظيفتين بمفتاح `Chromium/V8 pin + hash(blink-build-lock.json) + x64 + Linux` مع تعليق صريح: الكاش تسريع فقط — إثبات الصحة هو rev-parse + d8 + sha256؛
   - `permissions: contents: read` + `concurrency` بلا إلغاء تلقائي؛
   - مسارات push موسّعة (`tools/sdk/**`, `v8_ultra/**`)؛
   - YAML تحقق آلي (`yaml.safe_load`) ناجح — jobs: build-v8-linux-x64 / blink-prepare-audit / build-blink.
5. **V8 أُعيد التحقق هذه الجولة:** `v8_js_tests` PASS؛ UBuild يظل 9/9 (لم تتغير الشجرة)؛ l1_audit 24/24 (أعلاه).
6. **ICU** يظل `78.2` — لم يُمس (قيد المهمة).

### 27.4) ما لا يزال BLOCKED ولماذا (بلا مواربة)

| البند | الحالة | السبب الخارجي الوحيد |
|---|---|---|
| L2 hello-html في نافذة Native + ReadbackRGB24 | **BLOCKED** | لا يملك هذا المضيف قدرة بناء Blink؛ `build-blink` يتطلب runner `engine-linux-x64` بموارد موثقة أو إذن صريح بrunner أكبر من المستخدم؛ `my-web-renderer` غير قابل للبناء كما هو |
| قياس startup/RAM/CPU/GPU لـBlink | **BLOCKED** | نفس السبب |
| بسته UltraPack نهائية | **BLOCKED** | يعتمد L2+L5 |
| React/Vue Production | **BLOCKED** | يعتمد L2 |
| تنفيذ أول تشغيل فعلي للـ workflow على GitHub | **BLOCKED** | لا `gh` ولا push مصرح؛ المالك يجب أن يدفع `.github/workflows/ultra-engine.yml` ويسجّل الـ runner ثم يفعّل `build_blink=true` |
| تثبيت `my-web-renderer` كقاعدة بناء | **مرفوض بالأدلة** (§27.1) | شجرته بلا نظام بناء؛ بينّ V8 مختلف |

### 27.5) الإجراء الخارجي الوحيد المطلوب لفك الحظر (لا غيره)

1. المالك يدفع (أو يدفع الفرع المحلي) `.github/workflows/ultra-engine.yml` + `tools/engine/*` + `tools/sdk/*` + المصدر المعني إلى مستودع قابل للدفع (ultra-framework غير git حاليًا؛ my-web-renderer متاح لكنه غير مناسب كشجرة بناء — يمكن أن يحمل الـ workflow فقط كملف توثيقي لا يبني منه شيء).
2. يسجّل runner ذاتي الاستضافة باسم `engine-linux-x64` بمواصفات ≥8 vCPU / ≥30 GB RAM / ≥110 GB قرص حر، على إصدار Ubuntu 22.04/24.04 x86_64 مع sudo.
3. يشغّل `ultra-engine` من تبويب Actions بـ`workflow_dispatch` مع `build_blink=true` (و`build_sdk=true`, `run_tests=true`) — البناء الأول يستغرق ساعات (خط 12+ ساعة متوقع) ويجب مراقبته وتسجيل Hashes الناتجة في `docs/ENGINE-MANIFEST.md`.
4. بعد أخضر الـ build: نشر `ultra-engine-sdk-linux-x64` كـ GitHub Release (أو artifact) — مستهلكوه لا يحتاجون GN/Ninja/depot_tools.

حتى يحدث ذلك حرفيًا، التقرير **لا** يقرّ بوجود Blink خارج الشجرة، وL0–L7 تبقى كما في §25.

---

## ملحق 2026-11-29 — إطلاق Ultra Framework على GitHub (الجولة السابعة)

### ما أُنجز
- **مستودع خاص** أُنشئ ودُفع: `https://github.com/dopa851397-jpg/ultra-framework` (branch `main`؛ آخر commit حتى هذه اللحظة `80ec28d`). الالتزامات الـ 12 موضحة في سجل git؛ كلها بأدلة مراجعة قبل الدفع.
- **`ultra-compat` أخضر بالكامل** (run `46285080622` وسابقه `46264275736`): بناء كل الوحدات الذاتية + ultra_window + 7 مجموعات اختبار + **بوابة MSV على ubuntu:20.04/GCC 10 خضراء** (بعد إصلاحات time.hpp، AppContext aggregate braces، `-std=c++2a` لـ gcc<11، exec bits لسكربتات التدقيق).
- **`ultra-engine` يعمل حقيقيًا على GitHub لأول مرة**:
  - GN صُحّح: كان `5471d517…` (انحراف غير موثق يستلزم `<expected>` ويفشل مع clang الصورة) → الآن **`e533b5925fb64725220b7fcb25f226733ce2424f` = `gn_version` في DEPS الجذر بالضبط**، ويُبنى بمترجم `llvm-build` المثبَّت عبر DEPS (clang 24).
  - `libglib2.0-dev` + `pkg-config` أُضيفا (gn gen يتطلب `glib-2.0` عبر `//build/config/linux:compiler`).
  - clang الصورة (18) لا يجمع الإصدار المطلوب — لهذا يُبنى GN بمترجم pin DEPS.
  - إصلاح مسار: `out/Release/obj/libv8_monolith.a` (كان يفحص الجذر — V8 بُني كاملًا `[2307/2307]` ينجح ثم أفشلته علة المسار في run `46264034119`؛ `V8 version 16.0.137` مطبوعة).
  - l1_audit: `[module-eval]` استخدم `/home/user` حرفيًا — استُبدل بـ `std::filesystem::current_path()` (`80ec28d`). قبل الإصلاح: 23/24 PASS على CI الحقيقي؛ محليًا 24/24 (المجلد موجود هنا).
- **SDK**: لم تُعَد حزمتها — artifact الحالي (sha256 `d8daca6e…`) سليم بنقطة زمنية سابقة؛ **blink.status=NOT_BUILT** كما يجب. لا repack بـ `--require-blink` الآن.
- **fail-fast مثبت**: run `46264449308` (`build_v8=false`, `build_blink=true`) → build-v8 skipped، build-blink skipped، blink-prepare-audit success — Blink لا يبدأ بدون V8 أخضر في نفس الـ run.

### الأدلة الرقمية
| Run | الحدث | النتيجة |
|---|---|---|
| 46262351250 | push 184ae1c | فشل GN (clang 18 + pin خاطئ) |
| 46262351266 | push 184ae1c | ultra-compat فشل (time.hpp + MSV c++20) |
| 46262524687 | push 2d7177d | ultra-compat: MSV + AppContext |
| 46262764985 | push 1d6977c | ultra-compat: audit exit 126 / wayland |
| 46263117771/72 | push a2897a4 | MSV جُمّعت البناء ✅ / ultra-engine فشل gn gen (glib) |
| 46263281052/71 | push 3ce2dbb | ultra-compat: wayland ptr listener أعِيد بناؤه ثم Pack/SBOM فشل (ultra_window لم تُبنَ) / ultra-engine: gn gen فشل |
| 46263469376 | push 4b8526d | ultra-compat: Pack — quota artifacts (build/test/MSV كلها نجحت قبل الفشل) |
| 46263631129 | push a90e09c | ultra-compat: compat-report فشل (quota) — build/tests ✅ |
| 46263827436 | push 406f9d2 | build/tests ✅، MSV ✅، compat-report فشل (quota) → أُعيدت الحصص المتبقية بصمت وبقيت البوابة خضراء. |
| 46263827474 | push 406f9d2 | ultra-engine: فشل gn gen (بلا glib fix) |
| 46264032958 | push 7c618b7 | ultra-compat: «workflow file issue» (مفتاح continue-on-error مكرر) → أُزيل في 304ad2f |
| 46264034119 | push 7c618b7 | **V8 [2307/2307] بُني بنجاح**؛ فشل فحص obj/؛ d8 smoke لم تُنفذ في ذلك التشغيل |
| 46264275736 | push 304ad2f | **ultra-compat أخضر بالكامل** ✅ |
| 46264449308 | workflow_dispatch (v8=false, blink=true) | success — blink skipped (fail-fast) ✅ |
| 46271356747 | push ace039e | كل المراحل حتى engine checks خضراء؛ l1_audit 23/24 (FAIL module-eval) |
| 46271356782 | push ace039e | ultra-compat أخضر ✅ |
| 46285080622 | push 80ec28d | **ultra-compat أخضر بالكامل** ✅ |
| 46285080612 | push 80ec28d | ultra-engine — يعيد بناء المحرك (انظر السجل عند الاكتمال) |

### ما لم يتغير (ممنوع الادعاء)
- **Blink BLOCKED**: لا runner `engine-linux-x64` (API: `total_count=0`)، ومضيف التطوير غير كافٍ.
- **L2–L7 كلها BLOCKED**؛ لا DOM/CSS/Readback مُثبت حتى الآن؛ **لا React ولا Vue** — أي ادعاء بدعمهما باطل.
- l1_audit لم تصل إلى 24/24 على GitHub بعد (23/24 ثم الإصلاح)؛ محليًا 24/24.
- hello-ultra لم تُشغَّل على CI (لا مرآة my-web-renderer هناك — job يبقى skipped بتصميم).
- Windows/macOS ما زالا B9؛ T3 ما زال B5؛ GPU/Tauri غير مقاسة.

### الحصص والمُنشآت الخارجية
- حصة **artifacts/cache على مستوى الحساب مستنفدة** (API: 0 artifacts في الريبوين؛ كل الرفع `continue-on-error` والدليل يُطبع في السجل). ccache بارد عمليًا على CI → كل إعادة بناء ~2–2.5 ساعة. الإجراء: انتظار 6–12 ساعة أو حذف artifacts قديمة (المالك فقط) أو ترقية الخطة (إذن صريح فقط).
- `my-web-renderer` لم يُمسّ: 4,795 ملفًا معتّلًا قبل وبعد (4,792 حذف + 3 معدّل) — تحقق مكرر.
- الـ PAT كامل الصلاحيات الذي شاركه المالك: **يُبطل فور انتهاء المهام** (المالك يفعل ذلك؛ أنا لا أستطيع ولا يجب أن أفعل).
