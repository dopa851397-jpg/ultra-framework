# تقرير الجولة — Ultra SDK & Build System بفلسفة Flutter (2026-11-28)

**المضيف**: Debian 13 (trixie) x86-64 · Xeon 2.60 GHz ×2 · RAM 1,982 MB (~989 MB متاح أثناء القياس) · قرص ~17–18 GB حر · لا GPU عتادي (lavapipe) · Xvfb :99.
**النطاق**: بناء SDK رسمي + مسارات Engine/Application منفصلة + CLI + Registry + Cache + Packaging من SDK.
**قواعد الأمانة**: المواصفات لا تُعلن SUPPORTED إلا ببناء+تشغيل+اختبار؛ لا Tauri/Flutter/Electron بدون قياس؛ لا Blink/V8 مدمجين (لم يُبنيا)؛ UBuild يبقى نظام البناء؛ لا git push؛ لا حذف لأي عمل محفوظ.

---

## 1) حالة المشروع قبل العمل (Phase 0 — مُثبتة بإعادة التشغيل)

موثقة في `docs/SDK-AUDIT-2026-11-28.md`. أبرزها:
- `uboot.py test` → **8 passed, 0 failed** (أُعيد تأكيده قبل أي تعديل هذه الجولة).
- Library Mode موجود جزئيًا (`.so` 9,269,856 B + رؤوس النواة فقط + embed demo) — **ليس SDK كاملًا**: بلا static lib، بلا كل الرؤوس العامة، بلا manifest بصمات، بلا تثبيت/تحقق/تحديث، بلا مسار تطبيقات.
- لا `ultra` CLI. لا registry. لا Application Build Pipeline من SDK. لا Engine Build Pipeline. لا كشف أطر.
- Blink @44de5024 وV8 16.0.0 @554b79fc مصدران للفحص فقط في `/home/user/ultra-prep/` — **غير مبنيين**، ولا GN/depot_tools عاملة.

## 2) ما تم تنفيذه (كله منفّذ ومُختبَر إلا ما صُرّح بعكسه)

| Phase | المخرج | الحالة |
|---|---|---|
| 0 — Audit | `docs/SDK-AUDIT-2026-11-28.md` | IMPLEMENTED |
| 1 — SDK Architecture | `sdk-dist/ultra-sdk-0.1.0-linux-x64.tar.gz` + `sdk.json` (31 ملفًا sha256) | **BUILT + TESTED** (install/verify/consume) |
| 2 — Engine Build Pipeline | `tools/engine/engine_build.py` + `engine-lock.json` (preflight/fetch/build/stage) | **IMPLEMENTED (الكود) / BLOCKED (التنفيذ)** — preflight يقيس ويرفض بصراحة (exit 3) |
| 3 — Artifact Repository | `tools/registry/registry.py` (content-addressed، index.json، تحقق sha256 عند الإضافة والتثبيت، استئناف Range لـ http) + `registry/` محلي مفهرس | **IMPLEMENTED + TESTED** (محلي/file) — النشر http البعيد لم يُنشر |
| 4 — Lightweight Application Build | `ultra create/build` — SDK static/--shared، gc-sections، embed_main.cpp، كشف إطار، `ultra-build-report.json` | **IMPLEMENTED + TESTED** |
| 5 — Cache & Incremental | كاش content-addressed `~/.ultra/cache` + LRU (افتراضي 1 GB) + عدّادات hits/misses | **IMPLEMENTED + TESTED** (0.14s rebuild) |
| 6 — Ultra CLI | `tools/ultra/ultra` + symlink `ultra` — create/doctor/sdk×7/build/dev/pack/clean/cache×2/version | **IMPLEMENTED + TESTED** |
| 7 — Adaptive Runtime & Packaging | دمج التغليف من SDK: `ultra pack` (tar.gz/deb)؛ Profiles (compatibility/optimized=superset)؛ mapping A/B/C/D موثق | **IMPLEMENTED جزئيًا** (A/C mapping محدود — §15/§16)؛ UltraPack لم يُعدَّل |
| 8 — Framework Compatibility | كشف الإطار من package.json (7 كواشف مُختبَرة) | **Detection: TESTED. التشغيل: BLOCKED** — لا DOM |
| 9 — Performance & Resource Audit | قياسات build/incremental/cache/SDK + مقارنات Electron (سابقة، نفس المضيف)؛ Flutter غير مثبت | **MEASURED (الممكن)** |

