# Ultra — الحالة الهندسية المبنية على الأدلة

**تاريخ الفحص:** 2026-12-01 (Asia/Riyadh). هذه الوثيقة تتقدم على تقارير الإنجاز التاريخية عند وصف الحالة الحالية؛ لا تمحو تلك التقارير.

## 1. الهوية والنطاق

- المستودع الرئيسي المثبت بالمحتوى: `https://github.com/dopa851397-jpg/ultra-framework`.
- خط الأساس: `447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6`، الفرع الافتراضي `main`، لا tags؛ 310 مسارات متتبعة عند البداية.
- الحساب المرتبط بالرابط المقدم يعرض مستودعين عامين فقط؛ لا نستطيع جرد مستودعات خاصة دون مصادقة.
- مستودع المحرك: `https://github.com/dopa851397-jpg/my-web-renderer`، `main@28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48`؛ `main-pruned@2ce4bd7bc838890c304c21239117c6876668f490`؛ لا tags. جرد Git الكامل: **71,762 مسارًا**. فحص محتوى انتقائي للوثائق وICU ورؤوس الإصدارات ومواضع تكامل Blink/Skia، وليس مراجعة سطرية لـ71 ألف ملف.
- الشجرتان المستنسختان نظيفتان قبل تشغيل الأدوات. لا توجد شجرة مستخدم محلية سابقة. ناتج `__pycache__` ظهر من الاستيراد أثناء الفحص فقط.
- القراءة العامة: مثبتة بـ clone وGitHub REST. موصل GitHub: `unsupported`. لا قناة مصادقة كتابة؛ صلاحية حساب المالك نفسها **غير قابلة للتحقق** من API المجهولة (`permissions=null`). لا push ولا تغيير إعدادات ولا دمج.
- قرئ `Ultra_Master_Reference.md` كاملًا (491 newline، 32,842 bytes)، SHA-256: `fa66d0f8b23a83fb713d498da50a3d4832c7f879a872486b7af928fcadca9a1b`.
- البيئة: Linux x86_64، Debian 13، kernel 6.1.189+، glibc 2.41، GCC 14.2.0، Python 3.13.18، معالجان افتراضيان، RAM نحو 1.94 GiB، بلا swap. أضيفت حزم اختبار Xvfb/Wayland headers/xkbcommon/Vulkan headers وGNU time إلى بيئة العمل، لا إلى المستودع.

الأدلة الخام الصغيرة: [`testing/evidence/2026-12-01/`](testing/evidence/2026-12-01/). لا تُحفظ ثنائيات أو مفاتيح شهادات الاختبار في Git.

## 2. تفسير الحالات

`IMPLEMENTED`: تنفيذ فعلي مع اختبار للنطاق المحدد فقط. `PARTIAL`: بعض السلوك موجود وبعضه ناقص. `STUB`: واجهة/تنفيذ شكلي لا يحقق السلوك. `PROPOSED`: تصميم فقط. `NOT TESTED`: شفرة/مسار لم يعاد اختباره هنا. `BROKEN`: إخفاق مثبت. `MISSING`: غير موجود في المصدر المتاح. نجاح suite لا يحوّل Web API أو منصة كاملة إلى IMPLEMENTED.

## الحالة الحالية بعد التنفيذ المحلي — تُقدَّم على جدول خط الأساس أدناه

