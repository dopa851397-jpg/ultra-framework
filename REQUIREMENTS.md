# مصفوفة تتبّع المتطلبات — Ultra Framework Backward/Forward Compatibility
## كل بند في البرومبت الأصلي ↔ أين تم تنفيذه بالضبط

الرمز `✅` = مُنفذ بمخرَج ملموس في هذا المستودع · `📄` = موثّق/مصمم (بانتظار قرار أو مختبر) · `⬜` = يتطلب تنفيذ Ultra الفعلي (قاعدة كود لم تُبنَ بعد)

---

## 1️⃣ Windows

| # | المتطلب (من البرومبت الأصلي) | أين | المخرج |
|---|---|---|---|
| 1.1 | دعم Windows 10 بإصداراته المختلفة، بما فيها القديمة الممكنة | `01-ucl-overview-and-platforms.md §2.1` + صفوف Matrix `W01,W02,W03,W06,W07,W09,W10,W11` | MSV 10 1809 x64 (PROPOSED)، دعم Server 2016/2019/2022، W10 حتى EOL 2025 موثق |
| 1.2 | دعم Windows 11 وإصداراته المستقبلية | نفس القسم، صفوف `W03,W04,W05` + `01` §2.6 | Win11 = موصى به؛ ميزات Win11 (Acrylic) gate عبر `Feature::kWin11Acrylic` في UCL |
| 1.3 | دعم x64 وARM64 | `01` §2.1؛ `ucl/src/os_discovery.cpp` (`IsWow64Process2` → ARM64)؛ `CMakeLists` `target_cpu` | x64 رسمي؛ ARM64 رسمي (Win11 أصيل، قرار مطابق لـ Chrome/Electron) |
| 1.4 | دراسة Win8.1/7 كأهداف Legacy منفصلة بشرط توافق المكونات | `docs/studies/windows-legacy-feasibility.md` + `ADR-002` | النتيجة: **مرفوض في القناة الرئيسية** (Chrome 109 آخر داعم، لا أمان upstream)؛ خيار عقد مؤسسة فقط بشروط (فرع مجمّد، EOL معلن) |

## 2️⃣ macOS

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 2.1 | دعم الإصدارات القديمة والحديثة ضمن الحدود المسموحة | `01` §2.2؛ Matrix `M01..M06` | MSV 13 Ventura (PROPOSED، مواءمة Chrome/Electron)؛ 12 Monterey = دراسة ADR-003 |
| 2.2 | Intel + Apple Silicon | `01` §2.2؛ Universal 2 في `ucl/` (`#elif __APPLE__`)؛ `CMAKE_OSX_ARCHITECTURES` موثق للتنفيذ | Universal 2 إلزامي؛ لا 32بت |
| 2.3 | توافق مع إصدارات Metal المختلفة | `docs/studies/macos-metal-compatibility.md` + `ucl/src/gpu_probe.cpp (ProbeMetal)` + `Feature::kMetal3/kMetal4` | جدول Metal 1/2/3/4 × عائلات Apple/Mac كامل؛ Gate: MSV يتطلب Metal 2؛ Metal 3/4 ميزات Apple7+ |
| 2.4 | دراسة إصدارات macOS دون واجهات رسوميات حديثة | نفس الدراسة §2؛ Matrix `M01,M05`؛ ADR-003 | Intel HD < Skylake وNVIDIA Kepler = WebGL منخفض أو Skia-CPU فقط؛ لا Metal 3 أصلًا |

