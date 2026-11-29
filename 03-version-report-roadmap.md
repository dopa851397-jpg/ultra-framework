# Ultra Framework — الجزء الثالث: تقرير الحد الأدنى لكل منصة، الإصدار، المخاطر، وخارطة الطريق

## 9. تقرير الحد الأدنى لكل منصة (Minimum Version Report) — القالب الإلزامي والقيم المعتمدة

كل إصدار Ultra ينشر هذا التقرير في `docs/compatibility/<version>.md` وJSON مرفق. القيم أدناه هي **الحالة الحالية (2026-11-27): كلها PROPOSED / NOT TESTED** — تُحدَّث بعد التدقيق (6.4) والمختبر (8.5).

### 9.1 Windows

| الحقل | القيمة (2026-11-27) |
|---|---|
| Minimum Supported Version | **PROPOSED:** Windows 10 1809 (x64) / Windows 11 21H2 (ARM64) / Server 2016+ (x64) |
| Recommended Version | Windows 11 22H2+ |
| Latest Tested Version | **NOT TESTED** (يُملأ بعد دورة الاختبار الأولى) |
| Legacy Compatibility Status | Win7/8.1: **مرفوض افتراضيًا** — دراسة ADR-002، وإن أُقرّ فيكون SECURITY-LIMITED بفرع مجمّد (Chrome 109-era) مع EOL معلن |
| Unsupported Versions | XP, Vista, 7, 8/8.1 (ما لم يُقر ADR-002), Server 2008/R2 وفما دون |
| ميزات تتطلب إصدارًا أحدث | WebGPU ⇒ D3D12 FL 11.0/11.1 + RBT2 (وإلا تعطيل تلقائي)؛ Win11 Acrylic؛ D3D11 FL 10.0+ لـ WebGL2 (FL 9.3 = WebGL1 فقط)؛ ARM64 أصيل ⇒ Win11 |

### 9.2 macOS

| الحقل | القيمة (2026-11-27) |
|---|---|
| Minimum Supported Version | **PROPOSED:** macOS 13 Ventura (Intel + Apple Silicon، Universal 2) |
| Recommended Version | macOS 14 Sonoma / 15 Sequoia / 26 (الأحدث المستقر) |
| Latest Tested Version | **NOT TESTED** |
| Legacy Compatibility Status | macOS 12 (دراسة ADR-003 — يتطلب فرع Blink أقدم؛ عالي الكلفة)؛ ≤10.15 مرفوض |
| Unsupported Versions | أقدم من 12 (رسميًا)، جميع إصدارات 32بت |
| ميزات تتطلب إصدارًا أحدث | Metal 3/MetalFX ⇒ macOS 13 + عائلة Apple7؛ Metal 4 ⇒ macOS 26؛ ProMotion ⇒ 14/16 بأجهزة داعمة؛ Sequoia+ لبعض ميزات UI |

### 9.3 Linux

| الحقل | القيمة (2026-11-27) |
|---|---|
| Minimum Supported Version | **PROPOSED:** flavor `stable`: Ubuntu 20.04 / Debian 11 — **glibc 2.31**، kernel **4.19+** runtime (5.4 موصى) |
| Recommended Version | Ubuntu 24.04 LTS / Debian 12+ / Fedora 41+ مع kernel 6.x |
| Latest Tested Version | **NOT TESTED** |
| Legacy Compatibility Status | flavor `legacy-glibc228` (Rocky/RHEL 8) — اختياري، ADR-005؛ glibc 2.17/CentOS 7 مرفوض |
| Unsupported Versions | أي glibc < 2.31 في flavor stable؛ kernel < 4.19؛ توزيعات EOL بلا مستودعات أمنية |
| توزيعات خارج القائمة | تعمل ما دامت glibc ≥ 2.31 ولم تُكسر التبعيات — لكن "تعمل" ≠ "مدعومة"؛ المدعوم = ما في المصفوفة فقط |
| ميزات تتطلب إصدارًا أحدث | WebGPU ⇒ Vulkan 1.1 + الميزات السبع (Dawn)؛ Wayland fractional scaling ⇒ Wayland ≥ 1.20 + compositor مناسب؛ HiDPI كامل على X11 محدود (X11 لا يعرف بالتقاطعات) |

