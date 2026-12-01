# Ultra — لغة هجينة وNative Runtime وأدوات بناء

## الحالة الحالية: تدقيق 2026-12-01

Ultra ليست متصفحًا أو Electron/CEF/WebView wrapper. الرؤية **Ultra HTML** مع توافق الويب تدريجيًا ومسار Native حقيقي. لا يعني وجود مصدر Chromium وجود محرك ويب يعمل.

- [الحالة الهندسية المثبتة](docs/ULTRA-ENGINEERING-STATUS.md): المصدر والاختبارات والعيوب وحدود الدعم.
- [خطة التنفيذ بمعايير القبول](docs/ROADMAP.md) · [المعمارية](docs/architecture/ULTRA-SYSTEM.md) · [القرارات الحديثة](docs/architecture/decisions/).
- خط الأساس: `447fab7e`؛ العمل المحلي على `engineering/2026-12-01-foundation`. أُصلحت صحة UBuild وبوابات الاختبار/ELF وحدود redirect وSDK/registry.
- أُضيف [مترجم `native-static-v0`](docs/language/NATIVE-STATIC-V0.md): parsing → types → IR → folding → scene → C++/UBuild → ELF فعلي. **ليس HTML5 أو UltraCC**.
- التحقق المحلي: **31 اختبار بناء + 22 اختبار مترجم + 18 اختبار SDK/registry ناجحة**؛ runtime **7 PASS + 1 PARTIAL** (Wayland غير متاحة)؛ تدفق SDK حقيقي **32 PASS / 0 FAIL**؛ hello_ultra/ICU/QuickJS أُعيد تشغيله بنجاح. **لا Blink/DOM/CSS engine ولا framework compatibility مثبتة**.
- GN/Ninja/Clang/depot_tools تبقى مؤقتًا لبناء upstream عند الحاجة؛ ليست مسار بناء تطبيق Ultra النهائي. لا ادعاء أن UltraCC استبدلها.
- ترخيص Ultra لم يختره المالك بعد؛ لا نشر release عامًا أو اختيار ترخيص تلقائيًا.

### تجربة الشريحة الأصلية الآن (Linux / GCC bootstrap)

```sh
./ultra compile apps/native-static/hello.ultra.html --profile native-static-v0 \
  --name hello_native --out build/native-hello --package build/hello-native.tar.gz
./build/native-hello/hello_native --frame build/native-hello/frame.ppm --text
```

التطبيق الناتج لا يحتاج Python/Node/Bun أو SDK وقت التشغيل، لكنه يحتاج مكتبات النظام ذات ABI المتوافق. الشريحة نصوص وثوابت فقط بخط ASCII محدود؛ ميزات الويب غير المدعومة تُرفض صراحة. [إعادة الإنتاج](docs/build/REPRODUCING.md) · [الاختبارات](docs/testing/README.md) · [القياسات وحدودها](docs/benchmarks/README.md).

> الأقسام التالية سجل تاريخي (2026-11-27 إلى 29). عبارات «الآن» والأرقام فيها لا تُعد دليلًا على النسخة الحالية؛ المرجع الحالي هو التقرير المرتبط أعلاه. بعض التقارير القديمة تتعارض مع الشفرة/CI؛ صُرّح بذلك في التدقيق.

# الأرشيف — حزمة التوافق الرجعي والأمامي

التصميم الكامل + التنفيذ المرجعي لنظام **Ultra Compatibility Layer (UCL)** ودعم الإصدارات القديمة والحديثة على Windows / macOS / Linux / Android / iOS.

## ابدأ من هنا

