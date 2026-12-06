# Ultra — تقرير الجولة الهندسية 2026-12-01

## الخلاصة التنفيذية

**أُنجز تنفيذ فعلي واختبارات وقياسات، لا خطة فقط.** حُفظ الـruntime القائم، وأُصلحت صحة البناء وبوابات التحقق وتسريب credentials في redirects، وأُضيف مسار مترجم أصلي صغير ومعلن الحدود، وأُصلح عزل SDK وكاش التطبيق وحدود registry. الناتج ليس Ultra مكتملة، ولا HTML5 engine، ولا UltraCC، ولا إصدارًا عامًا.

- الفرع المحلي: **`engineering/2026-12-01-foundation`**.
- خط الأساس: **`447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6`**.
- commit التنفيذ الذي أُعيدت عنده الاختبارات والقياسات على شجرة نظيفة: **`a1408eef1dbd16ac8b3c9b1a0c95f7c6bed04167`**. commit التسليم اللاحق وثائق/أدلة فقط؛ يمكن استخراج هويته بـ`git log --diff-filter=A -- docs/REPORT-2026-12-01-FOUNDATION.md`.
- renderer المفحوص والمستخدم لـICU: **`28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48`**.
- **لا push، لا merge إلى main، لا حذف فروع، ولا GitHub CI جديد.** القراءة العامة نجحت؛ لم تتوفر قناة مصادقة للكتابة، ولا ندّعي معرفة صلاحيات حساب المالك من API عامة. موصل GitHub أعاد `unsupported`.

## 1. ما كان موجودًا وما تغير

قُرئ المرجع المرفق كاملًا قبل القرارات؛ حُفظت نسخة وبصمتها في `reference/`. فُحص الحساب ومستودعاه العامان، refs/commits، الشفرة والواجهات ومسارات الاستدعاء وmanifests والاختبارات وCI والتبعيات والتراخيص. جرد renderer كامل بالمسارات (71,762)، لكن مراجعة محتواه انتقائية وليست تدقيقًا سطريًا كاملًا.

كان core/UCL/QuickJS/ICU/CPU gfx/X11/Vulkan والشبكة يعمل محليًا ضمن حدوده. لم يوجد frontend/IR/UltraCC أو Blink مدمج. لم تُعد كتابة هذه المكونات ولم تُحذف أدوات upstream اللازمة. [الحالة التفصيلية](ULTRA-ENGINEERING-STATUS.md) تفصل خط الأساس عن التغييرات الحالية باستخدام IMPLEMENTED/PARTIAL/STUB/PROPOSED/NOT TESTED/BROKEN/MISSING.

| العمل المنفذ | أهم الملفات / سبب التغيير | النتيجة المثبتة |
|---|---|---|
| UBuild correctness | `tools/uboot/actions.py` و`uboot.py`، `tests/ubuild/` | depfiles حقيقية، hashes للمحتوى/tool/output، لكل TU، object names غير متصادمة، recovery، archives جديدة، linker inputs فعلية، نشر ذري وlock |
| بوابات صادقة | `tools/audit-glibc-symbols.sh`، workflow، test runner | رفض missing/non-ELF/archive؛ PASS/PARTIAL/SKIP/FAIL/TIMEOUT ومهلة وstrict skips بدل النجاح الفارغ |
| UltraPack | `tools/ultrapack/ultrapack.py` | يستهلك قائمة objects موثقة ومتحققًا منها بدل glob قد يضم مصادر محذوفة |
| حماية redirect | `net/src/http.cpp` وfixtures/tests | مقارنة scheme/host/effective-port؛ حذف Authorization/Cookie/Cookie2/Proxy-Authorization عند تغير origin، إبقاؤها في same-origin، رفض URL credentials/non-HTTP |
| المترجم المحدود | `compiler/ultra/`، `tools/ultra/ultra`، `apps/native-static/`، `tests/compiler/` | source → AST/spans → names/types → semantic IR → checked folding → scene IR → C++ → UBuild → ELF حقيقي |
| صدق حفظ الصورة | `gfx/src/framebuffer.cpp` و`gfx_tests.cpp` | أخطاء write/close لا تتحول إلى PASS؛ regression فعلي على `/dev/full` |
| SDK closure/link | `tools/sdk/pack_sdk.py` | roots/closure صريحة؛ optional V8 محفوظ لكنه خارج QuickJS SDK؛ unresolved shared symbols تفشل؛ نصا ترخيص QuickJS/ICU مرفقان |
| كاش CLI | `tools/ultra/sdk_actions.py` وCLI | headers المستهلكة/tool/env/SDK contents في المفتاح؛ كشف same-size corruption؛ locking والحفاظ على آخر binary سليم عند الإخفاق |
| أمان registry محدود | `tools/sdk/integrity.py`، `tools/registry/registry.py`، `tests/sdk/` | منع paths/IDs الخارجة عن الحدود، empty verification، duplicate/link/special archive entries، والتحقق عند إعادة التثبيت |
| القياس والتوثيق | `tools/benchmarks/ubuild_matrix.py`، README/CHANGELOG/status/roadmap/ADRs/testing/dependencies | قياسات متكررة فوق مصادر حقيقية مع hashes/أوامر/حدود واضحة، وأدلة النجاح والإخفاق محفوظة |