## 3️⃣ Linux

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 3.1 | توزيعات قديمة وحديثة (Ubuntu/Debian/Fedora/Arch وغيرها) | `01` §2.3؛ Matrix `L01..L14`؛ `docs/studies/linux-glibc-kernel-audit.md` | stable = Ubuntu 20.04/Debian 11 (MSV)؛ Fedora/openSUSE/Arch/Rocky 9/Debian 13 = مدعومة بعد المختبر؛ ≤ MSV = مرفوض/legacy |
| 3.2 | X11 وWayland | `01` §2.3 (Ozone)؛ `dependency-audit.csv` (Wayland focal 1.17 / fractional scaling gated)؛ Matrix `L03,L07,L14` (Wayland) و`L06` (X11) و`L14` (zero-X11) | كلاهما مسار أساسي؛ fractional scaling خلف `Feature::kWaylandFractionalScaling`؛ `--ozone-platform=x11\|wayland` |
| 3.3 | تحديد الحد الأدنى glibc وKernel بعد تدقيق الاعتماديات | `linux-glibc-kernel-audit.md` §1-5؛ `dependency-audit.csv` (glibc, kernel)؛ `tools/audit-glibc-symbols.sh` (يعمل فعليًا، انظر بوابة CI) | **2.31 / 4.19** (PROPOSED → يُصبح SUPPORTED بعد مختبر)؛ 2.28 اختياري legacy-glibc228 (ADR-005)؛ 2.17 مرفوض |
| 3.4 | خيارات بناء لتوزيعات ذات مكتبات نظام أقدم | نفس الدراسة §5؛ `CMakeLists.txt` (deployment targets)؛ `.github/workflows/github-actions-ucl.yml` (sysroot 20.04) | sysroot 20.04؛ static libc++؛ لا روابط على libstdc++ داخلية (version script)؛ rpm على Rocky 8 للـ legacy |
| 3.5 | عدم ربط التطبيق بتوزيعة واحدة | `01` §2.3 «قاعدة غير مربوطة بتوزيعة»؛ بوابة objdump في CI؛ tarball/AppImage/Flatpak | فحص رموز يرفض أي `GLIBC_2.32+` في بناء stable؛ لا اعتماد على حزم توزيعة بعينها |

## 4️⃣ Android

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 4.1 | أوسع نطاق عملي للإصدارات القديمة والحديثة | `01` §2.4؛ Matrix `A01..A09` | MSV **API 29** (مواءمة Chrome 139+)؛ legacy API 26–28 بشروط (ADR-004)؛ API 33/34/35 حديثة |
| 4.2 | ARM64 وx86_64 عند الحاجة | `01` §2.4؛ CMake `ANDROID_ABI` موثق | arm64-v8a رسمي؛ x86_64 للمحاكي/ChromeOS؛ armeabi-v7a مرفوض (ADR-004 سياق) |
| 4.3 | مراعاة اختلاف NDK وواجهات النظام وVulkan وOpenGL ES | `docs/studies/android-compatibility-layer.md`؛ `ucl/src/gpu_probe.cpp` (dlopen libvulkan/libGLESv2)؛ `dependency-audit.csv` (NDK, MediaCodec, AHardwareBuffer) | static libc++؛ dlopen للـ ICD؛ كشف ES3/Vulkan وقت التشغيل؛ NEVER assume |
| 4.4 | استخدام Android API Compatibility Layer عند الحاجة | `docs/studies/android-compatibility-layer.md` §3-5 (هيكل `android/ucl_android.cpp` …) | مصمم مع البنية والتكامل مع UCL؛ التنفيذ الكامل يتطلب كود Ultra (⬜ بعد T1) |
| 4.5 | عدم افتراض توفر Vulkan على جميع الأجهزة | ADR-004 دراسة؛ Matrix `A02` (API 29 بلا Vulkan) و`A08` (driver مكسور → demote لـ ANGLE-GLES)؛ UCL `SelectBackend` Android branch | قرار Runtime عبر `DawnRequiredVulkanFeaturesPresent`؛ فشل صحي ⇒ ANGLE-GLES تلقائيًا |

