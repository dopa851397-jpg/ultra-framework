# Ultra Framework — الجزء الثاني: Ultra Compatibility Layer (UCL)
## التصميم المركزي لنظام التوافق متعدد الإصدارات

UCL هي المكوّن الوحيد المخوَّل لاتخاذ قرار "هل تعمل هذه الميزة على هذا الجهاز؟". كل باقي كود Ultra يسأل UCL ولا يفحص بنفسه.

---

## 4. معمارية UCL

```
┌──────────────────────────────────────────────────────────────────┐
│                        تطبيقات Ultra                               │
├──────────────────────────────────────────────────────────────────┤
│  UCL Public API  (ucl::GetCapabilities() / ucl::Report() / Guard)  │
├─────────────┬──────────────┬──────────────┬───────────────────────┤
│  Discovery  │  Negotiation │  Enforcement │  Reporting            │
│  ─────────  │  ──────────  │  ───────────  │  ─────────            │
│  OsInfo     │  Backend     │  FeatureGuard│  UclReport (JSON)     │
│  CpuInfo    │  Selector    │  CompileGuard│  Logging / Telemetry  │
│  GpuProbe   │  Fallback    │  Runtime     │  compat-report.json   │
│  ApiProbe   │  Ladder      │  Guard       │  CI Gate              │
├─────────────┴──────────────┴──────────────┴───────────────────────┤
│  Platform Backends:  D3D12 │ D3D11/WARP │ Vulkan │ Metal │ GL/ES   │
│                      ANGLE  │ Skia-CPU   │ WKWebView (iOS)         │
├──────────────────────────────────────────────────────────────────┤
│  Blink │ V8 │ Skia │ ANGLE │ Dawn │ ICU │ FreeType │ NSS │ …       │
└──────────────────────────────────────────────────────────────────┘
```

### 4.1 الوحدات السبع

1. **OS Discovery** (`ucl::os`): قراءة إصدار النواة/النظام الفعلي.
   - Windows: `RtlGetVersion` (وليس `GetVersionEx` المزخرف)، معمارية عبر `IsWow64Process2`.
   - macOS/iOS: `uname` + `sysctl kern.osproductversion` / `NSProcessInfo.operatingSystemVersion`.
   - Linux: `uname` + `/etc/os-release` (للعرض فقط — القرار على القدرات)، `getauxval(AT_HWCAP)` للـ SIMD (SSE3/AVX2/NEON).
   - Android: `android.os.Build.VERSION.SDK_INT` + NDK `__system_property_get`.
2. **GPU/API Probe**: إنشاء جهاز GPU حقيقي وقت الإقلاع (أو أول طلب رسم):
   - D3D12: `D3D12CreateDevice` + `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS)` (FL وRBT).
   - Vulkan: `vkEnumerateInstanceVersion` + `vkGetPhysicalDeviceFeatures2` (الميزات المطلوبة لـ Dawn) + قائمة الـ ICD المُحمّلة فعليًا (وليس الافتراض).
   - Metal: `MTLCreateSystemDefaultDevice` + عائلة GPU (`supportsFamily: MTLGPUFamilyApple3/Mac2…`) + `supportsRasterizationRateMap` إلخ.
   - GL/ANGLE: `eglGetPlatformDisplay` → إنشاء context تجريبي → فحص امتدادات فعلية (`GL_EXTENSIONS` عبر KHR_get_all_extensions) لا قائمة مُعلنة.
   - فشل أي probe لا يعني فشل الإقلاع — يسجَّل ويُستكمل بالـ Fallback Ladder.
3. **Backend Selector**: Decision tree (4.3) يختار: `Dawn → ANGLE → Skia-Accelerated → Skia-CPU → SafeMode`.
4. **Fallback Ladder**: لكل قدرة سلسلة بدائل مرتبة؛ التنفيذ ينزل درجة درجة ولا يقفز.
5. **FeatureGuard / Isolation**:
   - Compile-time: `UCL_ENABLE_WEBGPU`، `UCL_ENABLE_WASM_THREADS`… (تُعطّل وحدات كاملة في فروع legacy).
   - Runtime: `if (UCL_HAS(Feature::WebGPU)) … else fallback` — الفحص من الـ snapshot المخزَّن، كلفته قراءة متغير.
   - عزل الميزات الحديثة: لا تترابط أي ميزة حديثة مع مسار الإقلاع الحرج؛ تعطّلها لا يمنع فتح التطبيق.