القائمة الكاملة ملفًا بملف وسبب كل مجموعة في [`testing/CHANGESET-2026-12-01.json`](testing/CHANGESET-2026-12-01.json). قرارات المعمارية الحديثة في `architecture/decisions/0001..0004`؛ القرار التاريخي بمنتج WKWebView استُبدل صراحة، لا بصمت.

## 2. شريحة اللغة التي تعمل فعلًا

```sh
./ultra compile apps/native-static/hello.ultra.html --profile native-static-v0 \
  --name hello_native --out build/native-hello --package build/hello-native.tar.gz
./build/native-hello/hello_native \
  --frame build/native-hello/frame.ppm --report build/native-hello/run.json --text
```

تخرج النصوص `Ultra Native` و`Answer: 42` و`Ready: true` وصورة PPM فعلية. [لقطة ناتجة من البرنامج نفسه](assets/native-static-v0.png)، لا صورة مولدة بالذكاء الاصطناعي ولا mock.

- توجد أنواع `i32/bool/string` وثوابت وتعبيرات ذات precedence، overflow/division checks، bindings ومواقع أخطاء دقيقة، وثلاثة IR artifacts مستقلة.
- compile-time النصي لا يستعمل `eval` ولا ينفذ JavaScript أو يجلب موارد. بيانات المستخدم تُكتب في C++ كبايتات رقمية، لا syntax قابلة للحقن.
- executable يشغل Application/event loop وsoftware framebuffer الحقيقيين. اختُبر بعد النقل مع `PATH` فارغ وrenderer غير موجود، ولا يحتاج Python/Node/Bun/SDK أو مصدر المشروع وقت التشغيل. مكتبات C/C++ النظامية وABI المتوافق تبقى مطلوبة.
- **الحدود:** بنية HTML-shaped صارمة، ثوابت فقط، flow نصي monospace، glyph subset ASCII محدود؛ lowercase تُعرض بأشكال uppercase الموجودة. لا shaping عربي هنا، رغم نجاح ICU العربي في hello القديم. JS/CSS/tags/events غير المدعومة تُرفض.
- GCC هو backend مؤقت لإنتاج machine code. **لا direct native codegen/UltraCC ولا توافق HTML5/DOM/frameworks.** المسار القائم `ultra build` لتطبيقات SDK JavaScript محفوظ.

[مواصفة النطاق والأوامر والقيود](language/NATIVE-STATIC-V0.md) · [تقرير E3](testing/PHASE-E3-NATIVE-COMPILER.md).

## 3. الاختبارات: الأوامر والنتائج

أُعيدت مجموعات Python كاملة عند commit التنفيذ النظيف أعلاه:

```sh
python3 -m unittest discover -s tests/ubuild -v
python3 -m unittest discover -s tests/compiler -v
python3 -m unittest discover -s tests/sdk -v
python3 tools/uboot/uboot.py --jobs 2 test \
  core_tests gfx_tests js_tests ucl_tests net_tests webrt_tests upal_tests gfxvulkan_tests
```

