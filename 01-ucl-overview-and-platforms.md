# Ultra Framework — برنامج التوافق الرجعي والأمامي (Backward & Forward Compatibility)
## Ultra Compatibility Layer (UCL) + استراتيجية الدعم متعدد المنصات والإصدارات

**الإصدار:** 1.0 (وثيقة التصميم والسياسة) — **التاريخ:** 2026-11-27
**الحالة:** تصميم مقترح — كل رقم حد أدنى وارد هنا هو **هدف مقترح (Proposed Target)** وليس التزاماً رسمياً حتى اكتمال تدقيق الاعتماديات (القسم 6) ومصفوفة الاختبار (القسم 8). أي منصة لم تُختبر تُعلَن **NOT TESTED** وليست "مدعومة".

---

## 0. ملخص تنفيذي

الهدف: تشغيل تطبيقات Ultra على أكبر عدد ممكن من الأجهزة القديمة والحديثة مع الحفاظ على خفة المحرك والأداء والأمان واستقرار الأنظمة القديمة.

**الحقائق الحاكمة المستمدة من الواقع (مرجعية، وليست مخترعة):**

| المكوّن | الواقع الموثّق (أواخر 2026) |
|---|---|
| Chromium/Chrome (Windows) | يتطلب Windows 10+ على معالجات x86 بمعمارية SSE3؛ Windows on ARM يتطلب **Windows 11+**؛ دعم Windows 7/8/8.1 انتهى عند Chrome 109 (يناير 2023). Windows 10 انتهى دعمه من Microsoft في أكتوبر 2025 لكن Chrome لم يجدول إيقافه بعد. [مصدر](https://support.google.com/chrome/a/answer/7100626?hl=en) |
| Chromium (macOS) | Chrome يتطلب حالياً **macOS 13 Ventura+**. [مصدر](https://support.google.com/chrome/a/answer/7100626?hl=en) |
| Chromium (Linux) | Chrome رسمي: **Ubuntu 18.04+ / Debian 10+ / openSUSE 15.5+ / Fedora 39+**، 64بت، SSE3. حد glibc المُعلن تاريخياً كان 2.19 (Chrome ~95)، وبُنىً أحدث من Chromium تُبنى الآن على Ubuntu 22.04 (glibc 2.35). [1](https://support.google.com/chrome/a/answer/7100626?hl=en) · [2](https://issues.chromium.org/issues/40198073) · [3](https://browserdevelopers.com/blog/how-to-build-chromium-from-source) |
| Chrome (Android) | منذ Chrome 139 (أغسطس 2025) يتطلب **Android 10 (API 29)+**؛ Chrome 138 كان الأخير لـ Android 8/9. [1](https://www.livemint.com/technology/tech-news/google-to-stop-chrome-updates-for-older-android-versions-should-you-be-worried-android-8-android-9-android-10-11750999831011.html) · [2](https://support.google.com/chrome/a/answer/7100626?hl=en) |
| Chrome (iOS) | منذ Chrome 138 (منتصف 2025) يتطلب **iOS 17 / iPadOS 17**. [1](https://www.idownloadblog.com/2025/06/09/google-chrome-iphone-support-older-models-removed/) · [2](https://support.google.com/chrome/a/answer/7100626?hl=en) |
| Skia | يتطلب مترجماً يدعم **C++20** فعلياً (GCC 11 كحد أدنى معتمد منذ أكتوبر 2025). [مصدر](https://issues.skia.org/issues/311238827) |
| Chromium/V8 | C++20 مسموح رسمياً منذ 2023؛ C++23 "Initially Supported" منذ يناير 2026. [1](https://chromium.googlesource.com/chromium/src/+/main/styleguide/c++/c++-features.md) · [2](https://groups.google.com/a/chromium.org/g/chromium-dev/c/qjveLqape0I) |
| Dawn (WebGPU) | يتطلب **Vulkan 1.1** (أو 1.0 + `VK_KHR_maintenance1`) مع ميزات `depthBiasClamp`، `fragmentStoresAndAtomics`، `fullDrawIndexUint32`، `textureCompressionBC` أو (ETC+ASTC)؛ أو **D3D12 عند FL 11.0/11.1 مع Resource Binding Tier 2**. [مصدر](https://dawn.googlesource.com/dawn/+show/refs/heads/chromium/7218/docs/support.md) |
| ANGLE | ES 2.0 مكتمل على D3D9/D3D11/GL/GLES/Vulkan/Metal؛ ES 3.0 مكتمل على D3D11/GL/Vulkan/Metal (وليس D3D9)؛ ES 3.1 على D3D11(غير مكتمل)/GL/Vulkan/GLES؛ Metal يدعم ES 2.0/3.0 فقط. [مصدر](https://chromium.googlesource.com/angle/angle/+/master/README.md) |
| Android + Vulkan | دعم المنصة حسب مستوى API: 1.0.3 من API 24، **1.1 من API 29**، 1.3 من API 33. Vulkan 1.1 **مطلوب** للأجهزة 64بت الجديدة منذ Android 10 (CDD / 2022 Baseline) لكنه ليس إلزامياً لكل الأجهزة → **لا تفترض توفر Vulkan**. [مصدر](https://developer.android.com/games/develop/vulkan/native-engine-support) |
| Metal | Metal 2 (iOS 11+ / A11+)، Metal 3 (عائلة Apple7: A14/M1 وما بعدها، macOS 13+ لأجهزة M1)، Metal 4 (iOS/macOS 26، Apple7+). NVIDIA Kepler انتهى عند macOS 11. [1](https://en.wikipedia.org/wiki/Metal_(API)) · [2](https://developer-mdn.apple.com/metal/Metal-Feature-Set-Tables.pdf) |
| سوابق الصناعة | Qt 6: Windows 10 1809+ / macOS 10.14+ / iOS 13+ / Android API 23+. Electron 28: macOS Catalina+ / Windows 10+ / Linux مبني على Ubuntu 20.04. Electron الحالي: macOS Ventura+ / Windows 10+ / ثنائي Linux مبني على Ubuntu 22.04. [1](https://www.qt.io/blog/qt6-development-hosts-and-targets) · [2](https://github.com/electron/electron) |

**الاستنتاج الاستراتيجي:** لا يمكن لـ Ultra (المبني على Blink/V8/Skia) أن يدعم "أي شيء"؛ يمكن أن يدعم **كل ما تدعمه الاعتماديات upstream فعلياً**، مع طبقة تصحيح أخطاء (UCL) تعزل كل ما هو أدنى من ذلك أو خلف أعلام ميزات. كل رقم في هذا المستند قابل للتحقق آلياً (القسم 6.4 و10).

---

## 1. مبادئ حاكمة (غير قابلة للتفاوض)

1. **Feature Detection > Version Sniffing.** لا يُتخذ أي قرار رسومي/وظيفي بناءً على رقم إصدار نظام التشغيل وحده؛ يُبنى على قدرات فعلية تُقاس وقت التشغيل (القسم 4).
2. **Graceful Degradation.** عند غياب قدرة حديثة: تُعطَّل الميزة وحدها، ويستمر التطبيق في العمل بمسار بديل (Fallback Ladder). لا يُسمح بتعطل كامل بسبب ميزة اختيارية.
3. **عزل الإصدارات الحديثة عن القديمة** عبر `FeatureGuard` وأعلام بناء (`UCL_ENABLE_*`) — الميزات الحديثة تُجمَّع/تُحمَّل شرطياً ولا تُستدعى على أنظمة لا تدعمها.
4. **لا رفع للحد الأدنى بسبب اعتماد واحد** قبل دراسة بديليه: (أ) فرع/إصدار أقدم متوافق، (ب) بدائل المسار (ANGLE بدلاً من Dawn، OpenGL بدلاً من Vulkan، WARP/llvmpipe كمسار برمجي). كل قرار يُوثّق في سجل القرارات (ADR).
5. **لا أرقام مخترعة.** أي حد أدنى غير متحقق منه آلياً يُصنَّف `PROPOSED` ثم `VERIFIED` بعد: تدقيق ELF/PE/Mach-O، بناء فعلي على sysroot قديم، واختبار فعلي في مختبر. غير ذلك = `NOT TESTED`.
6. **الأداء والأمان أولاً.** دعم أنظمة قديمة لا يبرر إيقاف تصحيحات الأمان؛ فروع Legacy تحصل على **إصلاحات حرجة أمنية فقط** ولوقت محدد (Time-boxed).
7. **خفة المحرك.** UCL نفسه ≤ بضع مئات KB؛ الفحوصات مرة واحدة عند الإقلاع وتُخزَّن النتائج مؤقتاً (cached capability snapshot).
8. **الشفافية.** كل نسخة Ultra تُصدر معها تقرير توافق (`compatibility-report.json`) يوضح لكل منصة: المدعومة/المؤهلة/NOT TESTED/غير المدعومة.

---

## 2. المشهد لكل منصة (تحليل واعٍ للواقع)

### 2.1 Windows

**الواقع:**
- Intel/AMD x64: حد تشغيلي واقعي حالي = **Windows 10** (يتطلب SSE3). دعم Win7/8/8.1 انتهى في Chrome 109 ولا توجد تصحيحات أمنية upstream منذ يناير 2023.
- Windows on ARM64: Chrome/Electron يتطلبان **Windows 11+** (بناء ARM64 أصيل) — نقبل هذا كحقيقة اعتماديات.
- بناء Chromium (وقت التطوير) يتطلب Windows 10/11 + Visual Studio 2026 (18.0+) + Windows 11 SDK؛ أما وقت التشغيل فيمكن أن يكون أدنى من ذلك شرط اجتياز الاختبار.
- Windows 10 انتهى دعمه من Microsoft (أكتوبر 2025) ⇒ يجب أن تكون Windows 11 الهدف الموصى به، مع بقاء Windows 10 كهدف MSV ما دام Blink/Electron يدعمانه.

**القرار المقترح (Proposed):**

| البند | المقترح |
|---|---|
| MSV (x64) | Windows 10 1809 (build 17763) — يُتحقق منه بالبناء الفعلي |
| MSV (ARM64) | Windows 11 21H2+ (أصيل ARM64) |
| MSV المقترح للخادم | Windows Server 2016+ (x64) |
| موصى به | Windows 11 22H2+ |
| أحدث إصدار مختبر | يُملأ بعد المختبر (حالياً: **NOT TESTED**) |
| Legacy (دراسة فقط) | Windows 7 SP1 / 8.1 عبر فرع Chrome 109/Electron 23-era معزول — **SECURITY-LIMITED**، بلا ميزات حديثة، قرار تجاري/قانوني مطلوب قبل أي التزام |
| غير مدعوم | XP/Vista/Server 2008 وفما قبله |
| ميزات تتطلب الأحدث | WebGPU/Dawn يحتاج D3D12 FL 11.0/11.1 + RBT2 (معظم أجهزة Win10 الحديثة تحققه؛ بعض البطاقات القديمة/التكاملية لا) — وإلا ANGLE/D3D11 (FL 10.0+ للـ ES 3.0، FL 9.3/WARP للـ ES 2.0) |

**ملاحظات تنفيذية:** خط الأساس للبناء = clang-cl + Windows 10 SDK 10.0.19041+ مع `_WIN32_WINNT=0x0A00`؛ لا استخدام لواجهات Win11-only (مثل تصميم الشفافية الحديث) إلا خلف `UCL_Feature::Win11Acrylic` مع بديل صلب. ARM64EC للتوافق المختلط يُدرس لاحقاً.

### 2.2 macOS

**الواقع:**
- Chrome الحالي يتطلب **macOS 13 Ventura+**؛ تراجع تدريجياً من 10.13 → 10.15 → 11/12 → 13. Electron الحالي كذلك Ventura+.
- المعماريات: Intel (x86_64) و**Apple Silicon (arm64)**؛ التوزيع عبر **Universal 2 Binary** واحد.
- إصدارات Metal: Metal 1 (أساسي)، Metal 2 (iOS 11 / macOS 10.13+)، Metal 3 (Apple7: A14/M1+، على macOS 13+ لأجهزة M1)، Metal 4 (مع macOS/iOS 26). NVIDIA Kepler لا يدعم Metal 3+ ولا أعلى من macOS 11.
- أجهزة Intel القديمة التي لا تدعم Metal (أو OpenGL محذوف) = حالات حدّية تُعالج بمسار برمجي Skia (CPU).

**القرار المقترح (Proposed):**

| البند | المقترح |
|---|---|
| MSV (Intel + Apple Silicon) | **macOS 13 Ventura** (مواءمة Chrome/Electron الحاليين) |
| دراسة Legacy | macOS 12 Monterey ثم 11 Big Sur و10.15 Catalina كفرع LEGACY معزول (يتطلب تجميد فرع Blink قديم — عالي الكلفة، يُقرر في ADR-003) |
| موصى به | أحدث 3 إصدارات macOS (حالياً 14/15/26) |
| أحدث إصدار مختبر | **NOT TESTED** حتى المختبر |
| المعماريتان | Universal 2 (x86_64 + arm64)؛ لا 32بت إطلاقاً (أُلغي منذ 10.15) |
| توافق Metal | MSV: Metal 2 كحد أدنى مطلوب للمسار المتسارع؛ Metal 3 للميزات الحديثة (mesh shaders، MetalFX كامل)؛ fallback ‏= ANGLE-on-Metal (ES 2/3 فقط) ثم OpenGL 4.1 (مُهمل، Intel فقط) ثم Skia CPU |
| غير مدعوم | macOS < 10.15 (لا يوجد Blink حديث يعمل)؛ NVIDIA Kepler مع أي ميزات Metal 3 |

**ملاحظات:** استخدام `MACOSX_DEPLOYMENT_TARGET` مضبوط على MSV؛ كل API أحدث من MSV يُحمى بـ `@available`/`#ifdef __MAC_OS_X_VERSION_MAX_ALLOWED` مع بديل. توقيع وتشفير التطبيق (notarization) يتطلب macOS حديث على جهاز البناء — **لا يمنع تشغيل** على MSV.

### 2.3 Linux

**الواقع:**
- لا توجد "توزيعة Ultra". Chrome يدعم: Ubuntu 18.04+ / Debian 10+ / openSUSE 15.5+ / Fedora 39+ (64بت، SSE3). بناءات Chromium الحالية تُبنى على Ubuntu 22.04.
- حد glibc الفعلي يتبع **بناء المنتج** وليس النواة: بناء على Ubuntu 20.04 ⇒ `GLIBC_2.31`؛ بناء على 22.04 ⇒ `GLIBC_2.35`. بعض البناءات الحديثة شاهدت رموز `GLIBC_2.34/2.35` (مثال RPM Chromium 124). يجب قياس الحد الحقيقي بـ `objdump -T` / `.gnu.version_r` وليس التخمين.
- Linux sandbox في Chromium يتطلب kernel ‏3.0+ (عملياً 4.x+)؛ unprivileged user namespaces أو SUID sandbox مطلوبان.
- Wayland وX11 عبر طبقة **Ozone**؛ كلاهما هدف أساسي، Wayland هو الافتراضي على التوزيعات الحديثة.
- Mesa يوفر: OpenGL، و**lavapipe** (Vulkan برمجي)، و**Zink** (GL→Vulkan). خيارات البناء لـ "مكتبات نظام أقدم" = بناء على sysroot أقدم + روابط ثابتة حيثما أمكن.

**القرار المقترح (Proposed):**

| البند | المقترح |
|---|---|
| MSV (flavor `stable`) | **Ubuntu 20.04 / Debian 11** — glibc **2.31**، kernel **4.19+** تشغيلي (5.4 موصى به) |
| MSV (flavor `legacy`، اختياري) | glibc **2.28** (Rocky/Alma/RHEL 8) ببناء sysroot مستقل؛ دراسة لاحقة لـ 2.17 (CentOS 7) — **مرفوض مبدئياً** بسبب C++20/الاعتماديات الحديثة |
| المعماريات | x86_64 أساسي؛ arm64 (Debian/Ubuntu ARM64، Raspberry Pi 5 عبر حزم المجتمع)؛ no 32-bit |
| التوزيعات المختبَرة (هدف) | Ubuntu 20.04/22.04/24.04، Debian 11/12/13، Fedora 39–42، openSUSE 15.5/15.6، Arch، Rocky 8/9 |
| نظام العرض | X11 + Wayland (Ozone)؛ احتراز تلقائي لـ XWayland؛ `--ozone-platform=x11\|wayland\|auto` |
| الرسوميات | Vulkan (Mesa ≥ 22 موصى به) ← ANGLE D3D؟ لا (ويندوز فقط) ← ANGLE-on-Vulkan أو Desktop GL ← Skia CPU |
| kernel حقيقي | لا يُدعم رسميًا kernel ‏< 4.19؛ أي شيء أدنى = NOT TESTED |

**قاعدة غير مربوطة بتوزيعة:** ثنائية Ultra لا تُسمّي رموزًا أحدث من `glibc 2.31` في flavor stable؛ يُفرض ذلك بخطوة CI (`objdump`-scan) تمنع أي رمز `GLIBC_2.32+` في البناء المستقر. الحزم تُشحن tarball + AppImage + Flatpak + deb/rpm مبني على الـ sysroot نفسه.

### 2.4 Android

**الواقع:**
- Chrome 139+ يتطلب **Android 10 (API 29)**؛ Android 8/9 (API 26–28) انتهى دعمها في Chrome 138 (أغسطس 2025).
- Vulkan: متاح من API 24، لكنه **غير إلزامي للأجهزة**. Vulkan 1.1 مطلوب فقط للأجهزة 64بت الجديدة منذ Android 10 (CDD/2022 Baseline). ⇒ **يجب كشف Vulkan وقت التشغيل ولا يُفترض أبدًا.**
- اختلافات NDK: r25+ افتراضي C++17/20؛ استخدام NDK الحديث مع `minSdkVersion` أقدم ممكن لكن بعض رموز libc++ تتطلب مستويات أحدث — يُعالج ببناء static libc++ (الوضع الافتراضي).
- واجهات النظام: AHardwareBuffer، MediaCodec، الشبكات، السحب — كلها خلف طبقة قدرات.
- معماريات: **arm64-v8a** أساسي، **x86_64** للمحاكيات وChromeOS، `armeabi-v7a` = دراسة جدوى فقط (لا دعم رسمي).

**القرار المقترح (Proposed):**

| البند | المقترح |
|---|---|
| compileSdk / targetSdk | أحدث SDK مستقر (مستوى 36 حاليًا) |
| **minSdk (MSV)** | **API 29 (Android 10)** — مواءمة Chrome 139+ |
| Legacy branch | API 26–28 ممكن **فقط** بتجميد فرع Blink عند M138 مع سياسة SECURITY-LIMITED ووقت انتهاء معلن — يُقرر في ADR-004 |
| المعماريات | arm64-v8a (رسمي)، x86_64 (رسمي للمحاكي/ChromeOS)، armeabi-v7a (لا) |
| الرسوميات (الترتيب) | Dawn/Vulkan 1.1+ (مع الميزات المطلوبة) → ANGLE/GLES 3.0+ → ANGLE/GLES 2.0 → Skia CPU (منخفض الأداء، وضع حماية) |
| فحص القدرات | `vkEnumerateInstanceVersion` + استعلام ميزات Dawn؛ `feature flags` من PackageManager (`vulkan.level`, `vulkan.version`) كمؤشر أولي لا كقرار نهائي |
| NDK | r27+ للبناء؛ static libc++؛ `ANDROID_PLATFORM=android-29` |

### 2.5 iOS / iPadOS

**الواقع:**
- كل محركات iOS (عدا وضع DMA على iOS 17.4+ في الاتحاد الأوروبي) تعمل **فوق WebKit (WKWebView)** — لا يمكن شحن Blink أصيل للعامة على iOS. Ultra على iOS = WKWebView + طبقة Ultra الأصلية (Swift/Obj-C++) + Metal للرسوميات المخصصة.
- Chrome يتطلب حالياً **iOS 17+**. Apple تدعم عادة آخر 3 إصدارات بأدوات Xcode؛ الحد الأدنى العملي للبناء يتبع Xcode الجاري (لا يمكن البناء لـ iOS أقدم مما يسمح به الـ SDK قيد الاستخدام).
- المعماريات: **arm64** فقط (أجهزة A7+ حتى A19)؛ لا 32بت. iPadOS = نفس القاعدة مع مقاييس/مدخلات مختلفة.
- اختلافات Metal/UIKit: `@available` و`#if __IPHONE_OS_VERSION_MAX_ALLOWED` إلزاميان؛ أي واجهة أحدث من MSV لها بديل.

**القرار المقترح (Proposed):**

| البند | المقترح |
|---|---|
| **MSV** | **iOS 16 / iPadOS 16** (يشمل iPhone 8/X — iOS 17 أعلنت إنهاءها في Chrome، لكن Ultra ليس Chrome؛ يُتحقق بالبناء على Xcode الجاري — إن كان الـ SDK يمنع ذلك يُرفع إلى 17) |
| موصى به | iOS/iPadOS 17+ (وأحدث) |
| المعمارية | arm64، Universal (iPhone/iPad)، لا 32بت |
| WKWebView | يُكشف إصدار WebKit الفعلي وقت التشغيل (`[WKWebView new]` + خصائص) — **لا الاعتماد على رقم النظام** |
| Metal | عائلات GPU: `Apple3` كحد أدنى للمسار المتسارع؛ `Apple7` للميزات Metal 3/4 |
| غير مدعوم | أجهزة 32بت؛ أي iOS < 15؛ إصدارات iOS لا يوفرها Xcode الحالي كـ deployment target |

### 2.6 ملخص "الحد الأدنى المقترح" (Proposed — غير نهائي حتى اكتمال التدقيق)

| المنصة | MSV مقترح | موصى به | Legacy status | أحدث مختبر |
|---|---|---|---|---|
| Windows x64 | 10 1809 | Windows 11 22H2+ | Win7/8.1 = بحث فقط، SECURITY-LIMITED | NOT TESTED |
| Windows ARM64 | 11 21H2 | Windows 11 24H2+ | لا يوجد | NOT TESTED |
| macOS | 13 Ventura | آخر 3 إصدارات | 12/11/10.15 = دراسة ADR-003 | NOT TESTED |
| Linux stable | Ubuntu 20.04 (glibc 2.31) | Ubuntu 24.04 / Debian 12+ | Rocky 8 (glibc 2.28) flavor اختياري | NOT TESTED |
| Android | API 29 (Android 10) | API 34+ | API 26–28 = فرع مجمد + SECURITY-LIMITED | NOT TESTED |
| iOS/iPadOS | 16 (بشرط SDK) | 17+ | لا يوجد | NOT TESTED |

> **قاعدة ذهبية:** هذه الجدول يُعاد إعلانه في كل إصدار Ultra مع عمود "Verified/Not Tested"؛ أي تغيير MSV يتطلب ADR جديد + إشعار إيقاف دعم (Deprecation Notice) قبل **إصدارين كاملين**.

---

## 3. استراتيجية الفروع والقنوات (Branching)

```
main (Ultra latest, MSV الحالي)
├── release/stable (قناة مستقرة، كل 4 أسابيع)
├── release/legacy-win109      (Windows 7/8.1 — مجمد، أمني فقط، اختياري)
├── release/legacy-android138  (API 26–28 — مجمد، أمني فقط، اختياري)
└── release/legacy-glibc228    (RHEL8 — اختياري)
```

- كل `legacy-*` له **تاريخ انتهاء** علني وسياسة "critical security fixes only"؛ لا ميزات جديدة، لا دعم HTML/CSS جديد.
- لا يُنشأ فرع legacy جديد إلا بقرار ADR يبرر: حجم القاعدة المستخدمة، كلفة الصيانة، ومخاطر الأمان.