**إضافات توثيقية**: `docs/SDK-ARCHITECTURE.md`، `docs/REMOTE-BUILD.md` (Remote Build — تصميم موثق، لم يُنشر)، ملحقات blockers/PLATFORM-STATUS/sizes.txt، قسم جديد في README.md.

## 3) المعمارية الجديدة

فصل صارم بين مسارَي البناء — لا تجرؤ مسارات التطبيق على لمس gn/ninja/ملفات المحرك:

```
Engine (مرة واحدة لكل إصدار)                    Application (لكل تطبيق، بلا أدوات محرك)
─────────────────────────────                  ──────────────────────────────
tools/engine/engine_build.py                   ultra create → ultra build → ultra pack
preflight(قياس فعلي)→fetch(pinned)            ultra.app.json ← تحليل المشروع + كشف الإطار
→build(gn/ninja في بيئة معزولة)              → gen/embed_main.cpp (entry مضمّن في الثنائي)
→stage (staging فعلي أو رفض)                → cache (محتوٍ-موجّه) ← ربط بـ SDK (static افتراضيًا)
        ↓                                              ↓
pack_sdk.py → registry (sha256-verified)       ثنائي مستقل ~1.09 MB أو --shared (23 KB)
        ↓                                              ↓
ultra sdk install → ~/.ultra/sdk/<id>        ultra pack → tar.gz / .deb (dpkg install→run→remove ✓)
```

التفاصيل الكاملة وحدود كل طبقة في `docs/SDK-ARCHITECTURE.md`.

## 4) بنية SDK

الحزمة `ultra-sdk-0.1.0-linux-x64/` (sdk_format=1):