### 9.4 Android

| الحقل | القيمة (2026-11-27) |
|---|---|
| Minimum Supported Version | **PROPOSED:** **API 29 (Android 10)** |
| Recommended Version | API 34+ (Android 14+) |
| Latest Tested Version | **NOT TESTED** |
| Legacy Compatibility Status | API 26–28 (Android 8/9): فرع مجمّد على Chromium M138-era — SECURITY-LIMITED، ADR-004؛ API ≤ 25 مرفوض (يحوي Vulkan loader قديم وعدم وجود AndroidX حديث) |
| المعماريات | arm64-v8a رسمي؛ x86_64 (محاكي/ChromeOS)؛ armeabi-v7a مرفوض |
| ميزات تتطلب إصدارًا أحدث | WebGPU ⇒ API 29+ **+** جهاز Vulkan 1.1 فعليًا (ليست كل أجهزة API 29 تحويه — يُكشف وقت التشغيل)؛ VideoDecodeHW ⇒ MediaCodec API 29+ مع مستويات متغيرة؛ Scoped storage ⇒ API 29/30؛ AAudio ⇒ API 26+ (جيد هنا) |

### 9.5 iOS / iPadOS

| الحقل | القيمة (2026-11-27) |
|---|---|
| Minimum Supported Version | **PROPOSED:** **iOS 16.0 / iPadOS 16.0** (arm64؛ بشرط أن يسمح Xcode الجاري — وإلا يُرفع إلى 17) |
| Recommended Version | iOS/iPadOS 17+ |
| Latest Tested Version | **NOT TESTED** |
| Legacy Compatibility Status | لا يوجد — Apple لا تسمح بفحوص أقل مما يدعمه Xcode |
| Unsupported Versions | 32بت (iPhone 5c وفما دون)؛ iOS < 15 |
| ميزات تتطلب إصدارًا أحدث | WKWebView الأحدث (CSS/JS الحديث) ⇒ iOS 17+ فعلًا؛ Metal 3 ⇒ iOS 16 + A14 (Apple7) متى توفرت؛ Metal 4 ⇒ iPadOS/iOS 26؛ Stage Manager / Windowing كامل ⇒ iPadOS 16+؛ ProMotion ⇒ iPad Pro |

### 9.6 مثال ناتج آلي (compat-report.json المولّد في CI)

```json
{
  "ultra_version": "2026.11.0",
  "generated": "2026-11-27T09:00:00+03:00",
  "platforms": [
    {
      "id": "linux-stable",
      "msv": {"os": "Ubuntu 20.04 / Debian 11", "glibc": "2.31", "kernel": "4.19"},
      "recommended": "Ubuntu 24.04",
      "latest_tested": null,
      "status": "PROPOSED_NOT_TESTED",
      "unsupported": ["glibc<2.31", "kernel<4.19"],
      "features_requiring_newer": {"webgpu": "vulkan>=1.1 + Dawn feature set"}
    }
  ],
  "ucl": {"version": "1.0.0", "max_feature_bits": 128}
}
```

---

## 10. سياسة الإصدار والنشر والتغذية الراجعة

1. **قناة Per-platform:** Ultra stable (كل 4 أسابيع)، Ultra Beta (أسبوعي)، Ultra Legacy (مجدول، ربع سنوي على الأكثر إلا لأمان).
2. **إرفاق التقرير:** كل build تُرفق `compatibility-report.json` + `symbols-footprint.txt` (رموز glibc/SDK الدنيا الفعلية).
3. **بوابات الإصدار (Release Gates):** الاختبار الدخان على كل MSV ✓؛ لا تراجعات في `legacy` ✓؛ تقارير NOT TESTED معلنة ✓؛ لا تسريب رموز أعلى من MSV ✓.
4. **Telemetry (اختياري وبموافقة صريحة):** إحصاءات مجهولة: نسبة الأجهزة لكل إصدار نظام، المسار المختار (Dawn/ANGLE/CPU)، أعطال UCL — تقود قرار رفع MSV المستقبلي بأدلة.
5. **قناة إبلاغ:** `compat-report@ultra.dev` + نموذج داخل التطبيق ("ساعدنا على جهازك القديم") مع زر "توليد تقرير توافق" يرفق الـ JSON أعلاه.

