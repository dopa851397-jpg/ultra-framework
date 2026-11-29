# Ultra SDK & Build System — المعمارية (2026-11-28)

> **الحالة القصوى لهذه الوثيقة**: كل ما يصفه هنا **مُنفَّذ ومُختبَر على Linux x86_64 في هذه البيئة** (إلا ما صُرّح بأنه تصميم Phase 7/Remote Build).
> لا Blink ولا V8 في أي حزمة SDK حتى الآن — وكل ما يتعلق بهما **BLOCKED/PREPARED** موثق هنا بلا التباس.

## 1) المبادئ الحاكمة

1. **ابنِ المحرك مرة واحدة، استخدمه لبناء أي عدد من التطبيقات** — لا إعادة بناء لـ Blink/V8 (وللمحرك الحالي: لا إعادة ترجمة لـ 494 كائنًا) في مسار التطبيق.
2. **UBuild يبقى نظام بناء Ultra** للمشاريع من المصدر. gn/ninja/depot_tools/Torque/mksnapshot **مسموحة فقط** داخل Engine Build Pipeline المعزول (`tools/engine/`) ولا تتسرب لأي مسار تطبيق.
3. **التطبيقات تفتقر إلى أدوات بناء Chromium**: `ultra build` = g++ + python3 stdlib + حزمة SDK مثبتة — لا node، لا bun، لا chromium.
4. **لا تدّع دعم منصة/إطار قبل بناء+تشغيل+اختبار فعلي**: اليوم Linux x64 فقط؛ React/Vue/Svelte/Angular **BLOCKED** (لا DOM حتى L1/L2)؛ Windows/macOS/Android/iOS **BLOCKED**.
5. **إن لم يكن حذف مكوّن آمنًا بإثبات، يُحتفَظ به** — Adaptive Analyzer يبقى conservative superset (`droppable_with_safe_proof=[]`).

## 2) المساران المنفصلان

```
Engine Build Pipeline (مرة واحدة لكل إصدار محرك)          Application Build Pipeline (لكل تطبيق)
─────────────────────────────────────────────────         ─────────────────────────────────────────
tools/engine/engine_build.py                             ultra create / ultra build / ultra pack
  preflight → fetch → build → stage                        ultra.app.json ← تحليل المشروع
  (ULTRA_ENGINE_DIR=/home/user/ultra-engine)               → كشف الإطار (package.json)
  gn/ninja مسموحة هنا فقط                                 → توليد gen/embed_main.cpp
        ↓ stage                                                ↓ content-addressed cache (~/.ultra/cache)
  sdk-dist/ultra-sdk-<ver>-<plat>-<arch>.tar.gz            → ربط بـ SDK (static افتراضيًا / --shared)
        ↓ registry (content-addressed)                         ↓
  ultra sdk install linux → ~/.ultra/sdk/<id>              build/<plat>-<config>/<app> (ثنائي مستقل)
        ↓ كل الملفات sha256-مُتحقق منها                        ↓
        └──────────────► ultra build لا يعيد بناء أي شيء من المحرك
```

## 3) بنية SDK (`ultra-sdk-0.1.0-linux-x64/`)

| المسار | المحتوى |
|---|---|
| `sdk.json` | بصمات sha256 + أحجام **كل ملف** في الحزمة؛ sdk_format=1؛ الإصدارات الفعلية (QuickJS 2024-01-13، ICU 78.2، **Blink/V8: `included:false`**)؛ الـ profiles؛ تبعيات الربط |
| `VERSION` | `0.1.0` |
| `include/ultra/**` `include/ucl/**` | 22 رأسًا عامًا (core/gfx/js/net/webrt/upal/gfxvulkan/ucl) — رؤوس QuickJS الداخلية **لا تُشحن** |
| `lib/libultra_runtime.so` | المحرك كاملًا (ICU static داخليًا، QuickJS static داخليًا) — 9,269,856 B |
| `lib/libultra_runtime.a` | مكتبة static بنفس الكائنات (`-fPIC -fvisibility=default`) — 14,193,786 B |
| `lib/libultra_runtime.pc` | pkg-config (`prefix=/usr/local` افتراضيًا، قابل للتغيير بـ `--prefix`) |
| `lib/cmake/UltraConfig.cmake` + `UltraConfigVersion.cmake` | relocatable عبر RELATIVE_PATH — targets `ultra::runtime` / `ultra::runtime_static` |
| `share/ultra/icudtl.dat` | بيانات ICU الثنائية — 10,824,576 B (تُفحص بصمة `DA 27` عند التعبئة) |
| `THIRD-PARTY-NOTICES.md` `SDK-MANIFEST-NOTES.txt` | التراخيص والتنويه الصريح بحدود SDK |