6. **Capability Snapshot & Cache**: نتيجة الفحص تُخزَّن (cache file + ذاكرة) لتجنب إعادة الـ probing؛ تُبطل عند تغيّر تعريف GPU/تعريف النظام.
7. **Reporting**: `UclReport` يُرفق اختياريًا مع تقارير الأعطال، ويُولَّد في CI لكل هدف بناء (القسم 9).

### 4.2 أنواع الواجهة (مرجعية — C++20)

```cpp
namespace ultra::ucl {

enum class OsKind { Windows, MacOS, Linux, Android, IOS, IPadOS, Unknown };
enum class Arch  { X64, Arm64, X86, Arm32, Unknown };

struct OsInfo {
  OsKind kind; Arch arch;
  int major, minor, patch;        // الإصدار الفعلي المقروء من النظام
  uint64_t build;                 // Windows build / Darwin kernel / Android SDK
  std::string distro_id;          // Linux: ubuntu|debian|fedora|arch… (عرض فقط)
  bool kernel_or_sdk_at_least(int maj, int min) const;
};

struct GpuInfo {
  std::string vendor, renderer, driver_version;
  bool has_d3d12, has_d3d11, has_vulkan, has_metal, has_gles, has_gl;
  int vulkan_api;                 // 0 = غير متاح. 0x401000 = 1.1.0
  int d3d12_feature_level;        // 0 / 0xb000 (11.0) / 0xb100 (11.1) …
  bool d3d12_resource_binding_tier2_plus;
  int metal_family;               // -1 لا يوجد؛ 3/4… وفق MTLGPUFamilyApple*
  std::array<bool, 8> simd;       // SSE3, AVX2, NEON, dotprod, …
};

enum class Feature : uint16_t {   // ~64 بت لكل ميزة؛ لا تتجاوز 64 لكل word
  WebGL1, WebGL2, WebGPU, WasmSimd, WasmThreads, SharedArrayBuffer,
  OffscreenCanvas, VideoDecodeHW, AudioWorklet, SystemDarkMode,
  Win11Acrylic, WaylandFractionalScaling, ProMotion, MetalFX, …
};

struct CapabilitySnapshot {
  OsInfo os; GpuInfo gpu;
  bool has(Feature f) const;          // O(1) من bitmask
  std::string ToJson() const;         // للتقرير
};

enum class Backend { Auto, DawnD3D12, DawnVulkan, DawnMetal,
                     AngleD3D11, AngleVulkan, AngleGL, AngleGLES,
                     SkiaCPU, SafeMode };

struct BackendDecision { Backend chosen; std::vector<std::string> rejected; };

CapabilitySnapshot ProbeOnce();                  // مرة عند الإقلاع
BackendDecision    SelectBackend(const CapabilitySnapshot&, Backend hint);
bool               IsEnabled(Feature);           // من الـ snapshot
UclReport          GenerateReport();             // JSON كامل
void               SetOverride(Feature, bool);   // --ucl-disable=webgpu,…
} // namespace ultra::ucl
```

### 4.3 شجرة القرار للرسوميات (مختصرة)