| النطاق الذي تغير | الحالة الحالية | الدليل / الحد |
|---|---|---|
| UBuild صحة local actions على GCC/POSIX | IMPLEMENTED | 31 اختبارًا ناجحًا: headers/tool/output hashing، لكل TU، أسماء غير متصادمة، archives جديدة، actual linker inputs، lock/atomic publication. لا daemon أو hermetic sandbox أو remote CAS. |
| Test/ELF gates | IMPLEMENTED | PASS/PARTIAL/SKIP/FAIL/TIMEOUT، deadlines وstrict skips؛ missing/archive/non-ELF ترفض. ELF المضيف **يفشل** MSV القديمة بصورة صحيحة؛ Ubuntu20.04 لم يُختبر هنا. |
| حماية credentials عبر HTTP redirects | IMPLEMENTED | 5 إخفاقات فعلية قبل الإصلاح؛ بعده net68/0/0 وWebRuntime95/0. scheme/host/port، إبقاء same-origin ورفض userinfo/non-HTTP. بقية Fetch/CORS لا تزال PARTIAL. |
| Frontend/types/IR/optimizer/native-static profile | IMPLEMENTED ضمن `native-static-v0` فقط | 22 اختبارًا بما فيها compile/run/pixel oracle/package relocation. Python frontend مستقل، GCC machine-code bootstrap. اللغة العامة/modules/tasks وUltraCC **MISSING**. لا HTML5/DOM/CSS/Web frameworks. |
| App-specific runtime للشريحة المحددة | IMPLEMENTED ضمن الشريحة فقط | core/UCL/software gfx؛ لا JS/network/ICU في closure. ليس pruning آمنًا لكل تطبيق JavaScript؛ full SDK يبقى superset. |
| Framebuffer IO failure | IMPLEMENTED | `/dev/full` كشف نجاحًا كاذبًا في SavePpm؛ أصبح write/close failure يعيد فشلًا، باختبار gfx وnative E2E. |
| SDK closure/cache/registry bounds | IMPLEMENTED ضمن النطاق المختبر | 18 اختبار أداة وأمان؛ 494 object حقيقي في SDK، 33 payload files، تدفق fresh install/build/run/pack/shared بـ32 PASS/0 FAIL. كاش يعتمد محتوى headers وSDK لا version/size فقط. |
| Package authentication / complete SBOM / release certification | PARTIAL | hashes/path checks ليست توقيع ناشر؛ SBOM القديم لا يزال ناقصًا؛ لا ترخيص Ultra مختار، لا شهادة MSV أو cross-platform. |
| runtime/Linux/ICU القائم | PARTIAL على مستوى المنتج | 7 suites PASS، UPAL PARTIAL: X11=20/0 وWayland SKIP؛ Vulkan14/0؛ hello الحقيقي PASS مجددًا. مشكلات lifecycle/signal/permission policy لم تُغلق. |
| محرك HTML5 (WHATWG tokenizer + tree construction) | IMPLEMENTED ضمن النطاق المحدد | `engine/src/html` يُبنى بـUBuild بلا Blink/V8: 275 فحصًا ذاتيًا (0 إخفاق)، ASan+UBSan+LSan نظيفة، واختبار تفاضلي مقابل parse5 (أداة تطوير فقط): 156,228 مقارنة، 0 اختلاف. **فجوات:** محتويات template، المحتوى الأجنبي SVG/MathML، تحليل الأجزاء، `noscript` مع تعطيل السكربت. لا CSS ولا Layout ولا تنفيذ JS. التقرير: `ULTRA-HTML-ENGINE-REPORT.md`. |
| مجموعات المرحلة الثانية (إعادة تحقق 2026-12-03) | IMPLEMENTED ضمن النطاق المحدد | `tools/testing/run_gates.sh all`: 11/11 عادي، 11/11 ASan+UBSan+LSan، 4/4 TSan، Python 31+23+20. `upal_tests`/`gfxvulkan_tests` لم تُشغَّل محليًا (لا X/Wayland/Vulkan) ونتيجتهما معتمدة على CI؛ `sdk_flow` لم يُشغَّل (registry blobs غير موجودة). التقرير: `ULTRA-PHASE2-VERIFICATION-2026-12-03.md`. |

تفاصيل التغييرات والأوامر: `testing/PHASE-E1-BUILD-GATES.md`، `testing/PHASE-E3-NATIVE-COMPILER.md`، `testing/PHASE-E4-SDK.md`، `security/`، `language/NATIVE-STATIC-V0.md`. جميع النتائج **محلية**؛ لا push ولا GitHub CI لتغييرات الجولة. القياسات المضبوطة ومعايير حدودها في `benchmarks/`.