**الحجم المقاس**: tarball **12,130,331 B** (12.1 MB) · مفكوك **~32.8 MB** (34,365,041 B staged) · sha256 الأرشيف `cf89e0ae1deeef60e97f6569346225e2cf123017fb7bdc3ffd9d5fe906388200`.

التسميات: `ultra-sdk-<runtime_version>-<platform>-<arch>.tar.gz` — المنصات/المعماريات غير القابلة للبناء هنا تُرفض بـ `die()` صريح (لا تُعلَن).

## 4) Engine Build Pipeline (`tools/engine/engine_build.py` + `engine-lock.json`)

- **engine-lock.json** يثبّت: V8 @ `3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c` (**16.0.137** — نفس بين DEPS الجذر لـ Blink)، Blink renderer @ chromium `44de502460558dfb607c2a8054500cdc0e4607ad` (sparse `third_party/blink/renderer`)، ومتطلبات المضيف (≥16 GB RAM / ≥100 GB disk / gn / ninja / python≥3.11). **V8 مبني ومُختبَر الآن (16.0.0 أُرشف؛ 16.0.137: UBuild 9/9 + l1_audit 24/24 — انظر ENGINE-MANIFEST.md)؛ Blink ما زال غير مبني** (الموارد — انظر `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md`).
- `preflight` **يقيس فعليًا** (RAM/disk/أدوات) ويُرجع `BLOCKED` (exit 3) على هذا المضيف: RAM 1.9 GB، قرص 17.1 GB، gn مفقودة. هذا هو المقصود من خط الأنابيب: فشل صريح بدل نجاح مدّعى.
- `fetch`: استنساخ pinned (لا-checkout + fetch للكـ commit المحدد + sparse-checkout لـ Blink + `rev-parse HEAD == commit` **إجباري** — لا تسامح مع مراجعة مختلفة)؛ يرفض لمس مجلد موجود (غير تدميري).
- `build`: يشترط preflight READY ثم `gn gen` + `ninja v8_monolith torque mksnapshot` و`ninja blink_core blink_bindings gen` — بيئة معزولة؛ الفشل يوقف المسار برمز فشل وبدون أي ادعاء.
- `stage`: ينسخ `libv8_monolith.a` ومخرجات blink **فقط إذا وُجدت فعليًا**؛ يرفض staging لحزمة SDK من لا شيء.
- `depot_tools`: معلن BLOCKED في القفل (CIPD bootstrap فشل على linux-amd64 — 2026-11-28) — **لم تُخترَع مراجعة**.

## 5) Artifact Registry (`tools/registry/registry.py`)

- content-addressed (`blobs/<sha256>.tar.gz`)، `index.json` كفهرس، التحقق من بصمات كل ملف في `sdk.json` عند **الإضافة** و**التثبيت** معًا (لا ثقة بأي منهما).
- `install`: نسخ/تنزيل إلى staging → استخراج في `.tmp-*` → تحقق sha256 لكل ملف + **رفض أي ملف غير مسجل** → `os.replace` ذري → `.ultra-installed.json` → `current` symlink عبر replace ذري. إعادة التثبيت **no-op دون إنترنت**.
- التنزيل من http(s): GET عام فقط، **استئناف Range**، تحقق sha256 إجباري. **لا تُرسل أسرار المستخدم ولا ملفات مشاريعه أبدًا** (راجع `docs/REMOTE-BUILD.md`).
- على هذا المضيف: مثبّت ومُختبَر مع registry محلي (`registry/` في المستودع) — `sdk install/verify/list/uninstall` تعمل؛ خادم CI البعيد **لم يُنشر** (قرار نشر، لا ميزة ناقصة من جهة الكود).

## 6) Application Build Pipeline + Cache + Incremental (`tools/ultra/ultra`)

1. يقرأ `ultra.app.json` (`name/app_id/version/entry/assets`).
2. **كشف الإطار** من `package.json` (react/vue/svelte/@angular/core/solid-js/preact/…) — يُطبع ويُسجَّل في `ultra-build-report.json` مع `runtime_support: BLOCKED` لأي إطار ويب (لا DOM).
3. يولّد `gen/embed_main.cpp` (بايتات entry مضمنة — التطبيق النهائي لا يحتاج الملف الأصلي ولا node/bun).
4. **كاش content-addressed** في `~/.ultra/cache/objects/<aa>/<sha256>` بمفتاح = sha256(compiler_id + flags + source_sha256 + sdk_pkg_id + link_kind)؛ تحقق size+وجود قبل الاعتماد؛ **LRU eviction عند تجاوز `ULTRA_CACHE_CAP_MB`** (افتراضي 1024)؛ عدّادات hits/misses محفوظة في `index.json`.
5. ربط: `static` افتراضيًا (ثنائي مستقل ~1.09 MB مع `--gc-sections -ffunction-sections`) أو `--shared` (22,984 B + rpath إلى SDK).
6. **لا مصدر محرك يُترجم أبدًا في هذا المسار** — مقتبل بالاختبار الآلي `tests/sdk/sdk_flow_test.sh` §3.
7. الناتج: `build/<plat>-<config>/<app>` + `ultra-build-report.json` (platform/sdk/link/كائنات/cache/size/sha256/duration) — جاهز لأي CI.