| وثيقة البداية | المحتوى |
|---|---|
| `REQUIREMENTS.md` | **مصفوفة تتبّع**: كل بند من البرومبت الأصلي ↔ أين نُفّذ (اقرأها أولًا للتحقق من الاكتمال) |
| `docs/REPORT-2026-11-27-الجولة-التالية.md` | **تقرير الجولة الأخيرة** — جدول الأطوار العشرة بحالات صريحة + القياسات + ما لم يُنجز ولماذا |
| `01-ucl-overview-and-platforms.md` | المبادئ، تحليل كل منصة، الحد الأدنى المقترح (MSV/Recommended/Unsupported/Legacy) |
| `02-ucl-design-and-test-matrix.md` | معمارية UCL (الوحدات السبع، الواجهات، شجرة القرار، Fallback Ladder)، تدقيق الاعتماديات، سياسة MSV، CI |
| `03-version-report-roadmap.md` | تقرير الحد الأدنى لكل منصة بحقوله الستة + خارطة طريق T0→T5 + ADRs + المصادر |
| `docs/platforms/PLATFORM-STATUS.md` | حالة كل منصة بصراحة (ما بُني/شُغّل/اختُبر — ولا SUPPORTED بلا مختبر) |
| `docs/integration/upal-gfxvulkan.md` | المعمارية المنجزة: نافذة X11 + Vulkan swapchain/offscreen + Application windowed |
| `docs/integration/web-runtime-apis.md` | Web Runtime APIs المنفذة ونطاقاتها المعلنة |
| `docs/architecture/web-engine-integration.md` | لماذا لا يوجد web engine — وما المطلوب لفكّ الحظر |
| `docs/testing/web-smoke-test-status.md` | Phase 8: BLOCKED؛ البديل المُثبت بدلًا منه |
| `docs/performance/MEASUREMENTS.md` | أرقام فعلية من هذا الجهاز + أوامر إعادة الإنتاج |
| `docs/security/SECURITY-REVIEW-2026-11-27.md` | مراجعة أمنية: المُخفَّف والفجوات المعلنة |
| `docs/blockers/blockers-2026-11-27.md` | B1–B10 محدثة (B3/B7/B8) وجديدتان (Wayland/الشبكة) |
| `sbom.cdx.json` + `THIRD-PARTY-NOTICES.md` | SBOM (CycloneDX 1.6) + تراخيص الطرف الثالث |

## التنفيذ المرجعي العامل — `ucl/`

مكتبة C++20 حقيقية تبني وتجتاز اختباراتها في هذه البيئة **الآن**:

```bash
# بدون CMake — أضِل الطريقة المعتمدة (وتعمل هنا الآن):
g++ -std=c++20 -I ucl/include -Iucl/src ucl/src/*.cpp ucl/tests/ucl_tests.cpp -ldl -o /tmp/ucl_tests && /tmp/ucl_tests
# أو بـ UBuild للشجرة كاملة (ucl + Native Core + gfx + js + upal + vulkan + webrt + اختباراتها):
python3 tools/uboot/uboot.py verify-env
python3 tools/uboot/uboot.py build
python3 tools/uboot/uboot.py test    # 7/7 suites PASS (core/gfx/js/ucl/upal/gfxvulkan/webrt)
```

**نتيجة فعلية على جهاز التطوير (headless Linux + lavapipe):**
`7/7 test suites PASS` — `[live probe] os=linux gpu_renderer="llvmpipe (LLVM 19.1.7, 256 bits)" chosen_backend=dawn-vulkan`

المكونات: `types.hpp` (أنواع + ~34 ميزة كـ bitmask)، `os_discovery.cpp` (RtlGetVersion/uname/SDK_INT)، `gpu_probe.cpp` (D3D12/D3D11 feature levels، فحص Vulkan العميق لميزات Dawn التسع، Metal، GL/GLES، dlopen-only)، `features.cpp`، `backend_selector.cpp` (دالة نقية مُختبرة لـ 7 عائلات OS)، `report.cpp` (JSON بلا اعتماديات)، `api.cpp` (ProbeOnce caching + `UCL_DISABLE` env overrides).

## الأدوات والحُرّاس

| الأداة | الوظيفة | الحالة |
|---|---|---|
| `tools/audit-glibc-symbols.sh` | بوابة MSV لـ Linux: ترفض أي `GLIBC_*` أعلى من السقف (2.31) | ✅ تعمل — **أسقطت عمدًا** بناء هذا الجهاز (يتطلب 2.38) ⇒ نبني على sysroot 20.04 |
| `tools/check-symbol-footprint.sh` | بوابة macOS/iOS/Windows (minos / _WIN32_WINNT) | ✅ syntax نظيف |
| `tools/generate_compat_report.py` | يولّد `compatibility-report.json` من المصفوفة ويمنع إعلان SUPPORTED ما لم تخضرّ الصفوف | ✅ يعمل (49 صفًا، 8 MSV، 0 مجتازة اليوم ⇒ لا إعلان دعم) |
| `.github/workflows/github-actions-ucl.yml` | CI: بناء + 7 test suites + xvfb/lavapipe + بوابة الرموز + تقرير التوافق + مختبر ليلي | جاهز للتفعيل (يجمع كل جديد تلقائيًا) |