## 3. خط الأساس قبل تغييرات هذه الجولة

| المكوّن / النطاق | الحالة | الدليل وحدود الادعاء |
|---|---|---|
| Application lifecycle / EventLoop / ThreadPool / resources / logging | PARTIAL | `core/src`، `core_tests` ناجح؛ ليست عزلة عمليات أو إدارة ذاكرة شاملة. signal handler يستدعي `Quit()` التي تستدعي condition_variable، وليست async-signal-safe رغم التعليق. `Context()` قبل initialize قد يفك مراجع null. دورة التقاط shared_ptr في frame pump تحتاج فحص sanitizers. |
| MemoryLedger: تخصيصات متتبعة وميزانية | IMPLEMENTED | اختبارات core وQuickJS وhello؛ لا يعني صفر تسريب لكل malloc/new أو GPU في العملية. |
| UCL probe + pure backend selector | IMPLEMENTED | Linux probe حقيقي + اختبارات حالات مصطنعة للقرار. اختيار اسم `dawn-vulkan`/bit WebGPU ليس ربط Dawn ولا تشغيل WebGPU. |
| Ultra HTML lexer/parser/AST/semantics/types/modules | MISSING | لا شفرة frontend للغة Ultra (AST/دلالات/أنواع/وحدات) في ملفات Git أو تاريخ المسارات المتاح؛ الرؤية بالمرجع فقط. هذا الصف لا يتناول محرك HTML5 (WHATWG) المدرج في جدول الحالة الحالية أعلاه. |
| Ultra IR / optimizer / lowering / native language backend | MISSING | يوجد C++ runtime مبني بـGCC، وليس مترجم Ultra HTML. |
| UltraCC | MISSING | لا مسارات أو مصدر أو اختبار في أي من المستودعين المتاحين؛ تقرير bits.cc التاريخي لا يمكن إعادة إنتاجه من هذين الـcommits. |
| UBuild manifests / graph / parallel compilation / profiles | PARTIAL | `tools/uboot/uboot.py` يستخدم GCC/ar وThreadPoolExecutor؛ الرسم على مستوى الوحدة، تسلسل الوحدات. 24 وحدة مكتشفة محليًا؛ v8_js_tests اختياري مستبعد. |
| UBuild freshness / object naming / archive pruning | BROKEN | خمسة repro مستقلة: header edit لا يعيد البناء؛ artifact محذوف يعتبر up-to-date؛ glob مفقود ينتج archive فارغًا مع exit 0؛ تصادم basename؛ object لمصدر محذوف يبقى في archive. |
| Build daemon / hermetic actions / query DAG / cross toolchain | MISSING | لا يوجد daemon. لا sandbox actions أو toolchain hermetic في UBuild. أرقام UBuild الأقدم لا تصف هذا الكود. |
| QuickJS + engine abstraction + modules / promises / native binding | IMPLEMENTED | `js_tests` ناجح على QuickJS 2024-01-13؛ memory/time limits، relative ES modules واحتواء مسارات. ليس DOM أو test262 كاملًا؛ native Value cross-context/lifetime يحتاج تدقيقًا إضافيًا. |
| V8 adapter / C ABI / engine SDK | PARTIAL | شفرة فعلية في `v8_ultra/`، CI run 46293818328 نجح في بناء V8/checks/pack+verify؛ لم يُبن محليًا ولم يُنزّل artifact للتحقق. نسخة V8 المعتمدة 16.0.137 منفصلة عن renderer 15.8.62.31. |
| Blink integration / Web Compatibility engine | PROPOSED | `blink_ultra/` خمسة ملفات Markdown فقط. لا embedder أو DOM/CSS/layout في Ultra. build-blink تخطاه CI. |
| my-web-renderer standalone build | BROKEN | مصادر حقيقية لكن لا root build graph و0 ملفات Blink bindings/build scripts و0 Mojo tools. لا إعادة بناء ناجحة مثبتة؛ لا حذف إضافي. |
| ICU 78.2 + data | IMPLEMENTED | بُني 457 مصدرًا من renderer الحقيقي؛ hello_ultra حمّل icudtl.dat وطبع `١٬٢٣٤٫٥` وRESULT:PASS. هذا ليس shaping داخل renderer. |
| GFX CPU framebuffer / blending / 5×7 text | IMPLEMENTED | `gfx_tests` وhello render ناجحان. لا CSS renderer ولا Unicode shaping أو image decoding متكامل. |
| Vulkan offscreen triangle | IMPLEMENTED | 14 check، 0 failure على lavapipe. ليس WebGL/WebGPU ولا compositor عام. |
| Vulkan X11 swapchain | NOT TESTED | شفرة فعلية في `gfxvulkan/src` وتقرير تاريخي؛ لم يشمله اختبار offscreen في خط الأساس. |
| UPAL X11 | IMPLEMENTED | 20 check: نافذة Xvfb فعلية وpresent/readback/events/resize. |
| UPAL Wayland | NOT TESTED | `wl_window.cpp` فعلي وليس stub، بُني لكن قسم الاختبار طبع SKIP بلا compositor. |
| HTTP/HTTPS/DNS/WS/WSS | PARTIAL | net_tests:58 check،0 failure،0 skip؛ OpenSSL chain/hostname tests حقيقية. HTTP/1.1 subset، DNS blocking، لا ضمان WHATWG؛ redirect يحتفظ بالترويسات الحساسة بين origins (مخاطرة من مراجعة المصدر). |
| Fetch/CORS/cookies/localStorage/timers/text codec/URL | PARTIAL | webrt_tests:95 check،0 failure؛ URL absolute-only؛ fetch نصي أساسًا؛ CORS آخر redirect فقط؛ cookies بلا PSL كامل؛ nullable policy تسمح بالوصول إذا لم يحقن المضيف سياسة. |
| sessionStorage / IndexedDB / Workers / Streams / Service Workers / Web Crypto | MISSING | لا تنفيذ فعلي مثبت في Ultra؛ وجود مصادر Chromium في renderer لا يغير ذلك. |
| Security / isolation | PARTIAL | حدود JS ومسارات modules وبعض permissions موجودة. لا OS sandbox أو process isolation؛ لا مراجعة ثغرات مكتملة أو fuzz/sanitizer gate. |
| CLI create/build/dev/pack + SDK registry | PARTIAL | شفرة تنفيذية حقيقية؛ cache التطبيق يهمل headers وتغيّر محتوى SDK بنفس version؛ dev --watch إعادة تشغيل لا state-preserving hot reload. registry الملتزم يشير إلى blob غير ملتزم؛ تثبيت fresh checkout ليس دليل نجاح. |
| SDK packaging isolation | PARTIAL | `pack_sdk.py` يجمع جميع static_lib بما فيها v8 adapter غير المربوط، مع manifest يعلن V8 غير مضمن؛ يحتاج اختبار shared link fail-closed. |
| Package manager | PARTIAL | registry تنزيل SDK والتحقق من hashes، وليس dependency solver/lockfile لحزم اللغة. لا توقيع أو مصدر ثقة مستقل؛ checksum ليس authentication. |
| App-specific Runtime | PROPOSED | optimized profile يعيد superset نفسه، `droppable_with_safe_proof=[]` قرار محافظ صحيح؛ لا pruning مثبت. |
| Packaging (UltraPack / CLI / uboot) | PARTIAL | 3 مسارات متداخلة؛ بيانات ICU ليست مرفقة في uboot tarball العام؛ تراخيص/SBOM/closure/reproducibility تحتاج إصلاحًا، خصوصًا SDK shared mode. |
| Debugger / Inspector / Profiler | PROPOSED | وثائق/مصادر upstream، لا أدوات Ultra تفاعلية مثبتة. |
| React/Vue/Svelte/Angular/Solid/Next/Nuxt | MISSING | fixtures الحالية package.json للكشف فقط، وليست تطبيقات framework فعلية. hello-html معيار قبول HTML/JS غير مشغّل. |
| WPT / fuzz / reproducibility / performance CI | MISSING | تقارير تاريخية وbench utilities ليست harness ملتزمًا لكل هذه المجالات. |
| Windows/macOS/Android/iOS | NOT TESTED | بعض #ifdef في UCL، لكن net/UPAL/CLI يعتمد POSIX/Linux؛ لا builds/runs لهذه المنصات. لا SUPPORTED. |
| MSV symbol gate | BROKEN | `audit-glibc-symbols.sh` ينجح لملف مفقود ولـ.a بسبب تجاهل أخطاء objdump. فحص ELF حقيقي يرفض GLIBC_2.38/GLIBCXX_3.4.31 أمام سقف 2.31/3.4.28. |
| SBOM/license audit | PARTIAL | SBOM 30 مدخلًا بلا dependency edges وUUID غير صالح، OpenSSL/Wayland/xkbcommon غير مسجلة؛ لا LICENSE أصلي لـUltra. تراخيص Chromium ليست «Apache-2.0 للأغلبية» كما تقول Notices القديمة. |

