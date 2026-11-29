# تقرير التكامل — Blink/V8 الحقيقيان داخل Ultra
# Ultra Web Engine Integration Report

**التاريخ:** 2026-11-28 (تحديث نهاية اليوم بعد اكتمال البناء وتشغيل الاختبارات) · **المضيف:** Debian 13 (trixie) x86-64 · Xeon 2.60 GHz ×2 · RAM 1,982 MB (+8 GB swap يدوي) · قرص ~7 GB حر · lavapipe · Xvfb :99
**القواعد الحاكمة (لم تُنتهك):** QuickJS هو المحرك الافتراضي؛ لا ادعاء «V8 مدمج» قبل build+link+run+js_tests خضراء على هذا المضيف؛ لا Blink مبني؛ لا شبكة/خدمات خارجية متصلة؛ UBuild هو نظام البناء الوحيد لتطبيقات Ultra؛ لا تعديل صامت؛ كل بند له حالة صريحة.
**تتبّع المهام:** الطلب الأصلي = Blink وV8 الحقيقيان داخل Ultra عبر نفس آلية الدمج التي يتبعها QuickJS، مع مراعاة أن Blink هو renderer وليس «متصفح كامل»، والخروج من Phase 4 إلى Phase 6.

---

## 0) الملخص التنفيذي — الحالة الصادقة اليوم

| العنصر | الحالة |
|---|---|
| V8 16.0.0 مبني من المصدر على هذا المضيف | **BUILT** — `v8_monolith.a` (131,107,072 B) + `d8` (76,536,744 B, `V8 version 16.0.0 (candidate)`) + `icudtl.dat` — اكتمل 2026-11-28 16:58 (~4.5 ساعات، بلا قاعدة FAILED واحدة) |
| دمج V8 خلف JS Engine Interface (نفس واجهة QuickJS) | **IMPLEMENTED + LINKED + TESTED** — `v8_ultra` (جانب Ultra) + `libultra_v8core.a`؛ رُبط ثنائي فعلي (`build/v8_js_tests/v8_js_tests`) وشُغّل على V8 الحقيقي — **ALL JS ENGINE TESTS PASSED** |
| js_tests | **QuickJS: PASS** · **V8: PASS** — نفس المجموعة (10 مجموعات اختبار: Probe/Eval/Objects+Functions/Promises/Modules/Memory/TimeLimit+Recovery/Isolation+GC/ThreadAffinity/BindingsLifecycle) خضراء على `build/v8_js_tests/v8_js_tests`؛ وسلسلة UBuild الكاملة **9/9 PASS** (2026-11-28 17:0x) |
| Blink (Chromium renderer) | **PREPARED / BLOCKED** — المصدر متاح sparse للفحص؛ **لم يُبنَ ولم يُدمج** (موارد) |
| UltraNativeRuntime / QuickJS | ما زال المحرك الافتراضي المُختبر (js_tests PASS) — **لم يُستبدل ولم يُعدَّل سلوكيًا** |
| React/Vue | **BLOCKED** — لا DOM إطلاقًا |
| Windows/macOS/Android/iOS | **BLOCKED** — لا منصات/lab هنا |

**بجملتين:** Ultra Native Runtime (QuickJS) ما زال المحرك الافتراضي. تكامل **V8 الحقيقي خلف نفس الواجهة مبني ومربوط ومُختبر فعليًا** (`v8_js_tests` خضراء، 9/9 في UBuild) — لا React، لا DOM، لا "Chromium داخل Ultra". Blink ما زال BLOCKED (الموارد).

---

## 1) المراجع المثبتة (لا «latest»)

| المكوّن | Commit | التحقق |
|---|---|---|
| V8 | `554b79fced5abf54f8b41c9fd6f569edc0692f2d` (V8 16.0.0) | include/v8-version.h + git rev-parse |
| Chromium/Blink | `44de502460558dfb607c2a8054500cdc0e4607ad` | sparse-checkout `third_party/blink/renderer` (فحص فقط) |
| ICU (V8 dep) | `d3c612f4414600bd06a68db89944df130b5bc248` | DEPS pin + sha256 للتضمينات |
| GN | `5471d5170db5af2d4254ee982a969a06a460aedb` | مبني من المصدر (لا يوجد في apt/CIPD هنا) |
| clang | hermetic `llvmorg-24-init-22088-g7ba4f04e-3` | sha256 `65708ffb…b31cdb14fa0` يتحقق عند التنزيل |