## التوثيق المعمّق

| الملف | المحتوى |
|---|---|
| `docs/studies/windows-legacy-feasibility.md` | Win7/8.1: الحقائق (Chrome 109 EOL Jan 2023)، الكلفة، التوصية (لا دعم؛ عقد مؤسسة فقط) |
| `docs/studies/macos-metal-compatibility.md` | Metal 1/2/3/4 × Apple/Mac GPU families × إصدارات macOS (Intel/NVIDIA Kepler انتهي) |
| `docs/studies/linux-glibc-kernel-audit.md` | منهج قياس الرموز + جداول التوزيعات/glibc/GLIBCXX/kernel + سياسات sysroot/static-link |
| `docs/studies/android-compatibility-layer.md` | طبقة توافق Android: NDK r27، API 26 capabilities، Vulkan بصفر افتراضات، MediaCodec probing |
| `dependency-audit.csv` | تدقيق 30 اعتمادًا (Blink…libwayland): أقدم OS، المترجم، عامل المنع، خيار Legacy، القرار |
| `docs/adr/ADR-001..008` | سجلات القرارات: خط أساس upstream، فروع Legacy (Win/Android/macOS/Linux-glibc)، WKWebView لـ iOS، اعتماد UCL، عملية تغيير MSV |

## مصفوفة الاختبار

`compatibility-test-matrix.csv` — **49 صفًا**: كل منصة × (MSV + وسيطة + أحدث) × (x64/ARM64/x86_64/Apple-family) × (GPU قديمة Xbox-class/llvmpipe/WARP/GMA حتى Snapdragon X/RTX/M4) × (D3D11/12، Vulkan، Metal، GL/GLES، WARP/lavapipe) + صفوف سلبية (below-MSV ⇒ رفض مهذب) + صف S01 (soak 72h/4GB). كلها `NOT TESTED` — أي منصة لم تخضرّ لا تُعلن مدعومة.

## ما أُضيف في الجولة الثانية (2026-11-27 — الجولة التالية)

| العنصر | الموضع | الدليل |
|---|---|---|
| **Phase 1 — Ultra JS Engine Interface** (engine-agnostic) | `js/` | js_tests **10/10 مجموعات PASS**: eval/objects/promises/modules (رفض traversal)/حد ذاكرة 1MB/إيقاف زمني `while(true){}`/عزل/GC/thread affinity/bindings |
| **Phase 2 — UPAL REAL (X11 عبر libX11)** | `upal/` | upal_tests **20/20 PASS** تحت Xvfb: نافذة حقيقية، blit، readback، WM_DELETE/resize/keyboard عبر XSendEvent |
| **Phase 3 — GFX على Vulkan حقيقي (lavapipe)** | `gfxvulkan/` | gfxvulkan_tests **14/14 PASS** + `vulkan_demo`: 90 إطارًا swapchain على X11 + لقطة `docs/assets/vk-triangle-xvfb.png` |
| **Phase 5 — Web Runtime APIs** | `webrt/` | webrt_tests **34/34 PASS**: atob/btoa، TextEncoder/Decoder (UTF-8 حقيقي)، URL (absolute-only)، setTimeout/Interval عبر Ultra EventLoop |
| **Phase 6 — Application windowed runtime** | `core/` + `upal/` adapter | `ultra_app_demo`: 45 إطارًا ثم إغلاق نظيف + تدقيق ذاكرة صفر تسريب |
| **Phase 7/10 — Build Pipeline و UBuild** | `tools/uboot/uboot.py` | `uboot sbom` (CycloneDX 1.6، 26 مكوّنًا) + `uboot pack` (tarball يعمل: hello_ultra exit=0) |
| **Phase 9 — قياسات حقيقية** | `apps/ultra-bench` | `docs/performance/MEASUREMENTS.md` — كل رقم من هذا الجهاز، معاد إنتاجه بالكامل |
| **CI محدّثة** | `.github/workflows/github-actions-ucl.yml` | تبني كل الجديد + Xvfb + lavapipe + SBOM + pack artifacts |
| **SBOM + Notices** | `sbom.cdx.json`, `THIRD-PARTY-NOTICES.md` | QuickJS MIT، ICU UNICODE V3، lavapipe MIT — Ultra نفسه NOASSERTION بوعي |