## 4. نتائج الاختبار الحالية لخط الأساس

```sh
python3 tools/uboot/uboot.py --jobs 2 test core_tests gfx_tests js_tests ucl_tests net_tests webrt_tests
python3 tools/uboot/uboot.py --jobs 2 test upal_tests gfxvulkan_tests
python3 tools/uboot/uboot.py --renderer "$RENDERER" --jobs 2 build hello_ultra
./build/hello_ultra/hello_ultra --out-dir build/audit-hello --renderer "$RENDERER"
```

- 6 suites ثم 2 suites: **8 نجحت، 0 فشلت**، مع **Wayland sub-suite متخطاة**. لا ينبغي تفسير exit=0 لـUPAL كتحقق Wayland.
- net:58، webrt:95، X11:20، Vulkan:14 check؛ core/js/ucl/gfx لا تطبع عداد assertions شاملًا، لذلك لا نخترع مجموعًا.
- hello: exit=0، ICU/JS/render PASS، ledger 1733 allocs/1733 frees؛ نطاق ledger فقط.
- أول محاولة قياس لم تبدأ أي اختبار لأن `/usr/bin/time` لم يكن مثبتًا (exit127). أضيفت الأداة وأعيدت الأوامر؛ ليس هذا إخفاق اختبار منتج.
- الأرقام التاريخية لم تُستخدم كأرقام أداء جديدة. القياسات الجديدة وسياقها في `benchmarks/`.