## 5️⃣ iOS / iPadOS

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 5.1 | أقدم إصدارات يمكن تشغيل المحرك عليها عمليًا | `01` §2.5؛ Matrix `I01,I03,I06` (15.8 below-MSV) | MSV **iOS 16** (PROPOSED، مشروط بحدود SDK) |
| 5.2 | ARM64 القديمة والحديثة ضمن حدود Apple | `01` §2.5؛ ADR-006 | arm64 فقط؛ A7+ تشغيليًا لكن MSV 16 يغطي A9+؛ Universal iPhone/iPad |
| 5.3 | مراعاة اختلاف Metal وUIKit وقيود النظام | ADR-006 (WKWebView)؛ `macos-metal-compatibility.md` §3 (Apple families)؛ `gpu_probe.cpp` Apple path | لا Blink على iOS (سياسة Apple)؛ WebKit بـ JS feature-detect؛ Metal gated بـ `supportsFamily` |
| 5.4 | عدم استخدام واجهات أحدث من الحد الأدنى دون بديل | ADR-006 §«القرار 4» (@available/#if + بديل إلزامي)؛ `ucl/` backends Apple معزولة | كل API أحدث من MSV = gate إلزامي + fallback (قاعدة مدمجة في UCL contract) |

## 6️⃣ نظام التوافق متعدد الإصدارات — UCL

| # | المسؤولية (حرفيًا من البرومبت) | أين | المخرج |
|---|---|---|---|
| 6.1 | اكتشاف إصدار نظام التشغيل وإمكانياته الفعلية | `ucl/src/os_discovery.cpp` (RtlGetVersion / uname / kern.osproductversion / SDK_INT) + `ApplyOsDependentFeatures` | يعمل فعليًا ومختبَر (`os=linux` في التشغيل الحي) |
| 6.2 | اكتشاف قدرات GPU وواجهات الرسوميات | `ucl/src/gpu_probe.cpp` (D3D12/D3D11/Vulkan dlopen + D3D feature levels + Vulkan deep probe لـ 9 ميزات Dawn؛ Metal؛ GL/GLES) | يعمل فعليًا — كشف lavapipe في sandbox فعلًا وانتقى dawn-vulkan |
| 6.3 | اختيار Backend المناسب تلقائيًا | `ucl/src/backend_selector.cpp` (`SelectBackend` لكل عائلة OS) | مُختبَر بـ 20+ سيناريو synthetic (Windows D3D12 FL11/11.1±RBT2، Android بلا Vulkan، Probe failure→SafeMode، Hint override) |
| 6.4 | توفير بدائل للواجهات غير المدعومة | `02-ucl-design-and-test-matrix.md §5` (Fallback Catalogue)؛ UCL Fallback Ladder؛ WARP/lavapipe/llvmpipe؛ Skia-CPU→SafeMode | مُوثَّق ومنفَّذ في Selector (Windows dead-GPU→SkiaCPU مثبت في الاختبار) |
| 6.5 | عزل الميزات الحديثة عن الأنظمة القديمة | `01 §1 مبدأ 3`؛ `CMakeLists` (UCL_ENABLE_WEBGPU/WASM_THREADS)؛ `02 §4.4` (FeatureRegistry، لا مسار إقلاع حرج)؛ `Feature` enum مع فصل compile-time/runtime | Compile gates + runtime gates + قاعدة lint (ADR-007) |
| 6.6 | Feature Detection بدل الاعتماد على أرقام الإصدارات | `ucl/src/features.cpp`؛ `01 §0` مبدأ 1؛ ADR-007 §1 (حظر lint على sniffing) | منفَّذ في الكود — لا رقم إصدار يُقرأ لقرار ميزة في أي مكان خارج UCL |
| 6.7 | السماح بتعطيل الميزات غير المتوافقة دون تعطيل التطبيق بالكامل | `ucl/src/api.cpp` (`SetOverride/ClearOverrides`, `UCL_DISABLE` env)؛ SafeMode؛ SkiaCPU؛ اختبار #8 يجتاز | منفَّذ ومختبَر (wasm-baseline تعطيل/استعادة ✅) |
| 6.8 | توفير تقارير واضحة عن الميزات المدعومة وغير المدعومة | `ucl/src/report.cpp`؛ `ucl-report-live.json` (تشغيل فعلي على جهاز حقيقي)؛ `tools/generate_compat_report.py` + `compatibility-report.json` | تقرير JSON حي مولَّد على جهاز التطوير؛ تقرير مؤسسي من المصفوفة (49 صف) |

## 7️⃣ استراتيجية الاعتماديات

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 7.1 | تدقيق Blink/V8/Skia/ANGLE/Dawn وكل الاعتماديات لتحديد أقدم نظام تدعمه كل مكتبة | `dependency-audit.csv` (30 مدخل)؛ `02 §6.2`؛ `02 §6.4` (برنامج تدقيق sysroots) | جدول كامل مع الأدلة والروابط (2026 reality) |
| 7.2 | الحد الأدنى لمتطلبات المترجم وواجهات النظام | `dependency-audit.csv` عمود min_compiler؛ Skia C++20/GCC 11؛ Chromium C++20؛ NDK r27؛ Xcode | موثق ومثبت كأعمدة في CSV |
| 7.3 | المكتبات التي تمنع دعم الأنظمة القديمة | `02 §6.2` (Dawn هو الأعلى؛ Skia C++20؛ Wayland 1.17 focal)؛ `01 §0` | Dawn لن يرفع MSV — بدلًا: probe + fallback (مبدأ موثق في `02 §7.4`) |
| 7.4 | إمكانية استخدام إصدارات أو فروع متوافقة أقدم | `dependency-audit.csv` (legacy_option)؛ ADR-001/002/003/004/005 | قرارات لكل مكون: تجميد فرع / راية LEGACY / استبدال / رفض |
| 7.5 | إمكانية بناء بعض المكونات بإعدادات Legacy مستقلة | ADR-005 (flavor legacy-glibc228)؛ `CMakeLists` (UCL_ENABLE_*)؛ `01 §3` (شجرة فروع release/legacy-*) | بنى مستقلة + CI منفصلة؛ لا تتداخل مع القنوات الرئيسية |
| 7.6 | لا رفع للحد الأدنى بسبب اعتماد واحد دون دراسة البدائل | `01 §0` + `02 §7.3` (خوارزمية البدائل: فرع مجمّد → خفض ميزات → برمجي → Ultra Lite → وأخيرًا MSV)؛ ADR-001؛ ADR-008 | سياسة مرقمة ملزمة وادمجها في بوابة release |

## 8️⃣ الاختبارات — Compatibility Test Matrix

| # | المتطلب | أين | المخرج |
|---|---|---|---|
| 8.1 | Matrix تشمل أقدم إصدار مستهدف لكل منصة | `compatibility-test-matrix.csv` صفوف MSV: `W01,M01,L01,L04,A01,A02,I01,I04,I07` | كل منصة فيها صف MSV صريح مع فئات الاختبار |
| 8.2 | إصدارات وسيطة | `W02,W03,M02,L02,L05,L09,A03,A04,I02` | تغطي وسيطة لكل منصة |
| 8.3 | أحدث إصدار مستقر | `W04,W05,W11,M04,L13,A05,I03,I05` | نعم |
| 8.4 | معماريات المعالجات المختلفة | x64/ARM64/x86_64/A12-AppleSubfamily + فوق ذلك صفوف ARM64 servers (`L11`) | مغطاة |
| 8.5 | أجهزة GPU القديمة والحديثة | قديم: `W06 (GMA 4500), L04 (llvmpipe), A02 (PowerVR), A08 (Mali-G51), I07 (Apple5)`؛ حديث: `W04 (RX 6600), A05, M04, I03` | مغطاة |
| 8.6 | X11 وWayland | `L03,L07 (Wayland)`, `L06 (X11)`, `L14 (Wayland zero-X11)` | مغطاة |
| 8.7 | OpenGL وVulkan وDirect3D وMetal | GL `L02,L05,L09,L12`؛ Vulkan `L01,L03,L08,A03-A05,W04`؛ D3D `W01-W03,W05,W07,W10,W11`؛ Metal `M01-M05,I01-I05,I07` | مغطاة |
| 8.8 | تشغيل التطبيقات | فئات `boot,lifecycle` في كل صف | موجودة |
| 8.9 | HTML/CSS وJavaScript | فئات `html_css,js` | موجودة |
| 8.10 | الرسوميات | `webgl/webgpu + pixel-diff policy في 02 §8.3(4)` | موجودة + سياسية |
| 8.11 | الإدخال | `input` (لمس/قلم/ماوس/لوحة مفاتيح/IME) في الصفوف الحديثة + iPad trackpad/pencil `I04,I05` | موجودة |
| 8.12 | الصوت | `audio` (Pulse/PipeWire/AAudio/AudioWorklet) | موجودة |
| 8.13 | الشبكات | `net` (TLS + جذور قديمة على أنظمة قديمة — موثق في 02 §8.3(7)) | موجودة |
| 8.14 | التخزين | `storage` (Scoped storage / sandbox / Flatpak portals) | موجودة |
| 8.15 | دورة حياة التطبيق وإدارة الذاكرة | `lifecycle,memory` في كل الصفوف + صف soak `S01` (72 ساعة 4GB) | موجودة |
| 8.16 | بيئة اختبار غير متوفرة ⇒ NOT TESTED | `compatibility-report.json` يطبع كل صف غير مجتاز كـ NOT TESTED؛ `tools/generate_compat_report.py` يرفض SUPPORTED ما لم تُخصَّن الصفوف؛ سياسة في `02 §8.4` | الحالة اليومية: 49/49 غير مجتاز ⇒ لا يُعلن أي دعم — **صراحة لا ندّعي شيئًا غير مختبر** |

## 9️⃣ سياسة تحديد الحد الأدنى + التقرير لكل منصة

| # | الحقل المطلوب في التقرير (حرفيًا) | أين — لكل منصة من الخمسة |
|---|---|---|
| 9.1 | Minimum Supported Version | `03-version-report-roadmap.md §9.1..§9.5` + `01 §2.6` + `compatibility-report.json` |
| 9.2 | Recommended Version | نفس الجداول (Win11 22H2 / macOS آخر 3 / Ubuntu 24.04 / API 34+ / iOS 17+) |
| 9.3 | Latest Tested Version | نفس الجداول = **NOT TESTED** اليوم — صريحة في التقرير المولّد |
| 9.4 | Legacy Compatibility Status | `§9.1 Windows (Win7/8.1 = مرفوض/عقد مؤسسة)`، `§9.2 macOS (12 = ADR-003)`، `§9.3 Linux (glibc228 اختياري)`، `§9.4 Android (26–28 فرع مجمّد SECURITY-LIMITED)`، `§9.5 iOS (لا يوجد)` |
| 9.5 | Unsupported Versions | موثقة صراحة لكل منصة في القسم نفسه |
| 9.6 | الميزات التي تتطلب إصدارًا أحدث | `§9.1..§9.5` آخر صف في كل جدول (WebGPU→D3D12 FL11/Vulkan 1.1/Metal3؛ Acrylic→22H2+؛ Wayland fractional→focal غير مدعوم؛ MetalFX→Apple7؛ ProMotion؛ Stage Manager؛ Scoped Storage 29/30؛ …) |
| 9.7 | لا تخترع أرقامًا قبل الفحص — وكل PROPOSED يتحول SUPPORTED فقط ببناء + مختبر | `01 §0` مبدأ 5؛ `02 §7.2` (PROPOSED→VERIFIED-BY-BUILD→SUPPORTED)؛ `tools/audit-glibc-symbols.sh` + CI gate؛ سياسة الإعلان في `03 §10` |

---

## آخر فحوصات الاكتمال (حقائق جهازية)

- `ucl/` — يبني بـ `g++ -std=c++20` (Fedora/Debian)، **كل 20+ اختبار يجتاز**، و`/tmp/ucl_tests` يعرض probe حي: `[live probe] os=linux … chosen_backend=dawn-vulkan` (lavapipe في المختبر).
- `compatibility-report.json` — **49 صفًا، 8 منها MSV، 0 مجتازة** ⇒ التقرير يمنع قانونيًا/تسويقيًا أي إعلان «مدعوم» اليوم.
- `tools/audit-glibc-symbols.sh` على ناتج هذا الجهاز **يفشل البوابة عمدًا** (يتطلب `GLIBC_2.38`) — دليل حي أن البوابة تمسك التسرب، ولهذا نبني على sysroot 20.04 (`.github/workflows/github-actions-ucl.yml`).
- المصادر الموثقة (Chrome SRE requirements، Dawn support.md، ANGLE README، Skia issues، Android CDD/Develop، Apple Metal Feature Tables، Electron/Qt) بروابطها في `03 §14`.

## ما يبقى ⬜ (يحتاج قاعدة كود Ultra، ولن ينفذه أحد عنّا)

1. دمج UCL فعليًا في شجرة Ultra (الخطوة T1/T2 في خارطة الطريق).
2. T0: تشغيل `6.4` (بناء على sysroots فعلية + قياس رموز كل ناتج) لتحويل PROPOSED→VERIFIED.
3. تشغيل المختبر الفعلي (أجهزة Win10 1809، macOS 13 Intel، Rocky 8، API 29 بلا Vulkan، iPhone على iOS 16) لتحويل NOT TESTED→PASS/FAIL.
4. ADR-002..005 وADR-008 قرارات قيادة المنتج (Win7/legacy branches) — الهندسة جاهزة والقرار تجاري.
5. iOS: بناء `.mm` مقابل UCL (NSProcessInfo/WKWebView capability JS) — موثق في ADR-006.

---

## ملحق 2026-11-27 (الجولة الحالية) — ما أُنجز فعليًا من «ما يبقى»

| البند السابق | الحالة الآن | الدليل |
|---|---|---|
| دمج UCL فعليًا في شجرة Ultra (T1/T2) | ✅ **مُنجز لهذه البيئة** | `docs/integration/native-core-ucl-integration.md` — UCL تعمل داخل `Application::Initialize()` في `core/src/application.cpp`؛ `core_tests` اجتازت؛ `hello-ultra` يشغّل كل المسار ويطبع `backend=dawn-vulkan` |
| T0: الفحص الفعلي (T0 = build على sysroots) | ⚠️ **جزئي ومُنجز لهذه البيئة فقط** | `docs/architecture/t0-audit-my-web-renderer.md` — بناء ICU 78.2 كاملة (457 ملفًا) وQuickJS وNative Core وGFX **فعليًا بـ UBuild** على هذه الآلة؛ sysroots 20.04 / Windows / macOS / Android **لا تزال خارج هذه البيئة** (بوابة `msv-symbol-gate-ubuntu2004` في CI جاهزة للتفعيل) |
| المختبر الفعلي (أجهزة قديمة) | ⬜ لم يتغير — يحتاج بنية تحتية غير موجودة هنا | `docs/blockers/blockers-2026-11-27.md` B5؛ CI فيها job `needs` بصيغة **مشروطة بالمتغير المنطقي** `ULTRA_LAB_ENABLED` حتى لا تعطي خضرة كاذبة |
| ADR-002..005/008 | ⬜ لم يتغير (قرار قيادي تجاري) | — |
| V8/Blink «مدمجين» | ⚠️ **قيد التحقق (V8 فقط)** — لا يُدَّعى | B1 محدّثة: V8 16.0.0 يُبنى على مضيف التطوير 2026-11-28 (ninja قيد الاكتمال) وسيرتبط خلف `ultra::js::Engine` (`v8_ultra/`)؛ **لا Blink ولا React/DOM**؛ التفاصيل وحالة js_tests من `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` |

### ما تُثبته هذه الجولة حرفيًا
1. **يوجد الآن Ultra Framework حيّ**: `Ultra Native Core 0.1.0` — Application + MemoryLedger + EventLoop + ThreadPool + ResourceManager + Logging، تُبنى عبر **UBuild** (لا GN/Ninja/CMake)، وتُجتاز اختباراتها، وأول تطبيق (`hello-ultra`) يُخرج إطارًا حقيقيًا وربطًا حيًا بـ UCL وICU بياناته الحقيقية وJS حقيقيًا — **بنتيجة PASS موثقة**.
2. **شرط «UCL مدمجة» محقق لهذه البيئة** (اختبار داخل الـ core + تشغيل إنتاجي)، لكن **لا يزال غير محقق لـ Windows/macOS/Android/أي شيء آخر**؛ المصفوفة تبقى NOT TESTED هناك.
3. البلوكات المعمارية (V8/Skia/Dawn/ANGLE) موثقة سببيًا في `docs/blockers/blockers-2026-11-27.md`، وكل واحد له مسار رفع مكتوب.

---

## 🔟 الجولة التالية (Mission 2026-11-27 — Phases 1–10)

| # | المتطلب/الطور | الحالة | المخرج |
|---|---|---|---|
| 1 | Ultra JS Engine Interface (engine-agnostic) | ✅ | `js/`؛ js_tests 10/10 PASS على **QuickJS وV8** (UBuild 9/9 PASS؛ 2026-11-28 نهاية اليوم — V8 مبني ومربوط ومُختبر) |
| 2 | UPAL REAL (X11 على libX11) | ✅ | `upal/`؛ upal_tests 20/20 PASS تحت Xvfb + re-exec ذاتي؛ `ultra_window` يعمل على الشاشة |
| 3 | GFX architecture على Vulkan حقيقي (lavapipe) | ✅ | `gfxvulkan/`؛ gfxvulkan_tests 14/14 PASS؛ swapchain X11 (صورة مؤرشفة) |
| 4 | Web engine integration (Blink/V8) | ⬜ **BLOCKED** (Blink) / ✅ **V8 مبني+مربوط+مختبَر** | B1 محدّثة 2026-11-28 (نهاية اليوم): V8 16.0.0 بُني و`v8_js_tests` PASS؛ `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`؛ لا WebView أبدًا |
| 5 | Web Runtime APIs | ✅ | `webrt/`؛ webrt_tests 34/34 PASS (atob/btoa، TextEncoder/Decoder، URL، timers) |
| 6 | App Runtime windowed | ✅ | `ultra_app_demo` + `IAppWindow`؛ 45 إطارًا؛ تدقيق ذاكرة صفر تسريب |
| 7 | Build Pipeline (build→test→pack) | ✅ | `uboot sbom` (CycloneDX 1.6) + `uboot pack` (tarball يشتغل) + CI محدّثة |
| 8 | web-smoke-test | ⬜ **BLOCKED** | `docs/testing/web-smoke-test-status.md` — محظور على Phase 4؛ الدليل البديل مُوثّق |
| 9 | testing & measurement | ✅ | `ultra_bench` + `docs/performance/MEASUREMENTS.md` (أرقام من هذا الجهاز + إعادة إنتاج) |
| 10 | UBuild upgrade | ✅ | `sbom` + `pack` subcommands؛ CI build/test/sbom/pack |
| S1 | Node/Bun independence للمنتج النهائي | ✅ | UBuild + Python stdlib فقط؛ لا Node/Bun في أي مسار منتج |
| S2 | SBOM + Licenses + THIRD-PARTY NOTICES | ✅ | `sbom.cdx.json` + `THIRD-PARTY-NOTICES.md`؛ Ultra = NOASSERTION (بوعي) |
| S3 | حالات منصات صادقة (PLATFORM-STATUS) | ✅ | `docs/platforms/PLATFORM-STATUS.md` — Linux x86_64 فقط BUILDS/RUNS/TESTED؛ الباقي NOT TESTED/NOT IMPLEMENTED |
| S4 | مراجعة أمنية | ✅ | `docs/security/SECURITY-REVIEW-2026-11-27.md` — حدود الذاكرة/الزمن/الفرق/الإلغاء مُوثقة |
| S5 | B1–B8 إعادة تدقيق | ✅ | `docs/blockers/blockers-2026-11-27.md` — B3/B7 محدّثتان، B8 مُغلقت، B9/B10 جديدتان |

**تحذير صادق**: `✅` هنا تعني «يعمل ومُختبَر في هذه البيئة (Linux x86_64 + lavapipe + Xvfb)» —
لا تعني SUPPORTED لأي منصة أخرى. المنصات الأخرى تبقى NOT TESTED حتى مختبر فيزيائي.