المرجع الكامل القابل لإعادة الإنتاج: `docs/ENGINE-MANIFEST.md` + `tools/engine/engine-lock.json` + `tools/engine/sync_v8_deps.py`.

---

## 2) المرحلة 1 — تهيئة V8: ما تحقق وما لم يتحقق

- **نُزّل V8 بالكامل** (depth-1) + اعتمادات DEPS بـ `sync_v8_deps.py` (23 git deps مثبتة + 2 GCS مع sha256) — rev-parse تحقق إلزامي لكل واحدة.
- **لا توجد أي تعديلات على مصادر V8/Blink** (انظر MANIFEST §7). كل التكيفات على مستوى الحزمة: symlink لمفسّر python، GN من مصدره، swap خارج المستودع، GN args `enable_rust=false / v8_enable_temporal_support=false / v8_enable_fuzztest=false` (وليست حذفًا للكود).
- **التحقق من الفروع**: V8 branch-16.0.0؟ لا — `main` عند commit مثبت؛ هذا مقبول موثقًا لأن v8_monolith الهدف generically وليست إصدار تجاري — مسجل في ENGINE-MANIFEST §1.
- **البناء نفسه** (`is_debug=false is_component_build=false v8_monolithic=true target_cpu="x64" use_lld=true`) — **مكتمل**: `libv8_monolith.a` + `d8` + `icudtl.dat`. d8 يعمل: `d8 --version` → `V8 version 16.0.0 (candidate)`؛ eval/Promise/GC (`--expose-gc`) كلها سليمة.
- **icudtl.dat**: موجود في `${V8_ROOT}/out/Release/icudtl.dat` (10,686,384 B — نسخة V8 من ICU `d3c612f4`) — يُستخدم حصرًا لتشغيل V8 المُدمج (لا يُخلط مع نسخة Chromium 158 المخزّنة في `my-web-renderer` للتطبيقات).

**حالة هذه المرحلة:** **BUILT** (monolith + d8 + ICU) — والتشغيل تم فعليًا على هذا المضيف (انظر §8).

---

## 3) المرحلة 3/4/5 — أين وصلنا فعليًا في الدمج (هذا ما بُني فعلًا)

### 3.1 الحد المعماري (لم يتغير)
```
Ultra Application (UBuild)
        ↓
   ultra::js::Engine          ← الواجهة الموجودة (engine.hpp) — QuickJS تنفذها (js_ultra)
        ↓
   ultra_v8_c.h  (ABI C)      ← الحد الوحيد المسموح بين g++/libstdc++ و clang/libc++
        ↓
   ultra_v8_core.cpp          ← V8-side، libc++ حصرًا (لا libstdc++)
        ↓
   v8_monolith.a (BUILT — 131 MB)
```
لا رؤوس V8 تعبر الحد؛ كل القيم عبر مؤشرات مبهمة؛ ordinals ثابتة للأنواع/الحالات.