## 7) التغليف من SDK والعلاقة مع UltraPack

| نمط UltraPack | من أين يُنتَج اليوم |
|---|---|
| A — Single Executable | المكافئ في مسار SDK = الربط static الافتراضي لثنائي مستقل (لا blob ICU مضمن — التطبيق لا يستدعي ICU في القالب الحالي) |
| B — Native Bundle (tar.gz / .deb) | `ultra pack --format tar.gz\|deb` — من ثنائي **مبني بالفعل** ضد SDK (يُثبَّت بنجاح: dpkg install → تشغيل → remove، مقاس 2026-11-28) |
| C — Adaptive Package | يبقى UltraPack من المصدر فقط (تحليل المكونات يتطلب معرفة وحدات UBuild) — mapping موثق، لم يُختلق تحليل على ثنائي جاهز |
| D — Library Mode | نواة SDK نفسها: `libultra_runtime.so` + headers + `.pc` + `UltraConfig.cmake` — يُستهلَك من أي مشروع C++ خارجي |

UltraPack **لم يُعدَّل** هذه الجولة (zero changes — فقط يُعاد استخدامه كما هو في توثيق/تقرير المقارنة).

## 8) Runtime Modules والـ Profiles

- `compatibility` (افتراضي): كل المكونات المتاحة — الأولوية للتوافق.
- `optimized`: اليوم = superset نفسه (لا حذف آمن مُثبت بعد؛ Adaptive: `droppable_with_safe_proof=[]`). أي حذف مستقبلي يمر عبر إثبات اختباري-توافقي وإلا يُحتفَظ بالمكوّن.
- لا يوجد Module Loader ديناميكي للوحدات (لا dlopen لوحدات Runtime) — المكونات تُختار **وقت الربط** عبر static/--shared والكاش؛ لا تحمل عند الطلب بعد. (ميزة معلنة للمستقبل، لا ننسى إعلانها ناقصة.)

## 9) ما لم يُنفَّذ بعد ( بصراحة )

1. **Blink غير مبني** على أي مضيف. **V8 مبني ومربوط ومُختبر** على مضيف التطوير (2026-11-28/29 — `v8_js_tests` PASS، UBuild 9/9، `l1_audit` 24/24)، ومنذ 2026-11-29 توجد **Ultra Web Engine SDK** حقيقية معزولة (§12) — لكنها **غير مدمجة بعد في Application SDK** عمّدًا: THIRD-PARTY-NOTICES/SBOM للمحرك شرط قبل أي شحن داخل تطبيق، والوضع الافتراضي للتطبيقات يبقى QuickJS. ولا يدّعي أحد أنها تشغّل تطبيقات الويب — L2 يتطلب Blink (BLOCKED).
2. **Windows/macOS/Android/iOS**: SDK/CLI/اختبارات غير موجودة على تلك المنصات — BLOCKED (toolchains + labs).
3. **React/Vue/Svelte/Angular**: كشف الإطار يعمل؛ التشغيل الفعلي BLOCKED (لا DOM/CSS حتى L1/L2)؛ لا يوجد "production build test" يُحتسب لمجرد عبور البناء.
4. **Remote/CI registry الحقيقي** (http(s) hosting + signing + provenance): تصميم في `docs/REMOTE-BUILD.md`؛ غير منشور.
5. **LTO**: غير مفعّل بعد (GCC LTO عبر كل الكائنات يكلف زمن بناء؛ مؤجل لقياس)؛ `--gc-sections` مفعّل ومقاس.
6. **.deb Depends**: يُشتق من ldd عبر جدول soname→package (libm/ld-linux→libc6 …) — مجهز للحالات الشائعة؛ أي soname غير معروف يُطبع تحذيرًا صريحًا (لا تخمين صامت).

## 10) الأمان والخصوصية (حدود The product)

- بناء التطبيقات **محلي 100%** — بلا أي طلب شبكة. التثبيت من registry محلي أو http(s) GET عام فقط.
- **لا** تُرسل ملفات المشروع أو env أو tokens لأي خادم في أي مسار من مسارات CLI.
- SDK يُتحقق ببصماته قبل أي ربط — ملف تالف يُرفض في `ultra sdk verify` وتفشل الحزمة عند التثبيت.
- القوالب لا تنشئ أي واجهة صلاحيات؛ رفض الصلاحيات الافتراضي يبقى داخل runtime (kCookies/kLocalStorage/kNetwork …).

## 11) خريطة الملفات