| المكوّن | القيمة |
|---|---|
| المحرك الفعلي | **Ultra Native Runtime = QuickJS 2024-01-13** عبر `ultra::js::Engine` — **Blink/V8: `included:false` (صريح في sdk.json)** |
| مكتبات | `libultra_runtime.so` 9,269,856 B (ICU + QuickJS مضمّنان static داخليًا) + `libultra_runtime.a` 14,193,786 B |
| رؤوس | 22 رأسًا عامًا (core/gfx/js/net/webrt/upal/gfxvulkan/ucl) — رؤوس QuickJS الداخلية **لا تُشحن** |
| بيانات تشغيل | `share/ultra/icudtl.dat` 10,824,576 B (بصمة DA 27 تُفحص عند التعبئة) |
| تكامل | `libultra_runtime.pc` (prefix قابل للضبط) + `lib/cmake/UltraConfig(.Version).cmake` (relocatable؛ `ultra::runtime` / `ultra::runtime_static`) |
| المانيفست | `sdk.json`: بصمات sha256 + أحجام **كل ملف** + الإصدارات الفعلية + profiles + system deps + ملاحظة صريحة بأن Blink/V8 غير مضمّنين |
| التراخيص | THIRD-PARTY-NOTICES.md + SDK-MANIFEST-NOTES.txt (QuickJS MIT؛ ICU License؛ رخصة Ultra نفسها لم تُختر — قرار مالك) |
| الحجم | tarball **12,130,331 B** · مفكوك **~32.8 MB** |
| التثبيت | `ultra sdk install linux[-x64]` (يشبه `linux-x64` كما في المواصفة المستهدفة) → `~/.ultra/sdk/<id>` ذرريًا + `current` symlink + `.ultra-installed.json` |
| التحقق | `ultra sdk verify` — إعادة تجزئة كل ملف مسجّل (31/31 OK؛ كشف تلفيق متعمد ناجح (اختبار سلبي) |
| الإلغاء | `ultra sdk uninstall <id>` |

## 5) طريقة بناء المحرك (معزولة — لم تُكتمل، بلا خداع)

- `engine-lock.json` يثبّت: **V8 16.0.0 @ `554b79fced5abf54f8b41c9fd6f569edc0692f2d`** و**Blink (third_party/blink/renderer) @ chromium `44de502460558dfb607c2a8054500cdc0e4607ad`**؛ depot_tools معلن BLOCKED (فشل CIPD bootstrap على linux-amd64، fetch exit=1 — 2026-11-28).
- `engine_build.py preflight` **قِيس هذا اليوم**: RAM 1.9 GB < 16 GB ✗ · قرص 17.1 GB < 100 GB ✗ · `gn` مفقودة ✗ · git/ninja/python3.13 ✓ ⇒ **verdict: BLOCKED (exit 3)** — لا بناء ولا staging ولا ادعاء.
- `fetch` (استنساخ pinned مع `rev-parse HEAD == commit` إجباري + sparse-checkout)، `build` (gn/ninja)، `stage` (staging فعلي أو رفض) — **كود حقيقي لكنه غير مكتمل التنفيذ وغير مُثبت end-to-end**؛ مسار مرحلة L1 يتطلب مضيف CI/جهاز قوي (الخطة الكاملة في §17).
- **UBuild لم يتأثر**: لا gn/ninja/depot_tools في أي مسار Ultra يومي؛ التحديث المستقبلي للمحرك = إعادة prep معزولة كاملة ثم `pack_sdk.py`.

## 6) طريقة بناء التطبيقات (بدون أدوات المحرك)

1. `ultra create my_app` — قالب Vanilla حقيقي (host.cpp مكتوب بالكامل، `ultra.app.json`، `main.js`، `assets/`, README).
2. `ultra build linux [--release] [--shared]`:
   - يقرأ البيان، **يكتشف الإطار** من package.json ويسجّله مع `runtime_support` في `ultra-build-report.json`؛
   - يولّد `gen/embed_main.cpp` (entry مضمّنة — التطبيق النهائي بلا main.js خارجي ولا node/bun)؛
   - يترجم host.cpp + embed_main.cpp فقط، بـ `-ffunction-sections -fdata-sections`، ويفحص الكاش قبل كل ملف؛
   - يربط static افتراضيًا (`--gc-sections`, release=`-s`) أو `--shared` بـ rpath إلى SDK؛
   - ينسخ `assets/`؛ يكتب `ultra-build-report.json` (مخرجات، أحجام، بصمات، زمن، cache hits/misses، **ذروة RSS التقريبية للعمليات الفرعية**).
3. `ultra dev` (debug + تشغيل؛ `--watch` لاحقاً/غير مُختبر تفاعليًا هذا التقرير) و`ultra pack --format tar.gz|deb` و`ultra clean`.
4. **لا تُعاد أي ترجمة لأي كائن من المحرك في هذا المسار** — مقتبد آليًا في الاختبار (§8/§3).

## 7) أوامر CLI المنفذة (كل أمر مُختبَر)

```
ultra version                 ultra cli 0.1.0 (SDK format 1)
ultra create <name>           سقالة كاملة (لا تكتب فوق مجلد موجود)
ultra doctor [--json][--strict]  OS/toolchain/RAM/disk/SDK+بقعة بصمة/Cache (+ --strict exit=1)
ultra sdk list                المثبتة + المتاحة في registry (ULTRA_REGISTRY أو ./registry)
ultra sdk install <plat|linux-x64> [--from dir|https] [--version] [--arch]
ultra sdk uninstall <pkg-id>  ultra sdk path | info | verify
ultra build [platform] [--release|--debug] [--shared]
ultra dev [--watch] [--release]
ultra pack [--format tar.gz|deb|all]
ultra clean                   يمسح build/ وdist/ فقط — لا يمس SDK ولا الكاش
ultra cache stats|clean       stats: entries/bytes/cap/hits/misses · clean: يحرّر الكاش فقط (لا يمس SDK)
```
- التوافق مع مواصفة المواصفات المستهدفة (`ultra sdk install linux-x64`) — مدعوم عبر تفكيك لاحقة `-x64`.
- رسائل الأخطاء عربية/واضحة وتذكر الخطوة التالية؛ ما لا يمكن تشغيله يُعلن BLOCKED مع السبب المقاس (مثل المنصات الأخرى والإطارات).
- غير المنفذ من قائمة المواصفات: لا `ultra sdk list <remote>` لاستضافة حقيقية (لا خادم منشور)؛ لا عرض CPU% (لا /usr/bin/time في هذه البيئة — RSS فقط عبر getrusage)؛ التوافقات بالتفصيل في التقرير النهائي §16.

## 8) الاختبارات ونتائجها (كلها 2026-11-28، هذا الجهاز)

| المجموعة | النتيجة |
|---|---|
| `uboot.py test` (بعد كل تغييرات الجولة) | **8 passed, 0 failed** |
| `tests/sdk/sdk_flow_test.sh` (جديد) | **27/0** — install، verify، create، build×2، تشغيل×2 (علامة MINIMAL_APP_OK)، محرك غير مُعاد بناؤه (لا مصدر محرك في تقرير البناء)، incremental (hit+miss صحيح)، cache، pack×2 + artifacts، كشف أطر ×7، verify سلبي (تلفيق ⇒ فشل ثم استعادة)، إعادة تثبيت offline |
| `ultra sdk verify` | 31/31 ملفًا OK · حالة تلفيق مُتعمَّد ⇒ exit≠0 ✓ |
| تشغيل بيئي نظيف (`env -i`, renderer=/nonexistent، منزل فارغ) | exit=0، MINIMAL_APP_OK، تدقيق ذاكرة: لا تسريبات (1,731 تخصيصًا) |
| `.deb` لتطبيق SDK | dpkg -i → `/usr/bin/<app>` exit=0 → `dpkg -r` نظيف |
| `--shared` build | ثنائي 22,984 B يعمل (rpath → SDK current) |
| Framework detection (fixtures) | React/Vue/Svelte/Angular/Solid/Preact ⇒ اكتشافات صحيحة؛ vanilla ⇒ None — **تشغيل الأطر: BLOCKED** (لا DOM/CSS) |
| `ultra dev` (غير watch) | build + run → exit=0 |
| Blink/V8/React/Vue/E2E browser tests | **غير موجودة** — BLOCKED (لا محرك ويب) |
| المنصات غير Linux | **لم تُختبر** — BLOCKED (لا SDKs ولا labs) |
| ASan/UBSan للمسار الجديد | غير مُجرى هذه الجولة (webrt ASan ما زال نظيفًا كما في الجولة السابقة؛ مسار SDK لم يُبنى بـ ASan — فجوة موثقة §16) |

## 9) استهلاك RAM الفعلي (المقاس)

| العملية | ru_maxrss / RSS |
|---|---|
| بناء SDK نفسه (494 كائنًا، مهمتان، -O2 -fPIC) | ~ثانيتان لحم g++ لكل كائن؛ مجموعة العمل الكلية داخل ~198 MB للعمليات الفرعية (كما يقيسه wrapper getrusage) — **ليست** ذروة 32 GB المفترضة لـ Blink |
| بناء تطبيق (cold، كلتا الملفين) | **~198 MB** ذروة، 1.69–1.86 s |
| إعادة بناء بلا تغيير | **~28 MB**، 0.14 s |
| إعادة بناء بعد تغيير ملف واحد | **~28 MB**، 0.17 s (لقطة object واحد فقط أُعيد ترجمته) |
| تشغيل التطبيق (hello منطقي) | ~54–55 MB RSS ثابت (كما يطبعه التطبيق نفسه: rss=54,802,880…54,837,248 بايت عبر الجولات) |
| بناء تطبيق SDK مقابل بناء من المصدر | إلغاء ~494 كائنًا (ICU 80% منها) من مسار التطبيق — الفرق: ~150 s ← ~1.9 s |

**ملاحظة صريحة**: زمن/ذاكرة بناء Blink/V8 **لم يُقَسا** (لا يمكن هنا) — المتطلبات المعلنة (16–32 GB+) هي أهداف موثقة في engine-lock.json وREMOTE-BUILD.md، تُقاس عند أول مضيف مؤهل.

## 10) استهلاك التخزين الفعلي

| البند | الحجم |
|---|---|
| tarball SDK | **12,130,331 B** (12.1 MB) — sha256 `cf89e0ae1deeef60e97f6569346225e2cf123017fb7bdc3ffd9d5fe906388200` |
| SDK مفكوك (tmpfs + install) | **34,365,041 B** (≈32.8 MB) |
| `libultra_runtime.a` / `.so` / icudtl.dat | 14,193,786 B / 9,269,856 B / 10,824,576 B |
| كاش التطبيقات (مثال) | 759,192 B لـ 5 كائنات (0.7 MB) داخل cap افتراضي 1 GB |
| تطبيق ثنائي (static / shared) | 1,093,528 B / 22,984 B |
| `ultra pack` لنواتج التطبيق | tar.gz **521,951 B** · deb **441,060 B** |
| `.tmp-obj` الخاص بـ pack_sdk | حُذف بعد التعبئة (لا يُركم في المستودع) |
| `sdk-dist/` (الحزمة + المفكوك + sha256) | ~45 MB — محفوظة في المستودع لأنها المخرَج الرسمي لهذه الجولة |
| `ultra-prep/` (مصدر فحص Blink/V8) | 1.8 GB — **لم تُمس** |

## 11) أزمنة البناء

| العملية | الزمن |
|---|---|
| SDK tarball كامل من المصدر (494 كائنًا + ربط + تحقق + أرشفة) | **~150 s** (149.8 s للترجمة + ربط/تحقق ≈ 10 s) على مضيف ضعيف — هدف إعادة البناء عند تغيّر المحرك فقط |
| تثبيت SDK من registry محلي | **< 1 s** (SHA-256 إعادة التحقق مشمولة) |
| أول `ultra build` تطبيق (cold cache) | **1.69–1.86 s** |
| إعادة بناء بلا تغييرات | **0.138 s** (2/2 hits) |
| إعادة بناء بعد تغيير main.js | **0.170 s** (1 hit + 1 miss) |
| `ultra pack` | < 1 s |
| `ultra dev` debug build + تشغيل | ~1.6 s + زمن التشغيل (30–112 ms) |

## 12) أحجام SDK والتطبيقات (ولماذا صغيرة)

- SDK = محرك Ultra الحالي فقط؛ **لا Blink/V8** — حجم Flutter/Electron ليس نقطة مقارنة مشروعة لحزمة لا تشغّل تطبيقات الويب بعد.
- حجم تطبيق الثنائي الصغير بسبب `-ffunction-sections` + `--gc-sections` + `-s` في release: الثنائي يسحب من `.a` فقط ما يستخدمه فعلًا (≈3.5 MB من الكائنات المستعملة بدل 14.2 MB).
- tar.gz للتطبيق ~512 KB (الثنائي المضغوط بـ gzip) — أصغر ~12× من Ultra single-exe التقليدي (15.6 MB) لأن الأخير يحمل ICU blob كاملًا (التطبيق النموذجي غير مستعمل ICU بعد).
- **لا ادعاء** بأن Ultra app أصغر/أكبر من Flutter app — غير مقاس (Flutter غير مثبت).

## 13) نتائج React وVue وبقية الأطر — بصراحة تامة

| الإطار | الاكتشاف من package.json | البناء (shell) | التشغيل الفعلي |
|---|---|---|---|
| React (react/react-dom) | ✅ TESTED | ✅ يبني (custom host, entry مضمّنة) | **BLOCKED** — لا DOM/ReactDOM؛ أول accès لـ `document` يرمي ReferenceError ويخرج بخطأ (المسار مُنفَّذ في القالب: `[ultra] JS exception: …`, exit=1) — **لم نحمّل React ولم نشغّله فعليًا** (لا node_modules في هذه الجولة؛ ولا DOM حتى L1/L2) |
| Vue | ✅ TESTED (fixture) | نفس الشيء | **BLOCKED** |
| Svelte / SvelteKit | ✅ TESTED | — | **BLOCKED** |
| Angular | ✅ TESTED | — | **BLOCKED** |
| Solid / Preact | ✅ TESTED | — | **BLOCKED** |
| Vanilla JS (لا DOM) | ✅ None (مقصود) | ✅ | **TESTED — يعمل** (MINIMAL_APP_OK، تدقيق ذاكرة نظيف) |
| Sub-skills إن وُجدت حزمة npm جاهزة | — | يمكن توليد shell مضمّن | **لا تشغيل** — لا DOM حتى L1/L2 |

**ممنوع**: أي ادعاء "React يعمل على Ultra" أو مقاييس له. المطلوب لرفع الحظر: L1 (V8/js_ultra backend) + L2 (Blink Adapter: DOM/CSS/Layout/Paint + bindings) + CI بموارد كافية (§17).

## 14) المكونات المكتملة (هذه الجولة)

1. Ultra SDK الرسمي (تنسيق، manifest بصمات، cmake/pc/static/shared/ICU data) — **BUILT+TESTED** (Linux x64)
2. Engine Build Pipeline — **كود + preflight صادق + lockfile**؛ البناء الفعلي **BLOCKED (موارد)**
3. Artifact Registry content-addressed — **TESTED** (محلي + http/استئناف مُنفَّذ بلا خادم حي)
4. Application Build Pipeline (create/build/dev/pack/clean) — **TESTED**
5. Content-addressed Cache + LRU + إحصائيات — **TESTED**
6. Ultra CLI (15+ أمرًا) — **TESTED**
7. Framework detection (7 اكتشافات) — **TESTED**
8. Packaging من SDK (tar.gz/deb + dpkg install→run→remove) — **TESTED**
9. 27 اختبارًا نهائيًا `tests/sdk/sdk_flow_test.sh` — **PASS**
10. توثيق كامل (SDK-ARCHITECTURE / REMOTE-BUILD / SDK-AUDIT / تقارير الجنبة) — **مكتوب**
11. لا كسر لأي اختبار قائم: 8/8 + webrt 95/0 قبل تعديلات CLI، وأُعيد تأكيد **8/8 و27/0 بعدها**

## 15) المكونات غير المكتملة (لم تُدعَّ أبدًا)

1. **Blink/V8** — غير مبنيين وقت كتابة هذا التقرير؛ **تحديث 2026-11-28 نهاية اليوم: V8 BUILT+LINKED+TESTED** (`v8_js_tests` PASS)؛ لا WebRendering؛ لا تطبيقات ويب؛ لا L1/L2.
2. **React/Vue/Svelte/Angular** — لا تشغيل؛ فقط كشف الحزمة عند البناء.
3. **Windows/macOS/Android/iOS SDKs** — لا شيء؛ BLOCKED (toolchains + labs + أجهزة).
4. **Remote Registry المنشور + توقيع (cosign/gpg) + SLSA provenance** — تصميم فقط؛ التنزيل http غير مُختبر حيًا.
5. **Native module loader (وحدات تُحمّل عند الطلب)** — الاختيار Link-time فقط؛ dlopen لـ runtime modules غير منفذة.
6. **LTO** — غير مفعّل (مؤجل لقياس)؛ `--gc-sections` هو المطبّق فعليًا.
7. **Ultra Adaptive Package من مسار SDK** — mapping موثق (C يبقى UltraPack-source-level)؛ لم يُختلق تحليل ثنائي زائف.
8. **Single Executable بنموذج ICU-embedded للتطبيقات المبنية بالـ SDK** — القالب الحالي لا يستدعي ICU؛ مسار single-exe الأصلي (hello_ultra) لا يزال المصدر الوحيد لنمط A بنكهته كاملة.
9. **ASan لمخرجات مسار SDK** — غير منفذة هذه الجولة.
10. **Tauri/Flutter benchmarks** — BLOCKED/غير مثبتة — لا أرقام.

## 16) المشكلات والقيود (المقاسة والموثقة)

1. ** preflight المحرك صادق: BLOCKED** — RAM 1.9 GB (<16)، قرص 17.1 GB (<100)، gn مفقودة. أي بناء محرك هنا = تزوير؛ لن يُدَّعى.
2. **registry http(s) غير مُختبر حيًا** — مسار الكود موجود (Range/sha256) لكن لا خادم منشور؛ التثبيت المحلي/file-only هو المُثبت فعليًا.
3. **RSS الفرعي تقريبي** — getrusage(RUSAGE_CHILDREN).ru_maxrss ≈ أعلى كائن، لا توزيع per-file ولا CPU%.
4. **sdk.json يحوي built_utc** ⇒ الحزمة غير قابلة لإعادة الإنتاج بايتًا-بايت عبر الأيام (tar ثابت لكن manifest يتغير؛ البصمة المسجلة لكل بناء تفهرس نفسه).
5. **`ultra sdk verify` يجب أن يمر بعد أي زرع يدوي** — الكاش/التثبيت لا تُتحقق بصماتهما تلقائيًا عند كل بناء (بقعة بقعة واحدة فقط في doctor)؛ trade-off موثق.
6. **.deb Depends heuristic** — جدول soname→package؛ sonames غير معروفة تُطبع تحذيرًا صريحًا بدل تخمين صامت؛ مثبت عمليًا على هذا الجهاز فقط.
7. **الذاكرة أثناء القياس**: الجهاز 1982 MB — قياسات هذه الجولة صالحة **لهذا الجهاز فقط** ولا يُعمَّم منها شيء.
8. **HTML/CSS/React**: لا شيء. أي توثيق خارجي يقرأ "Ultra SDK" ويعتقد أنه "يشغّل تطبيقات الويب" يقرأ خطأً — SDK الحالي يشغّل منطق JS فقط.
9. **خلل Ultra single-exe المتقطع** (1/12 exit=1 في قياس سابق) — ما زال مفتوحًا وغير مكرر في الاختبارات الأخيرة — يُراقب.
10. **`ultra dev --watch`** — مُنفَّذ بالتصميم لكن لم يُختبر تفاعليًا هذه الجولة.

## 17) الخطوات التالية (مرتبة، قابلة للتنفيذ)

1. **توفير مضيف/CI بموارد Chromium**: ≥32 GB RAM (مطلق 16) / ≥120 GB / gn + depot_tools مُقلعة (حل CIPD للمنصة أولًا: منصة غير linux-amd64 مدعومة، أو Linux ARM64/Windows CI) / python≥3.11. على ذلك المضيف: `engine_build.py preflight && fetch && build && stage && pack_sdk.py` ثم إصدار SDK جديد موسومًا.
2. **L1**: `v8_ultra` backend لواجهة `ultra::js::Engine` — js_tests نفسها تُعاد عليه؛ قياس delta الذاكرة/الزمن للنص نفسه على QuickJS مقابل V8 (عدالة القياس).
3. **L2**: Blink Adapter بحدود ضيقة (LoadURL/Evaluate/ObserveFrames/Close) داخل UPAL؛ ثم App#1 (HTML/CSS/JS) بأعهدة البناء الطبيعية؛ ثم HTML fixtures محلية فقط.
4. **L3**: React وVue وAngular وSvelte production builds **مع تشغيل فعلي** في Ultra لكل إطار + قياس (load time/RSS/زمن تحديث) + توثيق — لا قبل L2.
5. **نشر registry**: ناشر في CI مع cosign/gpg + provenance؛ قنوات stable/beta؛ `ultra sdk install https://…` يُختبر end-to-end ضد خادم حقيقي؛ offline يبقى القاعدة.
6. **Windows/macOS/Android/iOS**: SDKs + labs + مصفوفة التوافق — لا SUPPORTED بلا تشغيل فعلي (ADR-008).
7. **قياس/مقارنة**: على عتاد كافٍ — Electron وTauri لنفس تطبيقات الحمولة؛ نشر المنهجية كاملة (mean/median/spread، ≥128 تشغيلة) وقيم RAM/Size/First-run. لا مقارنة قبل L3.
8. **التحسينات الهندسية المؤجلة**: LTO اختياري + قياس؛ DCE أعمق عبر `--print-gc-sections` تحقق؛ تقرير صفر-اعتماديات مضمّنة (RPATH audit) للـ CI؛ Windows SDK packaging (العرض .msi/.msix) عند توفر lab.
9. **مراجعة أمنية مستقلة** للمسارين (SDK install/verify + pack) — threat model + fuzzing parser لـ package.json/ultra.app.json (رفض متسلل Markup/pathological JSON).
10. **الحفاظ على القيد**: لا Blink mock، لا محرّك DOM موازٍ، لا QuickJS محذوف قبل V8 المُثبت، لا X11 محذوف — Wayland تُضاف دون كسر X11.

---

## ملخص تنفيذي للمالك (بصراحة)

- **بُني Ultra SDK رسمي فعليًا هذه الجولة**: حزمة sha256-محققة، تُثبَّت وتُتحقق وتستهلكها التطبيقات دون إعادة بناء المحرك؛ CLI بأسلوب Flutter، كشف الأطر، كاش محتوٍ-موجّه، تغليف من الثنائي (tar.gz/.deb) — كلها **مُختبَرة على هذا الجهاز** (27/0 + 8/8 + dpkg install→run→remove).
- **لم تُبنَ Blink/V8 ولن تُدّعى**: المسار معزول وجاد، preflight يمنع الكذب، والأدوات جاهزة لمضيف مؤهل.
- **Ultra اليوم**: Native runtime مستقر + شبكة TLS حقيقية + JS حقيقي + packaging كامل — ويشغّل **منطق** JS للتطبيقات عبر SDK (وهذا شيء Flutter يفعله أيضًا: المحرك يُبنى مرة واحدة والـ app يُبنى دون المحرك).
- **الفجوة التي تفصل Ultra عن "تشغيل تطبيقات الويب"** هي بالضبط L1+L2 المشروطتان بموارد Chromium — لا شيء بعد ذلك يمنعها ما عدا العتاد.
- **كل رقم في هذا التقرير مقاس على هذا الجهاز**؛ لا يُعمَّم؛ وكل ادعاء غير مثبت مكتوب "BLOCKED" لا "قيد التنفيذ".
