# طبقة توافق Android (Android Compatibility Layer) — التصميم العملي

**التاريخ:** 2026-11-27

## 1. الواقع المفروض
- minSdk مقترح = API 29. compileSdk/targetSdk = الأحدث المستقر.
- Vulkan: API 29+ منصة توفره غالبًا لكنه **غير مضمون** حتى على API 33 (CDD: SHOULD وليست MUST لجهاز عام). لذلك: UCL يكشف Vulkan + الميزات السبع قبل أي قرار WebGPU؛ الغائب ⇒ ANGLE-GLES.
- NDK: يُبنى بـ NDK r27+؛ `static_library libc++_static`؛ `ANDROID_PLATFORM=android-29`؛ لا اعتماد على libc++ الـ dynamic أبدًا.

## 2. مصفوفة القدرات حسب API
| القدرة | الحد | التعامل على MSV (29) |
|---|---|---|
| Vulkan 1.1 loader | منصة 29 | موجود غالبًا؛ يُكشف ولا يُفترض؛ VK_KHR_maintenance1 يغطي Vulkan 1.0 عند الحاجة |
| OpenGL ES 3.0 | 18+ | مضمونة تقريبًا → ANGLE-GLES الأساسي |
| OpenGL ES 3.1 | 21+ | كذلك (الحوسبة)؛ تُكتشف عبر PFN فعليًا |
| AHardwareBuffer | 26+ | موجود؛ يُستخدم لمسار zero-copy WebGPU→ASurface |
| AAudio | 26+ | الصوت المنخفض الكمون؛ OpenSL ES مهمل — لا يُستخدم |
| Scoped Storage | 29 (opt-in) / 30 (إلزامي) | `requestLegacyExternalStorage` ممنوع على 30+؛ مسار SAF دائمًا كـ fallback |
| MediaCodec | 16+ (غير متجانس) | HW decode يُكشف بـ MediaCodecList للكوديك المطلوب؛ fallback SW |
| NNAPI | 27 بنية / 29 عمليًا | لا تُستعمل قسريًا؛ تحسين اختياري |
| Dynamic feature modules (Play) | 21+ | Ultra Lite كـ feature module اختياري مستقبلًا |

## 3. API Compatibility Layer — الشكل داخل الكود
```
ultra/src/android/
  ucl_android.cpp        // ربط UCL بـ Build.VERSION.SDK_INT + feature flags
  vulkan_native.cpp      // AHardwareBuffer + Vulkan device
  gles_path.cpp          // EGL + GLES3 context دائمًا (المسار الذهبي)
  mediacodec_probe.cpp   // فحص الكوديكات الفعلي (لا افتراض)
  storage_saf.cpp        // SAF fallback للوصول للملفات
  audio_aaudio.cpp       // AAudio؛ fallback إلى AudioTrack
```
كل وحدة تُبنى بحد أدنى API 29 وتستدعي UCL؛ لا وحدة تفحص SDK_INT مباشرة.

## 4. قواعد التنفيذ
1. **لا API > 29 بلا حارس UCL** — يُمنع بقاعدة lint مشابهة لـ desktop.
2. **Vulkan: صفر افتراضات** — أي جهاز بلا Vulkan يعمل بالكامل بـ GLES (قد لا يحصل WebGPU فقط).
3. تثبيت targetSdk عند الأحدث لكن السلوك الجديد (مثل تغيّر التخزين) يُختبر على API 29 و34 معًا في المختبر.
4. حجم APK: ABI splits (arm64-v8a الكامل / x86_64)؛ **لا** universal fat APK افتراضيًا.
5. الأجهزة 32بت (armeabi-v7a): مرفوضة؛ Play يوزع arm64 افتراضًا (2026).

## 5. اختبار المختبر المخصص لـ Android
- API 29 بدون Vulkan (ROM قديمة/معطلة) ⇒ UCL ينزل لـ GLES — صف Matrix A02.
- API 29 بـ Vulkan 1.1 لكن بلا ميزات Dawn (driver قديم) ⇒ WebGPU unavailable، WebGL يعمل — صف جديد A03b.
- API 33/34/35 كاملة — A03/A04/A05.