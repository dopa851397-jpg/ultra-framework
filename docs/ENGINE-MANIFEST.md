# Ultra Web Engine — البيان القابل لإعادة الإنتاج (Reproducible Manifest)

> التاريخ: 2026-11-29 (تحديث الجولة السادسة) · الحالة: **V8 16.0.137 BUILT+TESTED (v8_monolith.a 131,106,466 B · d8 76,536,512 B · icudtl.dat 10,686,384 B)** على هذا المضيف؛ الدمج مربوط ومُختبر — **`v8_js_tests` PASS، UBuild 9/9 PASS، `l1_audit` 24/24 PASS، bench QuickJS↔V8 مُعاد القياس**؛ **blink: PREPARED/BLOCKED** (الموارد). QuickJS ما زال المحرك الافتراضي في Ultra. (البين السابق 16.0.0 @554b79fc مؤرشف في `out/Release-v8-16.0.0-554b79fc/`.)
> هذا البيان هو المرجع الوحيد لإعادة بناء المحرك. لا يُضاف إليه أي شيء إلا برقم commit/hash حقيقي.

## 1) المراجع المثبتة (لا «latest» أبدًا)

| المكوّن | المستودع | Commit | الملاحظات |
|---|---|---|---|
| V8 | https://chromium.googlesource.com/v8/v8 | `3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c` | V8 **16.0.137** (include/v8-version.h) — **نفس بين DEPS الجذر لـ Chromium @44de5024** |
| Chromium / Blink | https://chromium.googlesource.com/chromium/src | `44de502460558dfb607c2a8054500cdc0e4607ad` | Blink @44de5024 (2026-11-28)؛ `third_party/blink/renderer` |
| ICU (داخل V8) | https://chromium.googlesource.com/chromium/deps/icu.git | `d3c612f4414600bd06a68db89944df130b5bc248` | Unicode License v3 |

## 2) بيئة البناء المقاسة على هذا المضيف (الواقع، لا التخطيط)

- نظام التشغيل: Linux 6.1.189+ (e2b sandbox) x86_64 · Debian 13 (trixie) · glibc **2.41-12+deb13u5**
- المعالج: 2 × (model 106) · الذاكرة: **1,982 MB** (متاح ~800 MB) + **swap 8 GB (مضاف يدويًا عبر fallocate/mkswap)** · لا swap سابقًا
- القرص: /‏=25 GB (متاح ~18 GB عند البدء، ~7.7 GB أثناء البناء)
- **هذا المضيف لا يكفي رسميًا لبناء Blink** (يتطلب عمليًا ≥16 GB RAM و~100 GB قرص)؛ يكفي لـ V8 بصعوبة (2 CPU، بطيء).
- الأدوات: `gn` **غير متوفر في apt** → بُني من المصدر (انظر §4) · `ninja 1.12.1-1` (apt) · `python3 3.13.18` (نظام) · `clang 19.1.7` (apt، غير مستخدم للمحرك بعد توفر hermetic) · `lld-19` (apt، غير مستخدم بعد توفر lld المرافق)

## 3) Toolchain (حقيقة DEPS المعتمدة — ليست استبدالًا محليًا صامتًا)