```
WebGPU مطلوب؟
 ├─ Windows: D3D12CreateDevice ينجح && FL≥11.0 && (FL 11.1 || RBT2+) && shader SM5.1
 │    ├─ نعم → DawnD3D12
 │    └─ لا  → Vulkan ≥1.1 بكل ميزات Dawn المطلوبة؟ → DawnVulkan : ↓WebGL
 ├─ macOS/iOS: Metal متاح && عائلة ≥ Apple3/Mac2 بميزات Dawn
 │    ├─ نعم → DawnMetal
 │    └─ لا  → ↓WebGL
 ├─ Linux/Android: Vulkan ≥1.1 + الميزات السبع المطلوبة (depthBiasClamp،
 │    fragmentStoresAndAtomics، fullDrawIndexUint32، imageCubeArray،
 │    independentBlend، sampleRateShading، BC أو ETC+ASTC)؟
 │    ├─ نعم → DawnVulkan
 │    └─ لا  → ↓WebGL
 ↓WebGL (دائمًا تقريبًا):
 ├─ Windows: ANGLE→D3D11 (FL≥10.0)  → Vulkan → GL Desktop → WARP(برمجي) → SkiaCPU
 ├─ macOS:   ANGLE→Metal (ES2/ES3 فقط) → GL 4.1 (Intel مُهمل) → SkiaCPU
 ├─ Linux:   ANGLE→Vulkan → Desktop GL → lavapipe(SW Vulkan) → SkiaCPU
 ├─ Android: ANGLE→GLES 3.x → GLES 2.0 → SkiaCPU
 └─ iOS:     WKWebView (WebGL عبر WK) + Metal عبر Ultra
SafeMode: 2D فقط، لا GPU، لا Wasm JIT (أو JIT مغلق لأسباب أمنية)، للحالات المعطوبة
```

`--ucl-force-backend=angle-d3d11` و`--ucl-disable=webgpu` للتشخيص وفرض مسارات بديلة في المختبر.

### 4.4 سياسات العزل (Isolation)

- **لا استدعاء مباشر** لأي API أحدث من MSV: يُحظر بقاعدة lint (`ultra-lint-ucl`) ترصد `CreateDXGIFactory2`/`MetalFX`/`VK_KHR_*` خارج ملفات `ucl/backends/*`.
- **Feature folds**: كل ميزة حديثة = وحدة اختيارية تُسجَّل في `FeatureRegistry`؛ فشل تسجيلها = الميزة تُعلَّم غير متاحة فقط.
- **فشل مكون ≠ فشل التطبيق**: استثناءات داخل backend تُلتقط في حدّها الأعلى وتُسقط للمسار الأدنى مع تسجيل واضح.
- **Crash triage**: `UclReport` يرفق مع Minidump ⇒ نعرف فورًا أي قدرة فشلت (Driver قديم؟ Vulkan ناقص؟ إلخ).

---

## 5. بدائل الواجهات غير المدعومة (Fallback Catalogue)

| الميزة/الواجهة | المدى الحديث | البديل 1 | البديل 2 | السلوك في أقدم MSV |
|---|---|---|---|---|
| WebGPU (Dawn) | Win(D3D12 FL11.x) / macOS+iOS(Metal) / Linux+Android(Vulkan 1.1+) | WebGL2 عبر ANGLE | WebGL1 عبر ANGLE | SafeMode/SkiaCPU أو تعطيل الميزة وإشعار واضح |
| WebGL2 | ANGLE D3D11 FL≥10.0 / Metal(ES3) / GLES3 / Vulkan / Desktop GL | WebGL1 (ANGLE) | SkiaCPU (2D Canvas فقط، بلا 3D) | يعمل (أداء منخفض) |
| Vulkan (مباشرة) | API 24+ أجهزة، Linux Mesa ≥ 22 موصى | lavapipe (برمجي) | ANGLE-GL | غير متاحة → WebGL عبر ANGLE-GLES/GL |
| Metal 3/4 | Apple7+ (A14/M1+) | Metal 2 (كل أجهزة MSV) | ANGLE-on-Metal | Metal 2 دائمًا متوفر على MSV |
| D3D12 | Win10 FL12 | D3D11 | WARP | D3D11 FL9.3 للوضع الأدنى |
| AVX2/NEON SIMD | حديث | SSE3/NEON خط الأساس | مسار C محمول | إلزامي ضمن MSV (SSE3/NEON-basic) |
| WKWebView الحديث (iOS) | iOS 17+ | مسار ES2020/CSS مخفف | تعطيل OffscreenCanvas إلخ | الوظائف الأساسية تعمل |
| Wasm SIMD / Threads | حديث | Wasm خط الأساس | تعطيل + JS fallback | يعمل بلا SIMD/Threads |
| Wayland fractional scaling | حديث | Wayland كامل + تقريب | X11/XWayland | X11 عبر `--ozone-platform=x11` |
| ProMotion 120Hz | حديث | 60Hz | — | 60Hz |