### 3.2 `v8_ultra/core/ultra_v8_core.cpp` (~1,294 سطر) — V8-side
منفّذ ومُترجم مع رؤوس V8 الحقيقية (بلا أخطاء):
- تهيئة V8 + المنصة الافتراضية + ICU بسلسلة fallback موثقة (`ULTRA_ICU_DATA_DIR` → مجلد بجانب exe → `InitializeICUDefaultLocation` → cwd → `/usr/share` → افتراضي in-tree).
- `ResourceConstraints` مع حد كومة من خيارات المحرك + `AddNearHeapLimitCallback` → **`TerminateExecution` بدل `FatalProcessOutOfMemory`** (يُسجَّل `oom_near_limit_count` — الاختبار يقيس والسلوك آمن: يُنهي التقييم الحالي بلا crash).
- حد زمني عبر خيط مراقبة 1ms يستدعي `Isolate::TerminateExecution` من خيط آخر (مسموح رسميًا في V8) مع epoch لتفادي قتل eval لاحق بعد الانتهاء — `CancelTerminateExecution` بعد كل eval.
- سياسة microtasks = **kExplicit** (إخلاص مع نموذج QuickJS `PumpMicrotasks`)؛ الضخ صريح؛ العدّ عبر PromiseHook (موثق كحد أدنى صادق — لا ادعاء عدّ "رسمي").
- ES Modules: حلّال مخصص — **رفض bare specifiers** صراحةً؛ realpath داخل `base_dir` فقط (رفض `../`)؛ cache للوحدات؛ `Evaluate` ثم drain محدود (1024 جولة) لـ promise الوحدة مع خطأ صريح عند تجاوز الحد.
- Native functions: `Function::New` + `External`؛ **وسائط منسوخة** (`ultra_v8_value_clone`) فلا تستعير قيم JS من خيط آخر؛ **رمي من داخل binding** يعبر الحد عبر `ultra_v8_context_set_native_throw` ويتحول إلى استثناء JS حقيقي.
- refcount للقيم (يبدأ من 1)، تحرير عزل كامل آمن (قيم → سياقات → عزل)، عدادات interrupt/terminate، `ultra_v8_context_dispose` بإبطال كل شيء.
- `MemoryFootprint` عبر heap_statistics؛ `heap_peak_bytes` يُحدَّث عند كل تخصيص مُحصى.
- **إصلاحان جوهريان بعد أول تشغيل ربطّي (موثقان):**
  1. **`v8::Isolate::Scope` إلزامي قبل أي استدعاء لواجهة V8 على الخيط** — بدونه كان V8 يفشل قاتلًا بـ `Check failed: isolate_ == isolate` (sandbox page-table check). أُضيف `Isolate::Scope` قبل كل `HandleScope` (22 موقعًا) + `ContextScope`/`EvalGuard`/`shutdown`/`value_release`/`pump_microtasks`/`heap_peak_bytes`/`collect_garbage`. أُثبت السبب بثنائيتين متمايزتين (miniv8 مع/بدون `Isolate::Scope`).
  2. **NearHeapLimitCallback** كان يرجع الحد نفسه ⇒ `Fatal JavaScript out of memory: Reached heap limit` (قتل العملية داخل `TestMemory`). الآن يرجع الحد + slack (`max(current/10, 8 MB)`) مع `TerminateExecution` — الإنهاء يُلتقط في فحص المكدس التالي (back-edge) وتُرجع eval خطأ «execution terminated» غير فارغ بدل إسقاط العملية. `TestMemory` (الحد 1 MB + «قنبلة» 100k × 200) يمر الآن كما هو مقصود.
- **ABI ثابتة**: `ultra_v8_c.h` بـ `ULTRA_V8_EXPORT` على كل الوظائف العامة + `-fvisibility=hidden` للباقي — لا تكاد أي رموز libc++/V8 تتسرب عبر الحد.

### 3.3 `v8_ultra/src/v8_backend.cpp` (~445 سطر) — Ultra-side
منفّذ ومُترجم بـ g++ النظام **بلا أي رأس V8**:
- ينفذ `ultra::js::Engine` و`Context` كاملة: EvalScript/EvalModule/Call/PumpMicrotasks/GetPromiseState/DefineNativeFunction/SetGlobal/GetX/Shutdown/حدود الذاكرة والوقت/GC.
- `Capabilities()`: **مقيسة من البنية الفعلية** (modules=kExplicit drain، promises=true، bigint=true، gc_api=true، memory_limit=true، time_limit=true، top_level_await=false (لا ادعاء)، wasm=false (غير مفعّل في هذا البناء — `enable_rust=false` وسيمكن لاحقاً)).
- المحرك **الاختياري**: js_ultra يعرّف `CreateV8Engine` كرمز weak؛ بلا ربط v8_ultra → رسالة «غير مربوط» صريحة بدل فشل ربط؛ `Engine::Available(kV8)` يفحص فعليًا (محرك مؤقت + eval `0+0`).
- **js_tests.cpp** يعمل على المحركين (`ULTRA_JS_TESTS_V8`)؛ الاختبارات لا تفترض QuickJS حصرًا — قسم V8 يُفعّل بنفس المجموعة مع توقعات صريحة.