| النطاق | النتيجة | ماذا يثبت / لا يثبت |
|---|---|---|
| UBuild + gates | **31/31 PASS** | GCC/ar/ELF ومشاريع مؤقتة فعلية؛ headers/output corruption/link dependencies وغيرها |
| المترجم | **22/22 PASS** | 15 unit/property/negative + 7 E2E؛ ELF فعلي و**كل بايتات الصورة** مقابل oracle مستقل وrebuild/package relocation |
| SDK/cache/registry | **18/18 PASS** | 9 cache/closure/link + 9 registry safety؛ fixture المكتبة الصغيرة مترجمة فعليًا لكنها ليست بديلًا لاختبار SDK الكامل |
| runtime | **7 PASS + 1 PARTIAL، 0 FAIL** | UPAL: X11 تحت Xvfb =20/0؛ Wayland SKIP لغياب compositor. Vulkan/lavapipe=14/0 |
| الشبكة / WebRuntime | ضمن runtime: **68/0/0** و**95/0** | positive/negative TLS وHTTP/WS/redirects وAPIs المحدودة؛ لا Fetch/CORS standards certification |
| hello + ICU457 TUs | **PASS** | ICU78.2 يطبع `١٬٢٣٤٫٥`، QuickJS2024-01-13 وframebuffer يعملون بعد executor الجديد |
| SDK الحقيقي | **32 PASS / 0 FAIL** | install→verify→create→static/shared build/run→cache→tar/deb→relocated run، ثم corruption/reinstall |

مجموع Python هو **71 حالة مسماة**؛ لا نخلطه بعدد assertions C++ أو فحوص SDK الـ32. داخل property tests توجد 200 تعبير محسوب مستقلاً و800 محاولة malformed input محدودة، لا fuzz campaign شامل. فحوص React/Vue/Svelte/Angular/Solid/Preact في SDK هي **كشف اسم الحزمة فقط**، لا تطبيقات framework أو DOM تعمل.

إعادة تدفق SDK الحقيقي:

```sh
export ULTRA_RENDERER_ROOT=/path/to/renderer-at-28d1a809
SOURCE_DATE_EPOCH=0 python3 tools/sdk/pack_sdk.py --jobs 2 --out-dir build/sdk-proof
python3 tools/registry/registry.py init build/local-registry
python3 tools/registry/registry.py add build/local-registry \
  build/sdk-proof/ultra-sdk-0.1.0-linux-x64.tar.gz
ULTRA_HOME="$PWD/build/fresh-home" ULTRA_REGISTRY="$PWD/build/local-registry" \
  bash tests/sdk/sdk_flow_test.sh
```

يلزم home جديد أو uninstall صريح قبل استبدال نفس version بمحتوى مختلف. استُخدمت حزمة كاملة جديدة من 494 object و33 ملف حمولة؛ ليست blob تاريخية مجهولة في registry المتتبعة.

### الإخفاقات التي كُشفت ولم تُخفَ

- أول 19 regression للبناء أمام الكود القديم: **12 failures + 3 errors**؛ أُصلحت، ثم توسع العدد إلى31 ناجحة.
- redirect regression قبل الإصلاح: **68 checks / 5 failures / 0 skips** على خوادم loopback حقيقية.
- أول native E2E: **22 tests / 1 failure** لأن SavePpm أخفى فشل `/dev/full`؛ الإصلاح واختباره موجودان.
- أول 6 registry tests: **5 failures**، ومنها `uninstall ../keep` الذي حذف sibling داخل مجلد اختبار مؤقت. لا ملفات مستخدم أو أسرار حقيقية استُخدمت.
- strict Wayland: `python3 tools/uboot/uboot.py --jobs 2 --fail-on-skip test upal_tests` → **exit1 متوقع**؛ هذه البيئة لا تتحقق من Wayland.
- MSV: `tools/audit-glibc-symbols.sh build/core_tests/core_tests 2.31 3.4.28 1.3.12` → **exit1 صحيح**؛ المضيف يستهلك GLIBC2.38 وGLIBCXX3.4.31، أعلى من السقفين.
- provisioning القديم لـCI Ubuntu20.04 فشل قبل بناء الكود؛ workflow عُدل لكن **لم يُشغَّل عن بعد**، فلا ندّعي حل العطل الخارجي.