---

## 6. استراتيجية الاعتماديات (التدقيق الإلزامي)

### 6.1 لكل اعتماد: ما يجب توثيقه (قالب ADR)

1. أقدم نظام تشغيل تشغيلي تدعمه فعليًا (Linux: أصغر `GLIBC_*` في `.gnu.version_r`؛ Windows: أدنى `_WIN32_WINNT`؛ Apple: `DEPLOYMENT_TARGET`).
2. أدنى مترجم / SDK / NDK / Xcode.
3. الاعتماديات الفرعية التي تفرض الرفع (مثال: C++20 ⇒ GCC 11 / Clang 13+ / MSVC 19.30).
4. هل يوجد فرع/إصدار أقدم متوافق؟ (مثال: Skia قبل الانتقال الكامل لـ C++20) وكلفة تجميده (أمان؟ merge hell؟).
5. هل يمكن بناء مكون بإعدادات Legacy معزولة (gn args / cmake preset منفصل)؟
6. قرار: يُرفع MSV / يُجمَّد فرع / يُبدَّل مكون / يُعطَّل في MSV.

### 6.2 تدقيق المكونات الأساسية (حقائق موثقة + خطة)

| المكوّن | أقدم دعم عملي موثق | متطلب المترجم | ما الذي يرفع الحد الأدنى؟ | البدائل/المعالجة |
|---|---|---|---|---|
| **Blink** | يتبع Chromium الحالي (Wen10+/macOS13+/Ubuntu18.04+/Android10+/iOS17+ كمتطلب upstream) | C++20، clang المرفق | Chromium upstream نفسه | تجميد فرع M138/M139 لفروع legacy فقط؛ وإلا MSV يتبع upstream |
| **V8** | نفس Blink | C++20 (C++23 مبدئيًا Jan 2026) | نفس Blink | كما Blink |
| **Skia** | ما دامت C++20 متاحة (GCC 11+/Clang 13+) | C++20 (Oct 2025 اعتماد GCC 11) | مكتبات C++ على التوزيعة | بناء static libstdc++/libc++ أو sysroot قديم؛ Skia-قبل-C++20 للفرع legacy فقط |
| **ANGLE** | Win7+/GL مكتمل ES2؛ ES3.0 على D3D11/Vulkan/GL/Metal | C++17/20 | D3D11 FL | D3D9 backend (ES2 فقط) للأجهزة القديمة جدًا؛ WARP |
| **Dawn** | Vulkan 1.1 / D3D12 FL11 / Metal3 | C++17+ | **أعلى مطلّب رسومي** — يرفع MSV فعليًا على الأجهزة القديمة | لا يُرفع MSV بسببه: Dawn يُعطَّل ويصبح WebGPU `unavailable` مع WebGL بديل (قسم 7.4) |
| **ICU** | نظام قديم مدعوم عبر تجميع data المصغّر | C++11+ | حجم data (~30MB) | `icu_small` + لغات منتقاة؛ system ICU ممنوع (تباين الإصدارات) |
| **FreeType** | واسع جدًا | C | — | بناء داخلي، وضع `FT_CONFIG_OPTION_ERROR_STRINGS=OFF` |
| **NSS / BoringSSL** | داخلي في Chromium | حديث | — | داخلي دائمًا؛ لا system NSS |
| **harfbuzz / woff2 / zlib / brotli** | واسع | C/C++ حديث | — | داخلي |
| **libc++ (Android/Apple)** | static link | — | — | static دائمًا |
| **musl مقابل glibc (Linux)** | musl ممكن نظريًا | — | Skia/V8 يفضلون glibc | لا نبني flavor musl رسميًا (CI ينفجر)، tarball ثابت يعتمد على glibc 2.31 |