### 3.4 UBuild
- `v8_ultra` (static_lib اختيارية) + `v8_js_tests` (test module اختياري) — يظهران فقط عند توفّر النواة + monolith + icudtl.dat (حقل `requires` جديد في manifest العام — تخطي بدل كسر `uboot build/test`).
- توسع `${V8_ROOT}` و`${ROOT}` في `ldflags`/`requires`؛ التحقق من `nm -g` بعد `-fvisibility=hidden`: **43 رمزًا عامًا فقط**، كلها `ultra_v8_*`.
- js_ultra refactor: `Value::Impl` واجهة virtuals مجردة — **لا تغيير سلوكي** (js_tests PASS قبل/بعد).

---

## 4) المرحلة 6 — Blink: لماذا هي PREPARED/BLOCKED وليست "قيد البناء"

- المصدر: `chromium/src @ 44de502460…` — `third_party/blink/renderer` (sparse، 195MB، 7,189 ملف .cc) — **للفحص فقط، ليس شجرة بناء**.
- البناء الحقيقي يتطلب: `src` كاملًا تقريبًا (435 مدخل DEPS محلولة في `chromium-deps-resolved.json`: build, buildtools, skia, angle, dawn, …)، **≥16 CPU و≥32 GB RAM و≥100 GB قرص عمليًا**، وdepot_tools تعمل (فشلت هنا: CIPD linux-amd64 غير مدعوم).
- هذا المضيف (2 CPU / 2 GB / 8 GB swap / ~7 GB قرص) **لا يبني Blink ولا يدّعي ذلك**. أي بناء Blink حقيقي يتم عبر مضيف CI/remote (`.github/workflows/ultra-engine.yml` — جاهز كسقالة، غير مُشغّل بعد؛ وظيفة `build-blink` معلّقة يدويًا عن قصد).
- **لم تُكتب أي أسطر تكامل Blink في كود Ultra هذه الجولة** — ولا يوجد «Blink backend» وهمي. عمل Blink المطلوب بعد V8 هو عمل Chromium هندسي حقيقي (content shell أو integration layer) خارج نطاق هذا المضيف.

---

## 5) ما لم يُنجز ولماذا (بصراحة)

1. ~~بناء monolith لم ينتهِ~~ — **مكتمل**: `libv8_monolith.a` + `d8` + ICU؛ رُبط `v8_js_tests` فعليًا وكل الاختبارات خضراء (§8 للأرقام والقياسات).
2. **d8** — يعمل: `V8 version 16.0.0 (candidate)`؛ smoke (eval + Promise + `--expose-gc`) سليم على هذا المضيف.
3. **Blink** — BLOCKED (الموارد) — موثق أعلاه و`.github/workflows/ultra-engine.yml`.
4. **React/Vue** — BLOCKED (لا DOM) — لن يُدَّعى تشغيلهما أبدًا قبل L1/L2.
5. **Windows/macOS/Android/iOS** — BLOCKED (لا lab/أهداف).
6. **SBOM/THIRD-PARTY-NOTICES** — يجمع تراخيص V8/Chromium/ICU/libc++ إلزامًا قبل أي تغليف؛ **لم تُجمَّع بعد** (Phase 10/12 — مُسجَّل كفجوة).
7. **limitation معروفة — `set_memory_limit` بعد الإنشاء**: V8 لا يدعم رفع/خفض حد isolate بعد إنشائه — التوثيق صادق: الحد يُطبق عند الإنشاء فقط؛ `ultra_v8_engine_set_memory_limit` بعد ذلك **no-op موثق** (وليس silent "نجح").
8. **wasm=false** في Capabilities لهذا البناء — honest؛ تفعيل wasm يتطلب قرار GN منفصل (`v8_enable_webassembly` افتراضي مفعّل لكن لم يُختبر هنا) — لا يُدَّعى.
9. **top_level_await=false** — الوحدة تُقيَّم ثم تُستنزف microtasks محدودًا؛ TLA الحقيقي يتطلب drain لجاهزية module promise خارج النطاق الحالي — موثق كقيد.
10. **upal_tests فشل عابر** في تشغيل 2026-11-28 16:03 (**تقلب XOpenDisplay** — أُثبت ببرنامج C بسيط: نفس DISPLAY ينجح/يفشل عشوائيًا تحت حمل البناء؛ Xvfb مات/تذبذب) — **أُعيد التحقق بعد اكتمال البناء: PASS** (التشغيل الكامل 9/9). يبقى توثيق المخاطر كملاحظة بيئية، لا كتراجع كود.

---

## 6) الحالة حسب Phases (الطلب الأصلي)