| المكوّن | المصدر | القفل |
|---|---|---|
| clang 24.0.0git (llvmorg-24-init-22088-g7ba4f04e-3) | GCS `chromium-browser-clang/Linux_x64/clang-llvmorg-24-init-22088-g7ba4f04e-3.tar.xz` | **sha256 `65708ffb274d0666fbbdca62d16ed17e3e089cd617557807e03f2b31cdb14fa0`** · 59,684,908 B · مستخرج إلى `third_party/llvm-build/Release+Asserts` |
| llvm-libclang (للـ metagen) | GCS `chromium-browser-clang/Linux_x64/rust-libclang-277240238554297f93fa9ee3c7643dfa03ccbbb4-3-llvmorg-24-init-22088-g7ba4f04e.tar.xz` | **sha256 `86eeec674a2f94ae376abe1679a457740784dc12bf558ad4fc06813d06e42142`** · 23,168,352 B · مستخرج إلى `third_party/llvm-libclang` |
| GN | **e533b5925fb64725220b7fcb25f226733ce2424f** — مطابق `gn_version` في DEPS الجذر للـ V8 المثبَّت (كان 5471d517 في مسودة الإعداد الأولى — صُحِّح ليطابق DEPS)؛ مبني من المصدر بمترجم `llvm-build` المثبَّت عبر DEPS (clang 24) | نسخة GN الناتجة تطبع `0 (UNKNOWN)` (لأن `git describe` من قطع ضحلة يتطلب tag `initial-commit` + `--no-last-commit-position`) — **إصدار تجميلي مجهول، الوظيفة كاملة**؛ يُستبدل بـ CIPD `build/gn` الرسمي على مضيف CI |
| ninja | apt `ninja-build 1.12.1-1` | — |
| python | نظام 3.13.18 عبر symlink إلى `third_party/cpython3/host/bin/python3` | **انحراف موثق**: DEPS يثبّت cpython3 عبر CIPD (`infra/3pp/tools/cpython3/*`)؛ تعذّر جلب CIPD هنا، فربطنا مفسّر النظام. لا يؤثر على صحة مخرجات البناء لكنه يُسجَّل كانحراف |
| lld | مرافق لحزمة clang hermetic (`--version` متوافق مع GNU ld) | `use_lld=true` |
| sysroot | **`use_sysroot=false`** (glibc النظام 2.41) | **انحراف موثق** عن افتراضي Chromium (bullseye sysroot عبر GCS) — ثنائي V8 الناتج يتطلب glibc مماثل أو أحدث؛ للتوزيع عبر SDK يُعاد البناء على sysroot قياسي في CI أو يُوثَّق الحد الأدنى |

## 4) أوامر إعادة الإنتاج (حرفيًا)

```bash
# 1) V8 source
git init v8 && cd v8
git remote add origin https://chromium.googlesource.com/v8/v8
git fetch --depth 1 origin 3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c   # V8 16.0.137 — بين Chromium الجذر
git checkout --detach FETCH_HEAD

# 2) اعتمادات DEPS — عبر المزامن المكتوب لهذا الغرض (بلا gclient/depot_tools):
python3 tools/engine/sync_v8_deps.py --v8-dir /path/to/v8 --report v8-deps-report.json
#    → يستنسخ اعتمادات git المثبّتة بـ DEPS (مع rev-parse تحقق إلزامي)
#    → ينزّل اعتمادات GCS (clang hermetic + llvm-libclang) ويتحقق من sha256 من DEPS نفسها
#    → لا يشغّل أي hooks؛ gclient_args.gni مكتوب يدويًا (انظر §6)

# 3) GN من المصدر (بديل عن CIPD)
git clone https://gn.googlesource.com/gn gn-src && cd gn-src
git fetch --depth 1 origin tag initial-commit   # ليفي describe بوجوده
CXX=clang++ python3 build/gen.py --no-last-commit-position
ninja -C out gn
mkdir -p /path/to/v8/buildtools/linux64 && cp out/gn /path/to/v8/buildtools/linux64/gn   # tools/metagen يبحث هنا أولًا

# 4) توليد + بناء (من جذر v8)
export PATH="/path/to/gn-src/out:$PATH"
printf 'checkout_boringssl = false\ncheckout_src_internal = false\nandroid_ndk_version = "2@30.0.16248370"\n' > build/config/gclient_args.gni
mkdir -p third_party/cpython3/host/bin && ln -sfn "$(command -v python3)" third_party/cpython3/host/bin/python3
gn gen out/Release --args='is_debug=false is_component_build=false v8_monolithic=true symbol_level=0 target_cpu="x64" target_os="linux" use_sysroot=false use_siso=false v8_enable_i18n_support=true use_lld=true treat_warnings_as_errors=false enable_rust=false v8_enable_temporal_support=false v8_enable_fuzztest=false v8_use_external_startup_data=false'
ninja -C out/Release -j$(nproc) v8_monolith d8
```