### 6.3 خطر "الرفع بالتتابع" (Dependency Creep) — وكيف نمنعه

- **Rule:** أي PR يرفع `build/common.gypi`/`.gn`/`CMakeLists` خاصية يتطلب إصدار نظام/مترجم أعلى يجب أن يرفق ADR أو يُرفض.
- **CI Guard:** فحص آلي لرموز النواتج:
  - Linux: `objdump -T ultra | grep -oE 'GLIBC_[0-9.]+' | sort -V | tail -1` يجب أن يكون ≤ MSV.
  - Windows: `dumpbin /dependents` + فحص `_WIN32_WINNT`.
  - macOS/iOS: `otool -arch arm64 -l` لـ `LC_BUILD_VERSION` و`minos`.
  - Android: `objdump -p libultra.so` و`minSdkVersion` في الـ manifest.
- **Dependabot-like بوت** للـ third_party مع مراجعة بشرية لسطر "Minimum requirements" في كل ملاحظة إصدار قبل الدمج.

### 6.4 برنامج التدقيق الفعلي (قبل تثبيت MSV رسمي)

1. بناء `stable` على sysroots: Ubuntu 20.04 و22.04 و24.04، Debian 11، CentOS Stream 9، Windows 10 SDK 17763/19041، macOS deployment target 13.0/14.0، NDK مع `ANDROID_PLATFORM=android-29`، Xcode مع deployment target 16.0.
2. قياس بصمة الرموز (`version scripts`) لكل ناتج واشتقاق **الحد الفعلي** آليًا.
3. تجربة تجميد فروع: Skia@(قبل C++20)، ANGLE@D3D9، Chromium@M138 — قياس كلفة 3 أشهر صيانة لكل فرع على حدة.
4. نشر `docs/audit/<date>-msv-evidence.md` بنتائج كل منصة؛ لا تُحدَّث جداول MSV قبله.

---

## 7. سياسة تحديد الحد الأدنى (Minimum Version Policy)

### 7.1 التعريفات

- **MSV — Minimum Supported Version:** أقدم إصدار نُشغّل عليه وندعم التطبيقات فيه رسميًا (بميزاته الكاملة المعلنة).
- **Recommended Version:** أقدم إصدار نوصي به للإنتاج (أحدث من MSV عادةً).
- **Latest Tested Version:** أحدث إصدار اجتاز المصفوفة كاملة في آخر دورة.
- **Legacy Compatibility Status:** حالة فرع legacy: `ACTIVE-SECURITY-ONLY` / `FROZEN` / `EOL-DATE`.
- **Unsupported Versions:** صراحةً كل ما دون MSV.
- **Features Requiring Newer OS:** قائمة معلنة لكل إصدار (توليد آلي من الـ registry).

### 7.2 دورة اعتماد MSV

```
PROPOSED (هذا المستند)
   ↓ بناء على sysroot + قياس رموز (6.4)
VERIFIED-BY-BUILD
   ↓ اجتياز مصفوفة الاختبار كاملة (القسم 8) على جهاز/VM فعلي
SUPPORTED (MSV الرسمي)
   ↓ مرور 3 أشهر دون تراجع
RECOMMENDED CANDIDATE (يُعلن عند الإصدار التالي)
```

أي انتقال `SUPPORTED → UNSUPPORTED` يتطلب: Deprecation Notice في إصدارين متتاليين + ADR + Migration Guide. لا رفع صامت أبدًا.

### 7.3 ماذا لو رفض اعتماد Legacy؟ (البدائل المعتمدة قبل أي رفع MSV)

1. فرع legacy مجمّد (M138/M139) مع SECURITY-LIMITED وEOL معلن.
2. مزايا أقل على MSV (تعطيل Dawn فقط، إبقاء WebGL/ES2 — أي **خفض ميزات لا إسقاط نظام**).
3. مسار برمجي (SkiaCPU/WARP/lavapipe) — أداء منخفض لكن **يعمل**.
4. توزيعة "Ultra Lite" بدون WebGPU/WasmThreads للأجهزة الطرفية.
5. آخر حل: رفع MSV — فقط بعد أن ترفض 1–4 بأدلة قياس.