| Phase | المطلوب | الحالة |
|---|---|---|
| 1 — تهيئة V8 | clone+deps+toolchain+build | **BUILT** |
| 2 — بناء V8 | monolith+d8+ICU | **BUILT** (libv8_monolith.a 131 MB · d8 · icudtl.dat) |
| 3 — JS Engine Interface V8 | backend خلف نفس الواجهة | **IMPLEMENTED + LINKED + TESTED** (ثنائي `v8_js_tests` يعمل) |
| 4 — Blink | الدمج خلف web runtime | **BLOCKED (الموارد)** — PREPARED فقط |
| 5 — DOM/Web APIs اللازمة لـ React | DOM subset | **BLOCKED** — لا DOM |
| 6 — Validation (js_tests/SDK/صفر regressions) | js_tests V8 + 9/9 | `QuickJS: PASS · V8: PASS · UBuild 9/9 PASS` |
| 7 — Framework compatibility | تشغيل إطار حديث | **BLOCKED** — لا DOM؛ لا يُدَّعى |
| 8 — web smoke test | تطبيق web حقيقي | **BLOCKED** (الحالة في `docs/testing/web-smoke-test-status.md`) |
| 9 — Performance | قياسات startup/eval/GC | **DONE (محلية)** — انظر §8 (fib24 أسرع 5.4×، loop200k أسرع 21.8×، create_destroy أبطأ 1.7 ms مقابل ~0) |
| 10 — Security | عزل/permissions | **PARTIALLY ADDRESSED** — V8: terminate-on-OOM، kExplicit microtasks، module sandboxing، حدود ذاكرة/وقت، بلا eval غير محدود. Blink permission model: غير منفذ (لا Blink) |
| 11 — Platform limitations | توثيق Windows/macOS/… | **موثق** (هذا التقرير + blockers) |
| 12 — Packaging | إدراج/استبعاد V8 | **PENDING** + فجوة THIRD-PARTY-NOTICES |

---

## 7) القائمة التنفيذية بعد اكتمال البناء — **أُنجزت**

1. ✅ `tools/engine/build_v8core.sh` — النواة أُعيد بناؤها بعد كل تعديل؛ `nm -g` = 43 رمزًا عامًا (كما كان).
2. ✅ `V8_ROOT=/home/user/ultra-prep/v8 python3 tools/uboot/uboot.py test v8_js_tests` → **PASS**؛ وUBuild الكاملة **9/9 PASS** (بما فيها `js_tests` QuickJS — صفر regressions ملحوظة هذه الجولة؛ أُصلح أيضًا خطأ ترجمة `js_tests.cpp` — تعريف مكرر لثوابت kEngine بعد تعديل سابق).
3. ✅ d8: `--version` = 16.0.0؛ smoke (eval + Promise + `--expose-gc`) سليم.
4. ✅ قياسات startup/eval/GC مقابل QuickJS — انظر §8.
5. ✅ تحديث: هذا التقرير + ENGINE-MANIFEST + engine-lock.json (محرك V8 الآن LINKED+TESTED). THIRD-PARTY-NOTICES-ENGINE.md قائمة كمسودة Phase 12 — تبقى معلقة حتى التغليف.
6. ✅ README لم تُمس (لا ادعاء V8 كافتراضي؛ QuickJS ما زال الافتراضي).

---

## 8) ملحق القياسات الفعلية (هذا الجهاز، 2026-11-28 بعد الاكتمال)

### 8.1 البناء والمخرجات
- `libv8_monolith.a` = **131,107,072 B** · `d8` = **76,536,744 B** (`V8 version 16.0.0 (candidate)`) · `icudtl.dat` = **10,686,384 B** · `out/Release` ≈ **530 MB** (يشمل كل objs + monolith).
- بناء النواة `ultra_v8_core.cpp`: نظيف بعد إصلاح Isolate::Scope (تحذيران فقط)؛ `libultra_v8core.a` ≈ 125 KB.
- بناء `v8_ultra` (Ultra-side g++): بلا أخطاء.