## 5) اعتمادات V8 المثبّتة (من `v8-deps-report-3cf8db6c.json` بعد مزامنة 3cf8db6c)

Git (كلها من `DEPS` حرفيًا، مع rev-parse تحقق):
`build@f0af8264dc8a` · `buildtools@9810deffc0b8` · `third_party/abseil-cpp@0ae72b8d8f55` · `third_party/disarm/src@8770f6d6f0c6` · `third_party/dragonbox/src@beeeef91cf6f` · `third_party/fadec/src@c9f78f532b90` · `third_party/fast_float/src@517e6b8e0083` · `third_party/fp16/src@782eea126dc5` · `third_party/highway/src@2607d3b5b011` · `third_party/icu@d3c612f44146` · `third_party/jinja2@fde3c16799bd` · `third_party/partition_alloc@d74c139ba315` · `third_party/perfetto@76ca491635d2` · `tools/clang@91016669c598` — القائمة الكاملة (24 git) مع rev-parse تحقق: `v8-deps-report-3cf8db6c.json`

GCS (sha256 مثبتة في DEPS، تُتحقق عند التنزيل):
`third_party/llvm-build/Release+Asserts` ← clang hermetic (انظر §3) · `third_party/llvm-libclang` ← metagen (انظر §3)

**مقصود استبعادها** (ليست لازمة لـ `v8_monolith` على linux-x64): benchmarks، test262، mozilla-tests، Android (NDK/SDK/platform/catapult/cpu_features/colorama/requests)، Fuchsia SDK، boringssl (`checkout_boringssl=false`)، depot_tools الثنائي، ninja (موجود)، siso، cpython3 (symlink نظام — انحراف موثق)، rust-toolchain + `third_party/rust` (`enable_rust=false` → لا Temporal/ICU4X)، fuzztest (`v8_enable_fuzztest=false`)، devtools-frontend، clang-format/tidy/dSYM وأدوات mac/win.

## 6) `gclient_args.gni` (مكتوب يدويًا — بديل عن gclient)

```
checkout_boringssl = false
checkout_src_internal = false
android_ndk_version = "2@30.0.16248370"
```

## 7) البقع (Patches)

**لا توجد أي تعديلات على مصادر V8/Blink.** كل التكيفات على هذا المضيف خارج الشجرة: symlink لمفسّر python، بناء GN من مصدره، توليد `gclient_args.gni`، إضافة swap خارج المستودع، وتفعيل `enable_rust/temporal/fuzztest=false` كـ GN args (وليست حذفًا للكود).

## 8) الملفات المولّدة أثناء البناء (ليست جزءًا من البيان، تُعاد توليدها دائمًا)

`gen/` (torque/mksnapshot/bytecode…)، `objs`, `icudtl.dat` (نُسخة من `third_party/icu/common/icudtl.dat`)، `v8_monolith.a`، `d8`، وخرائط التصحيح إن وُجدت. **«بناء مكتمل» ≠ «دمج منجز»** — الدمج خلف JS Engine Interface مُتتبَّع في تقرير التكامل.

## 9) التراخيص

V8: BSD-ish (`LICENSE`؛ انظر "externally maintained libraries") · Blink/Chromium: BSD + تراخيص `third_party/*` لكل حزمة · ICU: Unicode License v3 · libc++/libc++abi/libunwind/llvm-libc: Apache-2.0 WITH LLVM-exception · libc++ build: LLVM build tooling Apache-2.0 · GN: BSD-3 · Highway/abseil/perfetto/re2/zlib/googletest/simdutf/fast_float/dragonbox/fp16/disarm/fadec: تراخيصها في جذور كل حزمة · gn-src: BSD.
القائمة الكاملة تُجمَّع في `THIRD-PARTY-NOTICES.md` عند مرحلة التغليف (Phase 10/12) — **لم تُجمَّع بعد**.

## 10) Blink — البيان (PREPARED فقط)