## ما أُضيف في الجولة الأولى (2026-11-27) — من الحزمة إلى الإطار الحقيقي

| العنصر | الموضع | الدليل |
|---|---|---|
| **UBuild** — نظام بناء مستقل (لا GN/Ninja/CMake) | `tools/uboot/uboot.py` | `verify-env` ✅؛ بناء 9 وحدات (ucl, ultra_core, gfx_ultra, quickjs, js_ultra, icu_ultra, hello_ultra + tests)؛ تتبع تبعيات عبر content-hash (يحترم إعادة البناء) |
| **Ultra Native Core** (Application/EventLoop/ThreadPool/MemoryLedger/ResourceManager/Logging) | `core/` | `core_tests` اجتازت علي المنصة الآن (UCL probe داخل دورة حياة التطبيق) |
| **ICU 78.2 كاملة** (457 ملفًا من `my-web-renderer/icu` حرفيًا) | `modules/icu_ultra/ultra.ub.json` | تُبنى بـ UBuild بلا أي ملف بناء upstream؛ تُحمَّل بيانات `icudtl.dat` الحقيقية البالغة 10.8 MB عبر ResourceManager ثم `udata_setCommonData` |
| **QuickJS 2024-01-13** (بديل JS مؤقت موقّت، JS heap محاسب على MemoryLedger) | `third_party/quickjs`, `js/` | `js_tests` ✅؛ الاستثناءات تعبر قناة خطأ نظيفة؛ تسريباتصفر بعد إصلاح دلالات `realloc(p,0)` |
| **UltraGFX** (إطار PPM حقيقي: blending + 5×7 font + shadows) | `gfx/` | `gfx_tests` ✅؛ الإطار `out/ultra-frame.ppm` 640×360 |
| **hello-ultra** — أول تطبيق Ultra حقيقي | `apps/hello-ultra/` | `RESULT: PASS` — UCL→backend=dawn-vulkan، ICU ar(1234.5)='١٬٢٣٤٫٥'، JS marker=ULTRA_JS_OK، إطار+تقرير+UCL report، **صفر تسريبات** (1510/1510) |
| **تدقيق T0** (`my-web-renderer`) | `docs/architecture/t0-audit-my-web-renderer.md` | HEAD `28d1a80…`، 71,762 ملف، جدول قرار محفوظ |
| **تكامل T1** (UCL داخل Ultra) | `docs/integration/native-core-ucl-integration.md` | اختبارا core_tests + hello-ultra |
| **بلوكات موثقة** | `docs/blockers/blockers-2026-11-27.md` | V8/Blink/Skia/ANGLE/Dawn غير مبنية هنا (سببيًا)؛ QuickJS ≠ V8 |

**تشغيل hello-ultra (يتطلب نسخة `my-web-renderer` لـ ICU):**
```bash
git clone --depth 1 <mirror> my-web-renderer   # أو استخدم المسار الموجود
python3 tools/uboot/uboot.py --renderer /path/to/my-web-renderer build hello_ultra
./build/hello_ultra/hello_ultra --out-dir out --renderer /path/to/my-web-renderer
cat out/ultra-report.json   # result: PASS
```

## الحالة الصريحة (2026-11-27)