### 7.4 قواعد خاصة بالاعتماديات المتطلبة (Dawn مثال)

- Dawn هو المحدد الأعلى للرسوميات الحديثة. **لا يُسمح** بأن يتحول إلى شرط MSV عام.
- التنفيذ: `UCL_FEATURE_WEBGPU=OFF` في بناء legacy؛ في البناء العام، WebGPU تُعلَّم `unavailable` وقت التشغيل دون أي أثر على إقلاع التطبيق.
- يحق لتطبيق Ultra التجاري أن **يشترط** WebGPU في manifest الخاص به (opt-in) — عندها UCL يمنع التشغيل برسالة واضحة بدل تعطل غامض.

---

## 8. مصفوفة اختبار التوافق (Compatibility Test Matrix)

### 8.1 محاور المصفوفة

`المنصة × إصدار النظام × المعمارية × GPU × واجهة الرسوميات × نوع الاختبار`

### 8.2 أمثلة صفوف (القالب الكامل في `02-compatibility-test-matrix.csv`)

| # | OS | Arch | GPU | Graphics API | الفئة | الحالة المبدئية |
|---|---|---|---|---|---|---|
| W01 | Windows 10 1809 | x64 | Intel HD 620 | D3D11 FL 11.1 | كل الفئات | NOT TESTED |
| W02 | Windows 10 22H2 | x64 | NVIDIA GTX 1050 | D3D12 | كل الفئات | NOT TESTED |
| W03 | Windows 11 24H2 | x64 | AMD RX 6600 | D3D12/Vulkan | كل الفئات | NOT TESTED |
| W04 | Windows 11 24H2 | ARM64 | Snapdragon X | D3D12 | كل الفئات | NOT TESTED |
| W05 | Windows 10 (قديم جدًا GPU) | x64 | Intel GMA 4500D | WARP/SkiaCPU | 2D فقط | NOT TESTED |
| W06 | Windows 7 SP1 (فرع legacy) | x64 | — | D3D9/WARP | تشغيل أساسي | BLOCKED (قرار ADR) |
| M01 | macOS 13.0 | Intel (2017 MBP) | Intel Iris 640 | Metal 2 | كل الفئات | NOT TESTED |
| M02 | macOS 13.x | Apple Silicon M1 | Apple7 | Metal 3 | كل الفئات | NOT TESTED |
| M03 | macOS 12.7 (legacy) | Intel NVIDIA Kepler | — | ANGLE-Metal | تشغيل أساسي | BLOCKED (ADR-003) |
| M04 | macOS 26 | Apple Silicon M4 | Apple9 | Metal 4 | كل الفئات | NOT TESTED |
| L01 | Ubuntu 20.04 | x64 | Intel UHD 620 (Mesa) | Vulkan 1.2/GL | كل الفئات | NOT TESTED |
| L02 | Debian 11 | x64 | NVIDIA proprietary 470 | GL | كل الفئات | NOT TESTED |
| L03 | Rocky 8 (legacy) | x64 | Mesa قديم | GL/llvmpipe | أساسي | BLOCKED (ADR) |
| L04 | Ubuntu 24.04 / Wayland | x64 | AMD + Mesa | Vulkan | كل الفئات + Wayland | NOT TESTED |
| L05 | Fedora 42 / Wayland | x64 | — | Vulkan | كل الفئات + Wayland | NOT TESTED |
| L06 | Arch | x64 | — | Vulkan | كل الفئات | NOT TESTED |
| A01 | Android 10 (API 29) | arm64 | Adreno 530 | GLES 3.2 | أساسي | NOT TESTED |
| A02 | Android 12 (API 31) | arm64 | Mali-G78 | Vulkan 1.1 | كل الفئات | NOT TESTED |
| A03 | Android 14/15 | arm64 | Adreno 740 | Vulkan 1.3 | كل الفئات | NOT TESTED |
| A04 | Android 10 (بدون Vulkan) | arm64 | PowerVR قديم | GLES 2.0 | أساسي فقط | NOT TESTED |
| A05 | ChromeOS x86_64 | x86_64 | — | Vulkan/GLES | أساسي | NOT TESTED |
| I01 | iOS 16 | arm64 | A13 (Apple6) | Metal 2/3 | كل الفئات | NOT TESTED |
| I02 | iOS 17/18 | arm64 | A17 Pro | Metal 3 | كل الفئات | NOT TESTED |
| I03 | iPadOS 26 | arm64 | M4 | Metal 4 | كل الفئات (iPad UX) | NOT TESTED |