- المرجع: Chromium @`44de502460558dfb607c2a8054500cdc0e4607ad` — **نفس** شجرة Blink المطلوبة (لا يوجد «Blink منفصل»).
- checkout حالي في `/home/user/ultra-prep/chromium` هو **sparse-checkout** (`third_party/blink/renderer` + `.git`) لغرض الفحص فقط — **ليس شجرة بناء**.
- بناء Blink يتطلب `src` كاملًا تقريبًا (435 مُدخل DEPS محلولة في `chromium-deps-resolved.json`: build, buildtools, base→(ضمن src)، skia، icu، angle، dawn، …) + ≥16 CPU/≥32 GB RAM/≥100 GB disk عمليًا؛ **غير متاح هنا** (2 CPU/2 GB/8 GB swap/7.7 GB قرص).
- أي بناء Blink حقيقي يحتاج مضيف CI/remote (انظر `.github/workflows/ultra-engine.yml`) أو توفير موارد، ثم مزامنة DEPS كاملة بمزامن مماثل (يُكتب بعد نجاح V8 كقالب — نفس النمط)، مع `is_component_build=false` ومكوّنات Renderer فقط، ودون أي طبقة Browser Process/WebView/CEF.
- **لم يُبنَ Blink. لا توجد أي مكوّنات Blink مبنية أو مدمجة حتى الآن.**

## 11-bis) الدمج خلف JS Engine Interface — v8_ultra (Phase 3) — الحالة الفعلية

**المبدأ الحاكم:** كل ما لم يُبنَ ولم يُربط ويُشغَّل ويُختبر = PREPARED. لا ادعاء «V8 مدمج» قبل js_tests خضراء على backend V8.

**ما هو مُنفَّذ ومُترجم على هذا المضيف (2026-11-28):**

1. **النواة `v8_ultra/core/ultra_v8_core.cpp`** (~1300 سطر) — V8-side، libc++ محكمية خالصة:
   تهيئة V8/ICU (سلسلة fallback موثقة: `ULTRA_ICU_DATA_DIR` → exe-side → `InitializeICUDefaultLocation` → cwd → /usr/share → الافتراضي)، منصة افتراضية، عزل لكل محرك،
   `ResourceConstraints` (حد كومة من `mem_limit`) + `AddNearHeapLimitCallback` → `TerminateExecution` بدل `FatalProcessOutOfMemory` (تُحصى `oom_near_limit_count`)،
   حد زمني عبر `DeadlineGuard` (خيط مراقبة 1ms يستدعي `TerminateExecution` من خيط آخر — مسموح موثق في V8 — مع epoch لتفادي قتل eval لاحق)،
   `CancelTerminateExecution` بعد كل eval لاستعادة العافية، سياسة microtasks = **kExplicit** (ضخ صريح عبر `ultra_v8_context_pump_microtasks`، العدّ عبر PromiseHook kBefore — موثق كحد أدنى صادق)،
   ES Modules بحلّال مخصص: رفض bare specifiers، realpath داخل `base_dir` فقط (رفض `../` escapes)، cache للوحدات، مسح `base_dir` بعد الوحدة، `Evaluate` + drain محدود (1024 جولة) للـ promise،
   سعال native: Trampoline `Function::New` مع `External` (kExternalPointerTypeTagDefault)، `ultra_v8_value_clone` للوسائط، `ultra_v8_context_set_native_throw` لرمي استثناء JS من داخل binding،
   Value refcounting (refs تبدأ من 1)، قذف عزل كامل آمن (قيم → سياقات → عزل)، `UltraV8ContextDispose` بتحرير native slots + وحدات + realm.
2. **الواجهة `v8_ultra/core/include/ultra_v8_c.h`** — ABI ثابتة extern "C"، رموز عامة معلّمة `ULTRA_V8_EXPORT` (`visibility("default")`) وباقي النواة `-fvisibility=hidden`.
   لا رؤوس V8 تعبر الحد؛ القيم تُمرر كمؤشرات مبهمة مع ordinals تطابق `ultra::js::ValueType/PromiseState`.