## 11. المخاطر والمعالجة

| المخاطرة | الأثر | الاحتمال | المعالجة |
|---|---|---|---|
| Blink يفرض MSV أعلى من هدفنا | إسقاط أنظمة بأكملها | عالٍ | فرع مجمّد legacy + خفض ميزات بدل إسقاط أنظمة؛ مراجعة ADR ربع سنوية |
| فرع legacy يتراكم به ثغرات | اختراق أجهزة قديمة | متوسط | SECURITY-LIMITED فقط، EOL معلن، لا ميزات جديدة، مراجعة أمنية شهرية |
| اختبار جهاز فعلي غير متوفر | إعلان دعم زائف | متوسط | تصنيف NOT TESTED إلزامي؛ رفض أي MSV ترقية قبل نتيجة خضراء حقيقية |
| Vulkan على Android "موجود لكن مكسور" | رسوميات سوداء/تعطل ± subset من الأجهزة | عالٍ | فحص ميزات **فعلي** بإقلاع جهاز Vulkan للقراءة فقط؛ downgrade تلقائي لـ ANGLE-GLES عند فشل أي اختبار صحة |
| glibc 2.31 ينكسر بضغط Debian 11 EOL (LTS ينتهي 2026) | مستخدمون على أنظمة بلا أمان | منخفض | ننصح (لا نفرض) Debian 12+؛ flavor stable يبقى حتى إشعار إيقاف رسمي |
| كلفة Universal 2 الثنائية على macOS | حجم توزيع أكبر | مؤكد | lipo + `-dead_strip` + shards؛ القبول ككلفة حتمية |
| تسريب رمز GLIBC_2.34 في بناء stable | انهيار على Ubuntu 20.04 لدى العميل | متوسط | CI gate بـ objdump (6.3) + بناء كامل على sysroot 20.04 كل nightly |
| قانون/تسويق: "دعم Win7" بينما الأمان منتهي | مساءلة | منخفض | توثيق واضح: legacy = best-effort بلا ضمان أمني؛ عقد مؤسسي LTI منفصل اختياري |

## 12. سجلات القرارات المطلوبة (ADRs) قبل تثبيت أي MSV

- **ADR-001:** اعتماد Chrome M139 كخط أساس مرجعي لـ "upstream reality" وإعادة التقييم كل 6 أشهر.
- **ADR-002:** هل نُنشئ فرع legacy لـ Windows 7/8.1؟ (نعم/لا + EOL + الشروط التجارية).
- **ADR-003:** macOS 12/11/10.15 legacy — الجدوى الفنية والكلفة.
- **ADR-004:** Android API 26–28 legacy — فرع Chromium M138، شروط وEOL.
- **ADR-005:** flavor legacy-glibc228 (RHEL 8) وحجمه خدمة للمؤسسات.
- **ADR-006:** هل WKWebView-only على iOS (لا Blink) — التصميم الرسمي لطبقة Ultra-iOS.
- **ADR-007:** اعتماد UCL رسميًا كطبقة وحيدة لقرارات القدرات + قاعدة lint.

## 13. خارطة الطريق التنفيذية (فصول/شهور)