[الأدلة الخام](testing/evidence/2026-12-01/)، خصوصًا `validation-commit.json` و`validated-*` وbefore logs. Python3.8 grammar فُحصت؛ تشغيل Python3.8/Ubuntu20.04 نفسه غير مختبر هنا.

## 4. الأداء وإعادة الإنتاج — أرقام مقاسة فقط

البيئة: Debian13 x86_64، kernel6.1.189+، glibc2.41، GCC14.2، Python3.13.18، **2 vCPU، RAM≈1.94GiB، بلا swap**. UTC للقياسات؛ تاريخ المستخدم المحلي Asia/Riyadh. لم يجر تشغيل build/test منافس أثناء المصفوفة النهائية أو إعادة بناء SDK المزدوجة.

```sh
python3 tools/benchmarks/ubuild_matrix.py --repeats 3 --output build/ubuild-benchmark.json
```

نسخ مصادر core/UCL/gfx الفعلية، **21 TU**، ثلاث مرات لكل jobs1/2، 42 أمرًا و18 تشغيل تحقق؛ لا تعديل لمصادر الفرع ولا kernel-cache flush.

| الحالة | وسيط jobs1 | وسيط jobs2 | compiled/reused عند jobs2 |
|---|---:|---:|---:|
| clean outputs | 18.593s | **12.410s** | 21 / 0 |
| no change | 1.129s | **1.142s** | 0 / 21 |
| تغيير مصدر واحد | 1.227s | **1.233s** | 1 / 20 |
| تغيير header مستهلك | 2.882s | **2.833s** | 2 / 19 |
| حذف executable / relink | 1.214s | **1.285s** | 0 / 21 |
| إصلاح object تالف | 1.168s | **1.171s** | 1 / 20 |
| legacy package لهذه العينة | 0.088s | **0.080s** | ليس compile |

- clean jobs2 مقابل jobs1 ≈**1.50× في هذه العينة فقط**؛ ليس تسارعًا مقارنًا بـUBuild القديم، ولا وعدًا لتطبيقات/محركات أخرى.
- مجموع عمليات ar/link وحدها في clean jobs2: وسيط **0.1840s**؛ relink executable وحده **0.0553s**. باقي الزمن يشمل hash/tool/dependency verification وبدء العمليات.
- أكبر RSS لعملية ابن في clean jobs2 **219680KiB**؛ ليس مجموع peak الذاكرة للشجرة المتزامنة. no-change overhead≈1.14s ما زال كلفة فعلية، لا daemon منجزًا.
- الـheader mutation تضيف تصريحًا غير مستعمل: تعيد ترجمة TUs لكن identical object bytes لا تحتاج relink. وصف الحمل كامل في JSON، لا ادعاء API redesign benchmark.
- **الـ6 clean builds تطابقت بايتاتها** لكل archives/executables عند epoch0. legacy `uboot pack` لا يزال timestamped؛ لا يُسوَّق reproducible.

**SDK كامل بُني مرتين مستقلتين عند commit نظيف وepoch0:** 494 object في كل مرة، **157.32s / 157.56s**، أكبر child RSS **338048 / 341792KiB**. الحزمتان متطابقتان تمامًا، الحجم **12,153,384 bytes**:

```text
SHA-256 ef3bbed06e3d3ed3601031f90172e0c3f74563c489fbcb19fafb2956738a8f8f
```

`.so`=9,287,392B، `.a`=14,216,004B، بيانات ICU=10,824,576B. epoch0 يُثبّت metadata/compiler timestamps، وليس تاريخ البناء الحقيقي. هذا **same-host reproducibility** لا hermetic/cross-host/MSV certification. [كل العينات والأوامر والقيود](benchmarks/MEASUREMENTS-2026-12-01.md).

## 5. Git والمراجعة والتسليم

| commit محلي | الغرض |
|---|---|
| `0e33288` | تدقيق baseline والمرجع والمعمارية وخطة الأدلة |
| `220944a` | actions صحيحة وبوابات build/test/ELF |
| `ad08395` | منع credentials cross-origin في redirects |
| `10faa2c` | native-static compiler + gfx I/O regression |
| `451110c` | SDK closure/cache وregistry integrity boundaries |
| `a1408ee` | benchmark harness وتكامل gates والتوثيق/الأدلة |
| commit هذا التقرير | قياسات نهائية وأدلة clean-commit وتسليم؛ لا تغيير للكود المختبر |