3. **`tools/engine/build_v8core.sh`** — يبني `libultra_v8core.a` بclang hermetic + libc++ مضبوطة تمامًا على أعلام بناء V8 (`_LIBCPP_HARDENING_MODE=EXTENSIVE`، sandbox/pointer-compression defines) — **لا يعمل إلا مع monolith جاهز** (فشل واضح وموثق إن غاب).
4. **`v8_ultra` module (uboot)** — جانب Ultra `src/v8_backend.cpp` ينفذ `ultra::js::Engine/Context` كاملة فوق النواة (EvalScript/Module/Call/native bindings/Promises/pump/limits/interrupt). يبني بـ g++ النظام بلا رؤوس V8.
5. **البوابة الاختيارية في uboot** — `ultra.ub.json` يدعم حقل `requires` (ملفات يجب أن توجد وإلا تُستبعد الوحدة من الاكتشاف بدل كسر `uboot build/test`)، وتوسع `${V8_ROOT}` و`${ROOT}` في `ldflags`/`requires`. `v8_js_tests` module (نفس js_tests مع `ULTRA_JS_TESTS_V8=1`) لا يُكتشف إلا مع توفر النواة + monolith + icudtl.dat.
6. **js_tests.cpp** — نفس المجموعة تعمل على كلا المحركين: تحت `ULTRA_JS_TESTS_V8` تُبدّل التوقعات (Available(kV8)=true، والأخطاء المكشوفة) — QuickJS يمرّ كما كان (**27/0 PASS**).
7. **js_ultra refactor** — `Value::Impl` أصبحت واجهة virtuals في `engine.hpp` (TypeOfValue/AsBool/AsNum/AsStr/TypeOfStr) — `Value::Type()/AsString()/...` انتقلت إلى `engine_common.cpp`؛ QuickJS backend ينفذها (JsValueImpl) — لا تغيير سلوكي ثبت بالامتياز (js_tests 8/8 PASS قبل وبعد).
8. **QuickJS لا يزال المحرك الافتراضي**؛ `Engine::Create(kV8)` رمز weak يُعرّف فقط عند ربط v8_ultra؛ بلا الربط = رسالة «غير متاح» (لا كسر ربط في النسخ الافتراضية).

**أُنجز (2026-11-28 الجولة الخامسة — بين 16.0.137):**
- ✅ إعادة تثبيت V8 على `3cf8db6c` = **16.0.137** (نفس بين DEPS الجذر لـ Chromium @`44de5024`) — المخرجات القديمة مؤرشفة في `out/Release-v8-16.0.0-554b79fc/`.
- ✅ `ninja v8_monolith d8` — `NINJA_EXIT=0`، 2307 خطوة، بلا FAILED؛ `d8 --version` → **`V8 version 16.0.137`** (ليس مرشحًا — إصدار الإطلاق) · `libv8_monolith.a` = **131,106,466 B** · `d8` = **76,536,512 B** · `icudtl.dat` = **10,686,384 B** · sha256: monolith `9b2baa14485dfc70a4fbb8131a9ee8c9de1d697cd43959792f5b098b11d66b86` · d8 `cb00e128c821a8250533aa7f84ea8603466702ed10a1133bd6834b8b8b23630b` · icudtl.dat `eccdb4c815b98d90dba72c85f156ca3ced5a2625923655f50d8702217951d15c`.
- ✅ `tools/engine/l1_audit` — **24/24 PASS** على 16.0.137 (لم تكن موجودة كأداة في جولة 16.0.0؛ وُجدت وأصلحت أثناءها عيبان: (أ) دلالات رفض microtask بلا معالجات (لا توجد مهام لضخها — الاختبار كان مخطئًا)، (ب) V8 16: استثناء الإنهاء stringifies كـ «null» و`IsExecutionTerminating()` تفلت عند لحظة الالتقاط — عولج بعلم المحرك `interrupt_requested` المقروء لحظة الفشل؛ فشل → PASS مع إثبات recovery).
- ✅ bench أُعيد القياس على 16.0.137 — eval_1k **2.387ms** · fib24 **1.303ms** · loop200k **9.549ms** · heap **4,194,304 B** (QuickJS: 15.138 / 10.297 / 241.432 / 61,437).
- ✅ UBuild الكاملة **9/9 PASS** (v8_js_tests على البين الجديد)؛ QuickJS افتراضي كما كان؛ **`ultra_v8_engine_version()` صارت مشتقة من رؤوس V8** (لا hardcode — أفاد "16.0.137" تلقائيًا).
- ✅ تدقيق L1 (`l1_audit`) كشف وأصلح علتان حقيقيتان في الواجهة C (FEATURE هذه الجولة): (1) `ultra_v8_context_dispose` موثقة idempotent لكنها كانت تحذف `ultra_v8_context` — UAF عند أي نداء ثانٍ ⇒ أُضيف `engine.all_contexts` مع تحرير الهياكل فقط في `engine_destroy`. (2) `ultra_v8_engine_shutdown` موثقة idempotent لكنها كانت تنفذ `Isolate::Scope(nullptr)` في النداء الثاني ⇒ حارس `if (!e->isolate) return;`. (3) دلالات رسالة الإنهاء على V8 16 (نص الاستثناء "null"؛ `IsExecutionTerminating()` تفلت لحظة الالتقاط) ⇒ استخدام علم المحرك `interrupt_requested` لحظة الفشل. بعد التصحيح: `l1_audit` **24/24 PASS، rc=0**؛ وUBuild 9/9 سلامة كاملة.
- ⏳ `.github/workflows/ultra-engine.yml` غير مُشغّل فعلًا؛ Blink ما زال BLOCKED (الموارد)؛ THIRD-PARTY-NOTICES النهائي للتغليف مؤجل (Phase 12).