### 8.3 فئات الاختبار (إلزامية لكل صف)

1. **الإقلاع ودورة الحياة:** cold/warm start، خلفية/أمامي، استعادة الحالة، multi-window.
2. **HTML/CSS:** HTML Living Standard (subsets لكل MSV)، CSS الحديث + تراجع graceful (`@supports`).
3. **JavaScript:** Test262-subset؛ ES2020 خط الأساس على MSV؛ اختلافات JIT (Sparkplug/Maglev/TurboFan) حسب المعمارية (ARM64 vs x64).
4. **الرسوميات:** WebGL conformance (khronos) + WebGPU CTS على المدعومة فقط؛ فحص الرسوميات بالبكسل (pixel-diff) على GPU قديم وجديد؛ Skia goldens.
5. **المدخلات:** لمس/قلم/ماوس/لوحة مفاتيح/IME/gamepad؛ Wayland fractional scale؛ iPad trackpad+pencil.
6. **الصوت:** WebAudio (latency على X11/Pulse vs PipeWire)، MediaCodec على Android، AAudio مقابل OpenSL ES مهمل.
7. **الشبكة:** TLS 1.2/1.3، شهادات قديمة على أنظمة قديمة (سلسلة جذور)، HTTP/2، proxy.
8. **التخزين:** Quota على Android القديم (scoped storage)، مسارات sandbox على macOS/iOS، صلاحيات Linux (portal/Flatpak).
9. **الذاكرة:** استقرار 72 ساعة (leak soak) على أجهزة MSV ذات RAM ≤ 4GB.
10. **الأمان:** تحديث التطبيق، CSP، sandbox (seccomp/Win sandbox/App Sandbox)، بدء بارد على نظام قديم بآخر التصحيحات.
11. **الترقية:** من Ultra سابق → الحالي (ترحيل بيانات)، ومن فرع legacy → مستقر.

### 8.4 سياسة "NOT TESTED"

- أي صف لم يُنفذ فعليًا يُطبع `NOT TESTED` في كل تقرير إصدار. **ممنوع** الإعلان عن دعم غير مختبر — هذا شرط قانوني/تسويقي وليس فنيًا فقط.
- CI يفشل إذا وُسم MSV بـ `SUPPORTED` دون نتيجة خضراء في كل فئات 8.3 على الأقل على **جهاز حقيقي أو VM معجل فعليًا** (لا محاكي للرسوميات عند الإعلان عن GPU دعم).

### 8.5 بنية المختبر والـ CI

- **ذاتي (self-hosted runners):** أجهزة Windows 10/11 حقيقية، Mac Intel (Ventura) + Mac Apple Silicon (أحدث)، أجهزة Android (API 29، 31، 34)، iPhone/iPad بنفس iOS 16/17.
- **VMs:** Hyper-V/VMware لـ Win10 1809 وServer 2016؛ Multipass لـ Ubuntu 20.04؛ VirtualBox لإصدارات Fedora القديمة؛ Xvfb + lavapipe كمسار رسوميات افتراضي.
- **سحابة:** Firebase Test Lab (Android/API 29+)، MacStadium (إصدارات macOS/iOS)، Device Farm (AWS) للتغطية الإضافية — مع تسجيل أجهزة محددة لا "latest phone".
- **مصفوفة GitHub Actions:** `build:` (6 flavors) × `smoke:` (إقلاع + 100 اختبار دخان) × `nightly:` (المصفوفة كاملة).
- **XR (تمديد مستقبلي):** نفس المحاور + 60fps إلزامية.