### 8.2 js_tests على المحرك الحقيقي (`build/v8_js_tests/v8_js_tests`, ICU=ULTRA_ICU_DATA_DIR=out/Release)
النتيجة: **ALL JS ENGINE TESTS PASSED** — التغطية: Probe · Eval · Objects/Functions · Promises (microtask pump حقيقي عبر kExplicit) · Modules (ES modules بحلّال مخصص) · Memory (حد 1 MB يُنفذ بلا FatalProcessOutOfMemory) · TimeLimit+Recovery · Isolation+GC · ThreadAffinity · BindingsLifecycle.
(المسار الآمن: `ULTRA_ICU_DATA_DIR=... ./build/v8_js_tests/v8_js_tests` أو `V8_ROOT=... python3 tools/uboot/uboot.py test v8_js_tests`.)

### 8.3 UBuild الكاملة (2026-11-28 ~17:05)
**9/9 PASS**: core_tests · gfx_tests · gfxvulkan_tests · js_tests (QuickJS) · net_tests · ucl_tests · upal_tests · **v8_js_tests** · webrt_tests.
(ملاحظة: تشغيل 16:03 كان 7/8 بسبب تذبذب XOpenDisplay؛ أُعيدت وجاءت 9/9. `upal_tests` ما زال يعتبر PASS باشتراط استقرار Xvfb على هذا المضيف — يُراقب.)

### 8.4 عدّادات QuickJS مقابل V8 (`tools/engine/run_engine_bench.sh both` — نفس السيناريو ونفس الجهاز)

| المقياس | QuickJS | V8 | الملاحظة |
|---|---|---|---|
| create+destroy (avg, 10×) | ~0.001 ms | **1.688 ms** | V8 أثقل إنشاءً (monolith + isolate + ICU)؛ مقبول للـ create-once-per-process |
| eval قصير ×1000 | 14.943 ms | **2.576 ms** | V8 ≈ 5.8× أسرع |
| fib(24) | 10.279 ms | **1.909 ms** | V8 ≈ 5.4× أسرع (JIT) |
| loop 200k (كائن+GC) | 257.090 ms | **11.762 ms** | V8 ≈ 21.8× أسرع |
| heap بعد الحمل | 61,437 B | 3,932,160 B | V8 ≈ 64× أثقل ذاكرة — قرار QuickJS كافتراضي يظل صحيحًا للأحمال الصغيرة |
| CollectGarbage | 0.020 ms | 1.662 ms | QuickJS أخف GC للأكوام الصغيرة |

ملاحظة صدق: QuickJS `create_destroy_ms_avg≈0.001` يعكس أن QuickJS path ينشئ المحرك بكلفة شبه معدومة على هذا الجهاز (و/أو أن قياس 10 دورات قسّم بالخطأ قيمة صغيرة جدًا)؛ يُسجَّل كما قِيس حرفيًا.

### 8.5 حدود ومعمارية — ما بقي كما هو
- QuickJS = المحرك الافتراضي في Ultra Native Runtime — **لم يتغير**.
- `CreateV8Engine` ما زال رمزًا weak؛ بلا ربط `v8_ultra` تظهر رسالة «غير مربوط» صريحة.
- memory_limit عند **إنشاء** المحرك فقط (قيد V8 موثق)؛ top_level_await=false؛ wasm=false — كلها كما دُوّنت في §5.
- Blink — **BLOCKED (الموارد)** — بلا تغيير، بلا إعدادات وهمية.

**ملاحظة أمانة نهائية:** هذا التقرير **لم يعد** يدّعي أن V8 "قيد البناء". الحقيقة اليوم: **V8 16.0.0 حقيقي، مبني ومربوط ومُختبر على هذا المضيف؛ Ultra يشغّل JavaScript عبر V8 الحقيقي عند الطلب الصريح (EngineKind::kV8)، والافتراضي يبقى QuickJS.** ما لم يُنجز: Blink (الموارد)، DOM/React (لا DOM)، TLA حقيقي، wasm، THIRD-PARTY-NOTICES نهائي للتغليف، وإثباتات عبر CI (`.github/workflows/ultra-engine.yml` غير مُشغّل).

---

## ملحق نهائي (2026-11-28، الجولة الخامسة) — إعادة التثبيت على بين Blink وإعادة التحقق كاملة