**أُنجز (2026-11-28 نهاية اليوم — 16.0.0، للسجل):**
- ✅ `ninja v8_monolith d8` انتهى بلا FAILED — `libv8_monolith.a` + `d8` + `icudtl.dat` موجودة في `out/Release`.
- ✅ `tools/engine/build_v8core.sh` — النواة مبنية (مع إصلاحين جوهريين: `Isolate::Scope` إلزامي قبل أي استدعاء V8؛ NearHeapLimitCallback يرجع slack بدل قتل العملية).
- ✅ `uboot test v8_js_tests` — **PASS**؛ وUBuild الكاملة **9/9 PASS** (2026-11-28 ~17:05).
- ✅ d8 smoke: `--version` + eval + Promise + `--expose-gc` سليمة.
- ✅ قياسات bench مقابل QuickJS — انظر `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` §8 (fib24 ≈5.4× أسرع، loop200k ≈21.8×، heap ≈64×).
- ✅ `tools/engine/engine-lock.json` محدّث إلى "LINKED+TESTED".
- ⏳ `.github/workflows/ultra-engine.yml` غير مُشغّل؛ Blink ما زال BLOCKED (الموارد)؛ THIRD-PARTY-NOTICES نهائي للتغليف مؤجل (Phase 12).

## 11-ter) ملاحظة صدق

أرقام الموارد الفعلية للبين 16.0.0 (زمن البناء ~4.5 ساعات، `out/Release` ≈ 530 MB، monolith 131 MB) مسجلة في `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` §8. بين 16.0.137 (إعادة بناء هذه الجولة): 2307/2307 خطوة بلا FAILED، `out/Release` النهائي ≈ 530 MB (يشمل monolith + d8 + objs)، أُعيد ربط الدمج واختبار UBuild 9/9 + l1_audit 24/24.

## 11-quater) قيود V8 الموثقة (لن تتغير بالتمنيات)
- `Isolate::Scope` إلزامي قبل أي استدعاء لواجهة V8 على الخيط — بدونه `Check failed: isolate_ == isolate` قاتل.
- NearHeapLimitCallback يجب أن يرفع الحد (أو يرجع slack) وإلا `FatalProcessOutOfMemory` — لا يكفي `TerminateExecution` وحده.
- مخصّص ArrayBuffer يُمرر عند `Isolate::New` ويُحرر بعد `Dispose` فقط.
- حد الذاكرة يُقرأ عند إنشاء isolate فقط؛ تغييره بعد الإنشاء no-op موثق.