- ✅ ملموس ومُنجز في هذه البيئة (Linux x86_64 + lavapipe + Xvfb): UCL مدمجة داخل Native Core، ICU 78.2 مبنية بالكامل، QuickJS حقيقي عبر واجهة محايدة، **نافذة X11 أصلية تعمل**، **Vulkan (lavapipe) يرسم ويقدّم على الشاشة**، **Web Runtime APIs حقيقية**، Application windowed، SBOM + pack + قياسات — كل ذلك **مبني ومُختبَر (7/7) ويعمل فعلًا**.
- ❌ **لا web engine**: لا Blink (B2/B3) — **لكن V8 16.0.0 أُنجز**: مبني ومربوط ومُختبر (`v8_js_tests` PASS، UBuild 9/9 PASS؛ بوضع اختياري `EngineKind::kV8` خلف نفس واجهة js::Engine؛ QuickJS هو الافتراضي ولم يُستبدل) — Phase 4/8 (web-smoke-test) تبقى **BLOCKED بلا Blink**. لا تدّعِ «Chromium داخل Ultra» — لم يحدث ولم يقترب.
- ⚠️ **كل أرقام MSV `PROPOSED` وليست `SUPPORTED`** حتى: (1) بناء Ultra الفعلي على sysroots قديمة عبر المختبر؛ (2) خضرة `compatibility-test-matrix.csv` — لا تزال NOT TESTED بالكامل.
- ✅/⬜ **V8 — أُنجز (انظر أعلاه)** · يتطلب بنية غير متوفرة هنا (موثقة في `docs/blockers/blockers-2026-11-27.md`): Blink/Skia/ANGLE/Dawn، بوابات Windows/macOS/Android، مختبر T3، Wayland/Windows/macOS backends. (شبكة/TLS/fetch — **مُغلقة**: net_ultra + webrt Fetch/WebSocket مع CORS/Cookies/localStorage، انظر `docs/blockers.md`.)

الهندسة الآن **مبنية وتعمل وتُقاس على هذه البيئة**؛ ما تبقى يحتاج أجهزة/موارد أكبر، لا مزيدًا من الوثائق.

## ما أُضيف في الجولة 2026-11-28 — Ultra SDK & Build System (بأسلوب Flutter)

| الملف | المحتوى |
|---|---|
| `docs/SDK-ARCHITECTURE.md` | المعمارية الكاملة: مسارا Engine/Application، بنية SDK، registry، CLI، الكاش، الـ profiles، حدود صادقة |
| `docs/REMOTE-BUILD.md` | تصميم Remote Build/CI (تصميم موثق؛ النشر الفعلي لم يتم) |
| `docs/SDK-AUDIT-2026-11-28.md` | Phase 0 — خط الأساس المقاس قبل العمل |
| `docs/REPORT-2026-11-28-SDK-AND-BUILD-SYSTEM.md` | التقرير النهائي بالعربية (17 قسمًا) |

**أوامر جديدة:**
```bash
python3 tools/sdk/pack_sdk.py --out-dir sdk-dist          # بناء SDK من المصدر عبر UBuild
python3 tools/registry/registry.py init registry && python3 tools/registry/registry.py add registry sdk-dist/ultra-sdk-*.tar.gz
./ultra doctor                                            # فحص البيئة وSDK
./ultra sdk install linux --from registry                 # تثبيت SDK (SHA-256-verified, offline بعدها)
./ultra create my_app && cd my_app
./ultra build linux --release                             # بناء التطبيق دون إعادة بناء المحرك
./ultra pack --format all                                 # tar.gz + .deb من الثنائي الجاهز
tests/sdk/sdk_flow_test.sh                               # 27 فحصًا end-to-end
```

**الحقيقة الأهم**: SDK الحالي = Ultra Native Runtime (QuickJS) — **Blink غير مبني إطلاقًا**. **V8 16.0.0 أصبح مبنيًا ومربوطًا ومُختبرًا** على مضيف التطوير (خلف نفس واجهة js::Engine، بوضع اختياري `EngineKind::kV8`؛ js_tests خضراء على V8 الحقيقي، UBuild 9/9 PASS؛ QuickJS ما زال الافتراضي ولم يُستبدل) — لكن **حزمة SDK الحالية لا تتضمن V8**؛ تضمينه للتغليف يتطلب تحديث THIRD-PARTY-NOTICES/SBOM شرطًا قبل أي شحن. لا React/Vue/Angular يعملان بعد. كل ذلك موثق في `docs/SDK-ARCHITECTURE.md §9` و`docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`.