## 5. CI: المراقَب ليس الموعود

من GitHub REST بتاريخ الفحص، لنفس commit الأساس:
- [ultra-engine 46293818328](https://github.com/dopa851397-jpg/ultra-framework/actions/runs/46293818328): success؛ V8 build/checks/SDK verify success، **build-blink skipped**.
- [ultra-compat 46293818280](https://github.com/dopa851397-jpg/ultra-framework/actions/runs/46293818280): success؛ hello external/physical lab skipped.
- [nightly 46421544968](https://github.com/dopa851397-jpg/ultra-framework/actions/runs/46421544968): **failure** في Install toolchain لـmsv-symbol-gate؛ build-and-test-linux نجح. لا نعرف السبب التفصيلي لتنزيل الحزم دون log؛ لا نخمن.
- renderer: 0 workflow runs، ولا `.github/workflows` في الشجرة.
- لم يجر CI لأي تغييرات محلية جديدة؛ نجاح CI السابق لا يشملها. upload steps تحمل continue-on-error، فنجاح workflow لا يثبت توافر artifact للتنزيل.

## 6. الحفاظ / التنظيم / العزل / المفقود

**نحافظ:** core/UCL/GFX/UPAL والاختبارات؛ QuickJS وواجهة js::Engine؛ net/OpenSSL؛ ICU؛ upstream build pipeline المثبتة. **لا** نحذف GN/Ninja/depot_tools/Clang التي يحتاجها upstream.

**نعزل:** C ABI لمحرك V8، WebAdapter المستقبلي، graphics/platform backends، toolchain bootstrap، build actions وpackaging. **نعيد تنظيمًا محدودًا:** action freshness في UBuild، مشاركة object manifest مع UltraPack، فصل graph مكتبات Application SDK عن محرك V8، الأدلة الحديثة عن التقارير التاريخية.

**تكرار:** URL/base64 في net وwebrt باختلاف semantics؛ compiler orchestration في UBuild وSDK/UltraPack/CLI؛ notices/SBOM متفرقة؛ ICU نسختان متوقعتان عند V8 (ABI upstream) وnative (ليس حذفًا آمنًا).

**يُبنى جديدًا:** frontend/typed IR/Ultra codegen واختباراته، daemon، native ABI عام ذو إصدار، web adapter، أدوات debug، package solver، portability labs.

**لا اعتماد حذف آمن مثبت** في هذا الفحص. لا استبدال TLS/codecs. `docs/architecture/decisions/` يوثق الفصل والقيود؛ لا اختيار ترخيص أو منصة نشر نيابة عن المالك.

## 7. ما أُغلق وما بقي

- **أُغلق بالنطاق المختبر:** repro البناء الخمسة و31 regression، test/ELF gates، cross-origin credentials، native-static compiler slice، SDK closure/cache، 5 عيوب registry مثبتة إضافية (منها uninstall traversal)، وتدفق SDK المحلي الحقيقي.
- **P0/P1 runtime security:** signal handler غير async-signal-safe، دورة frame callback، Context قبل initialize، null permission policy، CORS لكل hop، lifetimes عبر JS/native؛ تحتاج regressions وASan/UBSan/LSan. لا ادعاء عزلة عمليات.
- **P1 release/dependencies:** توقيع وrollback للregistry، SBOM مطابق للartifact ومكتمل التبعيات والتراخيص، توحيد engine verifier، sysroot MSV صالح، ضبط data/ABI pins. Notices وصفت حدودها وصارت SDK تشحن نصي QuickJS/ICU؛ ليس تدقيق ثغرات كاملًا.
- **P2 tooling/language:** daemon/CAS/DAG scheduler وsemantic incremental؛ modules/functions/tasks/state/ABI versioning وdirect codegen/UltraCC لاحقًا. لا استبدال مترجم بناءً على الثوابت فقط.
- **Web/platform:** runner لـBlink/L2، WPT وتطبيقات framework حقيقية، shaping/compositor، portability labs. عدم وجود هذه الميزات ليس مشكلة صلاحية Git وحدها؛ هو عمل هندسي باقٍ.

العوائق الخارجية الحقيقية: مصادقة push غير متاحة؛ Blink preflight يرفض CPU/RAM/disk (2 CPU/1.94 GiB/~20GiB حر مقابل 8/30/110 في script)؛ مصدر UltraCC غير موجود؛ اختيار ترخيص وتحديد سياسة نشر iOS يحتاجان المالك؛ منصات أخرى تحتاج أجهزة/toolchains.

**لا تُستخدم هذه العوائق لتسمية الأعمال المحلية المفقودة «منجزة».** أوامر ونتائج الجولة وcommits وpatch delivery موثقة في `REPORT-2026-12-01-FOUNDATION.md`؛ تقارير التاريخ السابق محفوظة لا تُحسب كاختبارات جديدة.