| الطور | المدة | المخرجات |
|---|---|---|
| **T0 — التدقيق** | أسبوعان | 6.4 كاملة + ADR-001..007 + تثبيت MSVs من PROPOSED إلى VERIFIED-BY-BUILD |
| **T1 — بناء UCL v0** | 4 أسابيع | وحدات 4.1–4.4 + `--ucl-disable/--ucl-force-backend` + lint القاعدة |
| **T2 — الفروع والبناءات** | 3 أسابيع | stable/legacy flavors، sysroots، CI gates (objdump/otool/manifest) |
| **T3 — المختبر** | 6 أسابيع | أجهزة 8.5، تشغيل المصفوفة، تقرير v1 بـ "TESTED/NOT TESTED" فعلي |
| **T4 — الإصدار** | أسبوعان | Ultra 2026.x أول إصدار تدعمه سياسة التوافق هذه + نشر compat-report.json |
| **T5 — الصيانة** | مستمر | مراجعة ربع سنوية للـ MSVs؛ إعادة تقييم فروع legacy؛ بوابة أي رفع MSV |

## 14. المراجع (المصادر الفعلية المستخدمة)

1. Chrome Enterprise — Chrome browser system requirements (Windows/macOS13+/Linux distros/Android 10/iOS): https://support.google.com/chrome/a/answer/7100626?hl=en
2. Chromium Windows build instructions (Windows 10+، VS 2026): https://chromium.googlesource.com/chromium/src/+/main/docs/windows_build_instructions.md
3. Chromium على Linux — حد glibc 2.19 (تاريخي): https://issues.chromium.org/issues/40198073 · بناء 2026 على Ubuntu 22.04: https://browserdevelopers.com/blog/how-to-build-chromium-from-source
4. Chrome for Android — Chrome 139 يتطلب Android 10: https://www.livemint.com/technology/tech-news/google-to-stop-chrome-updates-for-older-android-versions-should-you-be-worried-android-8-android-9-android-10-11750999831011.html
5. Chrome for iOS — يتطلب iOS 17 (Chrome 138+): https://www.idownloadblog.com/2025/06/09/google-chrome-iphone-support-older-models-removed/
6. Dawn support matrix (Vulkan 1.1 / D3D12 FL 11.1 RBT2 / Metal): https://dawn.googlesource.com/dawn/+show/refs/heads/chromium/7218/docs/support.md
7. ANGLE — backends وmatrix كمال ES لكل backend: https://chromium.googlesource.com/angle/angle/+/master/README.md
8. Skia C++20 / GCC 11 كحد أدنى (Oct 2025): https://issues.skia.org/issues/311238827 · سياسة C++ في Chromium: https://chromium.googlesource.com/chromium/src/+/main/styleguide/c++/c++-features.md
9. Android Developers — Vulkan availability per API level + 2022 Baseline: https://developer.android.com/games/develop/vulkan/native-engine-support
10. Metal Feature Set Tables (Apple): https://developer-mdn.apple.com/metal/Metal-Feature-Set-Tables.pdf · Metal version history: https://en.wikipedia.org/wiki/Metal_(API)
11. Qt 6 platform targets (Windows 10 1809 / macOS 10.14 / iOS 13 / Android API 23): https://www.qt.io/blog/qt6-development-hosts-and-targets · Electron (macOS Ventura+ / Win10+ / Ubuntu 22.04 binaries): https://github.com/electron/electron
12. Magia RPM — Chromium 124 يربط GLIBC_2.35 فعليًا (دليل على وجوب قياس الرموز): https://www.rpmfind.net/linux/RPM/mageia/9/x86_64/media/tainted/updates/chromium-browser-stable-124.0.6367.207-1.mga9.tainted.x86_64.html

> **إفصاح منهجي:** جميع أرقام "الحد الأدنى" في هذا المستند مستمدة من الوثائق العامة أعلاه أو مقترحة صراحةً كأهداف `PROPOSED`. لم تُنفذ بعد عمليات بناء/اختبار فعلية (لا توجد قاعدة كود Ultra بعد)، لذا **لا يُعلن أي رقم كحد أدنى نهائي** قبل استيفاء ما في 6.4 و8.4. عند التعارض بين هذا المستند ونتيجة قياس فعلي، القياس هو المرجع.