## 12) Ultra Web Engine SDK — حزمة جاهزة للتوزيع (2026-11-29)

بُنيت حزمة SDK حقيقية من مخرجات هذا المضيف (ليست مخططًا):

| الخاصية | القيمة |
|---|---|
| الأداة | `tools/sdk/pack_engine_sdk.py` (تعبئة) + `tools/sdk/verify_sdk_artifact.py` (تحقق إلزامي) |
| الملف | `build/engine-sdk-dist/ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` |
| الحجم | **48,094,917 بايت** |
| sha256 | `d8daca6e552f3fb0273e3f959fda8a6c9881226c5cb949122c206ade4172496a` (موثّق أيضًا في `*.sha256` بجانب الحزمة و`MANIFEST.json` و`SHA256SUMS.txt`) |
| محتويات | `lib/libv8_monolith.a` + `lib/libultra_v8core.a` + `include/ultra_v8_c.h` + `icudtl.dat` + `tools/d8` + `LICENSES/` (V8, ICU, libc++, NOTICES) + `MANIFEST.json` + `README.md` |
| حالة Blink داخل الحزمة | **`NOT_BUILT` — مُعلنة صراحة في MANIFEST.json** (لن تُدَّعى بخلاف ذلك إلا بعد نجاح `build-blink`) |
| التحقق | `VERIFY-ENGINE-SDK-RESULT=PASS`؛ اختبار تشويه (بايت واحد) → `FAIL` |
| استهلاك | `V8_ROOT` غير مطلوب؛ تُفك الحزمة وتُربط `libultra_v8core.a` ثم `libv8_monolith.a` (ترتيب الربط) مع رؤوس `include/`؛ `ULTRA_ICU_DATA_DIR` = مجلد الحزمة؛ **لا GN/Ninja/depot_tools على جهاز المطور** |
| ما ليس فيها | QuickJS (محرّك افتراضي Ultra — عبر `js_ultra` لا حزمة المحرك)؛ React/Vue؛ Blink (يُضاف بعد أول `build-blink` أخضر بنسخ المكتبات إلى `lib/blink/` وتحديث `blink.status` إلى `LINKED`) |

**تحذير توزيع جاد:** الثنائي مبني بـ`use_sysroot=false` على glibc 2.41؛ للتوزيع العام يُعاد البناء في CI على sysroot قياسي (أو تُوثَّق glibc≥2.41 كحد أدنى) — موثّق في MANIFEST (`glibc_min`).

---

## ملحق 2026-11-29 — بعد أول تشغيل حقيقي على GitHub

- **GN = `e533b5925fb64725220b7fcb25f226733ce2424f`** مؤكد في CI: استُنسخ وبُني بنجاح بواسطة `llvm-build` المثبَّت عبر DEPS (clang 24.0.0git `7ba4f04e`). الـ pin السابق `5471d517…` كان انحرافًا غير موثق — حُذف من كل الوثائق والأقفال (engine-lock / blink-build-lock / workflow env).
- `gn gen` يتطلب `libglib2.0-dev` + `pkg-config` على Ubuntu 24.04 (pkg-config("glib"/"gmodule"/"gobject"/"gthread") في `//build/config/linux/BUILD.gn`) — أُضيفا لتثبيت حزم CI.
- **`libv8_monolith.a` يُستهلك من `out/Release/obj/`** — كل أدوات المستودع تتعامل مع هذا المسار؛ فحص الجذر علة فادحة أُصلحت في `ace039e`.
- بناء GN بهذا المسار (pin) متوافق مع `gn gen` الناجح في CI — نسخة GN الناتجة تعمل كاملة.
- تشغيل الـ engine كامل على GitHub يتطلب ~2–2.5 ساعة؛ ccache موقوفة حتى حل حصة التخزين على مستوى الحساب.
- للحالة التفصيلية وRun IDs: `docs/blockers.md` (ملحق الجولة السابعة) و`docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` (الملحق نفسه).