جرى فحص diff/syntax ومراجعة حدود الإدخال والإخراج والتوليد/الاستخراج. لم تُضف حزمة Python خارج stdlib إلى compiler/build tools؛ Pillow استُخدمت **لتحويل لقطة PPM إلى PNG للتقرير فقط** وليست اعتماد تشغيل أو بناء للمشروع. لم تُعدّل مكتبات upstream أو تُحذف تبعيات. هذا لا يعادل formal audit أو CVE scan أو تدقيق كل مصادر renderer.

التسليم يتضمن سلسلة `git format-patch` كاملة فوق baseline ونسخة مصدر tracked؛ لا ثنائيات engine ضخمة أو ملفات شهادات خاصة داخل Git. ملف SHA256SUMS يثبت سلامة ملفات التسليم، لا هوية ناشر موقَّعة. تُراجع أرقام commit والشجرة النظيفة في ملخص التسليم الخارجي.

لتطبيق patches على نسخة baseline نظيفة، دون مساس بـmain:

```sh
git status --short                 # احتفظ بأي تغييرات لديك أولًا؛ يلزم worktree نظيف
git switch -c review/ultra-foundation 447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6
git am /path/to/patches/*.patch
# ثم أوامر الاختبار وإعادة الإنتاج أعلاه
```

## 6. ما بقي والموانع الحقيقية

**عمل هندسي باقٍ، لا يُنسب كذبًا إلى نقص الصلاحية:**

1. Runtime hardening: signal handler ليس async-signal-safe، lifecycle/context قبل initialize، frame-pump shared_ptr cycle، JS/native lifetimes، ASan/UBSan/LSan.
2. سياسة permissions عند null وCORS لكل redirect hop، cookies/URL/DNS وWeb APIs المتبقية؛ لا sandbox أو isolation للنظام.
3. لغة عامة: modules/functions/tasks/state/ownership/native ABI versioning، direct codegen وUltraCC. الشريحة الحالية ليست بديلًا لها.
4. UBuild daemon/CAS/DAG بين الوحدات/hermetic actions وcache portability. صحة العمل المحلي سبقت التحسين.
5. Blink integration وHTML5/DOM/CSS/layout/JS actual compatibility، WPT وتطبيقات React/Vue/Svelte/Angular/Solid/Next/Nuxt فعلية، shaping/media/compositor وأدوات debug/hot reload حقيقية.
6. Release: SBOM transitive/artifact graph كامل، CVE audit، package signing/rollback، engine SDK verifier موحد، shared-app bundle relocation وsysroots/platform labs. المخزون الحالي14 مجموعة مباشرة وليس SBOM كاملًا؛ optimized full SDK ما زال superset.

**عوائق خارجية واضحة:**

- GitHub write authentication غير متوفرة في الجلسة؛ لا ندّعي أن حساب المالك يفتقر للصلاحية.
- Blink preflight يحتاج 8CPU/30GiB RAM/110GiB disk بحسب السكربت، مقابل2/~1.94/~20 هنا. لم تُهدر الموارد في محاولة engine build غير ممكنة.
- مصدر UltraCC المذكور تاريخيًا غير موجود في المستودعين المتاحين؛ لا يمكن إعادة إنتاج ادعاء الاستبدال منهما.
- ترخيص Ultra وتفاصيل نشر iOS قرارات مالك؛ لا يُعاد فرض WebView ولا يُختار ترخيص تلقائيًا.
- Wayland/Windows/macOS/Android/iOS وMSV تحتاج بيئات واختبارات فعلية؛ لا SUPPORTED من headers أو #ifdef فقط.

**الخطوة التالية المنطقية:** regressions وإصلاح lifecycle/permissions/CORS مع sanitizers، ثم daemon/DAG ومواصفة توسعة اللغة، بالتوازي مع تجهيز runner لمسار web engine المثبت. تبقى GN/Ninja/depot_tools/Clang اللازمة لـupstream معزولة مؤقتًا حتى بدائل حقيقية؛ لم يُعلَن استبدالها بناءً على مثال صغير.