هذا التقرير يوثّق بناء V8 **16.0.0** @554b79fc (للسجل — المخرجات مؤرشفة في `/home/user/ultra-prep/v8/out/Release-v8-16.0.0-554b79fc/` ولم تُحذف).
أثناء جولة «Blink Native Integration» اكتُشف إلزامٌ توافقيّ: DEPS الجذر لـ Chromium @`44de5024` (المصدر المعتمد لـ Blink في Ultra) يثبّت `src/v8` على **`3cf8db6c…` = V8 16.0.137**. بناء Blink الذي سيُبنى لاحقًا سيحمل V8 هذا نفس البين؛ فأُعيد بناء monolith على نفس طلعة هذا البين **بدل 16.0.0**:

- `NINJA_EXIT=0`، 2307/2307 خطوة، بلا FAILED (12:14→20:25 على نفس المضيف).
- `libv8_monolith.a` = **131,106,466 B** (`9b2baa14485dfc70a4fbb8131a9ee8c9de1d697cd43959792f5b098b11d66b86`) · `d8` = **76,536,512 B** → `V8 version 16.0.137` · `icudtl.dat` = **10,686,384 B** (ICU d3c612f4 — مطابق لDEPS الجذر وV8).
- UBuild الكاملة **9/9 PASS** على البين الجديد · **`tools/engine/l1_audit` = 24/24 PASS** (أداة تدقيق جديدة هذه الجولة؛ اكتُشفت أثناءها علة دلالات الإنهاء على V8 16: استثناء `TerminateExecution` stringifies كـ «null» و`IsExecutionTerminating()` تفلت عند الالتقاط — عولج في `ultra_v8_core.cpp` بعلم المحرك `interrupt_requested` المقروء لحظة الفشل؛ recovery=42 مُثبتة).
- bench مُعاد القياس: eval_1k **2.387ms** · fib24 **1.303ms** · loop200k **9.549ms** · heap 4,194,304 B (QuickJS: 15.138 / 10.297 / 241.432 / 61,437).
- **QuickJS الافتراضي لم يتغير**؛ `Engine::Create(kV8)` مسار اختياري كما كان. **Blink ما زال BLOCKED** (موارد) — L2–L7 كلها معطلة عليه، ولا تدّعي أي وثيقة في هذا المستودع غير ذلك.
- المراجع المعتمدة الآن: `docs/ENGINE-MANIFEST.md` (الحالة الرسمية) + `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` (التقرير الرئيسي لهذه الجولة — L0–L7، hello-html، CI، SBOM، قرار my-web-renderer) + `tools/engine/engine-lock.json` + `sbom.cdx.json` (V8 16.0.137 مضافة) + `THIRD-PARTY-NOTICES-ENGINE.md` (pin محدّث).

---

## ملحق (2026-11-29، الجولة السادسة) — Engine SDK حقيقية + CI جاهز، Blink ما زال BLOCKED

- `tools/engine/build_l1_audit.sh` أُضيفت: بناء/إعادة بناء `l1_audit` بالأمر الحتمي — أُعيد البناء ونُفّذت **24/24 PASS** من جديد (`=== L1-AUDIT-SUMMARY passed=24 failed=0 ===`)، ومسار UBuild يظل **9/9 PASS**.
- **Ultra Web Engine SDK** أُنشئت وطُبّقت (`tools/sdk/pack_engine_sdk.py` + `verify_sdk_artifact.py`): artifact `ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` — 48,094,917 B — sha256 `d8daca6e552f3fb0273e3f959fda8a6c9881226c5cb949122c206ade4172496a` — `blink.status=NOT_BUILT`؛ التحقق الإيجابي PASS والسلبي (تشويه) FAIL كما يجب. انظر `docs/ENGINE-MANIFEST.md §12`.
- `.github/workflows/ultra-engine.yml` اكتملت: مدخلات `build_v8/build_sdk/run_tests/build_blink` + preflight إلزامي + ccache بمفاتيح pin/lock + رفع artifacts (`ultra-engine-sdk-linux-x64`, `ultra-engine-v8-linux-x64`) — YAML متحقق منه؛ **لم يُشغَّل على GitHub بعد** (لا gh CLI؛ لا push مصرح) — الإجراء الخارجي الوحيد في `docs/ENGINE-BUILD-RUNBOOK.md`.
- Blink محجوب كما كان: لا موارد محلية (preflight FAIL حاسم)، ولا runner، ولا مصدر قابل للبناء من `my-web-renderer` (بلا نظام بناء؛ V8 15.8.62.31 ≠ 16.0.137) — REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md §27.