```
tools/sdk/pack_sdk.py        بناء SDK من المصدر عبر UBuild (يشترك في نمط ultrapack)
tools/engine/engine_build.py + engine-lock.json    مسار بناء المحرك المعزول
tools/registry/registry.py   content-addressed registry (محلي/http)
tools/ultra/ultra            CLI كامل (create/doctor/sdk/build/dev/pack/clean/cache/version)
sdk/templates/minimal/       قالب التطبيق (host.cpp + ultra.app.json + package.json + main.js + README + assets/)
registry/                    registry محلي لهذا المستودع (index.json + blob sha256)
tests/sdk/sdk_flow_test.sh   27 فحصًا end-to-end (بما فيها verify سلبي)
tests/sdk/fixtures/          package.json fixtures للكشف: react/vue/svelte/angular/solid/preact/vanilla
docs/SDK-ARCHITECTURE.md     هذه الوثيقة
docs/REMOTE-BUILD.md         تصميم Remote Build/CI (تصميم فقط)
docs/SDK-AUDIT-2026-11-28.md تدقيق خط الأساس
```

## 12) الفصل بين "Ultra Web Engine SDK" و"Ultra Application SDK" (2026-11-29)

حدثت فجوة سابقة: كان هناك مساران دون تسمية حاسمة. أصبحا موثقين ومنفذّين كمنتجَين مختلفين:

| | Ultra Application SDK (الحالي، `pack_sdk.py`) | Ultra Web Engine SDK (الجديد، `pack_engine_sdk.py`) |
|---|---|---|
| الغرض | بناء تطبيقات Ultra بواسطة المطور (لا محرك) | استهلاك المحرك (V8 — وBlink عند جهوزيته) دون بناءه |
| المصدر | مكتبات Ultra المترجمة (UBuild) | مخرجات بناء المحرك (monolith + icudtl.dat + ultra_v8_c.h + libultra_v8core.a) |
| المستهلك | `ultra sdk install` في CLI التطبيق | `ultra doctor` / ربط يدوي في UBuild (قيد الدمج)؛ حزمة ENGINE |
| يتضمن | UCL/GFX/JS(QuickJS)/NET/WERT + headers | V8 16.0.137 static + Ultra V8 core + icudtl + d8 + LICENSES |
| لا يتضمن | QuickJS المصدر نفسه | QuickJS (يبقى في Application SDK كما هو)؛ Blink (`NOT_BUILT` حتى الآن) |
| التحقق | `ultra sdk verify` | `tools/sdk/verify_sdk_artifact.py` (sha256 + MANIFEST + LICENSES + تغطية) |
| من يبنيه | المطور من المصدر (UBuild) | يُبنى **مرة واحدة** في `.github/workflows/ultra-engine.yml` (build-v8 → pack+verify) أو على مضيف موثّق؛ المطور لا يحتاج GN/Ninja/depot_tools |
| الحالة | يعمل ومختبر (27/0 في sdk_flow_test) | BUILT+VERIFIED (artifact 48,094,917 B, sha256 `d8daca6e…172496a`, blink.status=NOT_BUILT)؛ غير منشور كـ Release بعد |

قاعدة غير قابلة للكسر: **التطبيقات لا تُعيد بناء المحرك**. أي حاجة لإعادة الترجمة تعني أن SDK منشور ناقصًا — تُصلح في خط بناء الـ SDK لا في خط التطبيق.

---

## ملحق 2026-11-29 — حالة SDK بعد الإطلاق على GitHub

- artifact الوسمي الحقيقي: `ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` · 48,094,917 B · sha256 `d8daca6e552f3fb0273e3f959fda8a6c9881226c5cb949122c206ade4172496a` · `verify_sdk_artifact.py` = **VERIFY=PASS** · `blink.status=**NOT_BUILT**`.
- **لم تُعَد الحزمة على CI بعد**: وظيفة `Pack + verify` تعمل فقط بعد نجاح `build-v8-linux-x64` كاملًا؛ تشغيل `46271356747` وصل إلى `Run engine checks` كآخر خطوة (l1_audit)، ولم يبلغ `Pack + verify`.
- لا يُطبَّق `--require-blink` حتى أول `build-blink` أخضر موثق؛ الفشل هناك هو السلوك الصحيح (وليس خطأ في الأداة).
- بعد نجاح `build-blink`: `pack_engine_sdk.py --v8-root <root> --blink-libs <dir> --require-blink` ثم `verify_sdk_artifact.py`؛ ثم تحديث `engine-lock.json`/`sbom.cdx.json` بالتجزئات و`blink.status=LINKED`؛ ثم L2–L7.
- الحصة (artifacts) على مستوى الحساب مستنفدة حاليًا — أي حزم مستقبلية قد تفشل الرفع (أدوات الحزم والأدلة تعمل؛ الرفع عبر `continue-on-error`).
