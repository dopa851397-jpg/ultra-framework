# blink_ultra — أصغر مجموعة مكوّنات تسمح بأول صفحة ويب حقيقية (مع البنية الصحيحة)

المبدأ: لا نحذف ما هو ضروري "لتقليل الحجم". القائمة أدناه هي الحد الأدنى الهندسي
لصفحة HTML/CSS/JS تعمل (L2/L3) — تُوسّع تدريجيًا ولا تُقلّص.

| # | المكوّن | الموضع في الشجرة | دوره | لماذا لا يمكن الاستغناء عنه |
|---|---|---|---|---|
| 1 | **blink_core** | `third_party/blink/renderer/core` | DOM، HTML، CSS، StyleEngine، Layout، Paint، أحداث، XHR/Fetch للامتدادات | قلب المحرك — الصفحة لا توجد بدونه |
| 2 | **blink_platform** | `third_party/blink/renderer/platform` | Fonts/Text (HarfBuzz+FreeType)، Images decoders، Time، Network primitives للـ Web platform، blob | كل واجهات المنصة التي يلمسها Blink |
| 3 | **blink_bindings** | `third_party/blink/renderer/bindings` | WebIDL → C++ (مولّد آليًا: bindings_generated) + V8 bindings | DOM بدون هذه الرابطة = لا يُرى من JavaScript |
| 4 | **wtf** | `third_party/blink/renderer/platform/wtf` | المكتبة الأساسية لبلينك (Ptr, Vector, String…) | لا شيء يُترجم بدونه |
| 5 | **V8 16.0.137** | `v8/` (monolith، نفس commit البين) | Isolate/Contexts/GC/JIT | المحرك — انظر `blink-build-lock.json` |
| 6 | **PartitionAlloc** | `base/allocator/partition_allocator` (in-tree) | مخصّص الذاكرة المعتمد في Chromium Blink | خلط مخصّصين عبر الحد = أخطاء صعبة التشخيص |
| 7 | **base** | `base/` (in-tree) | Strings/paths/logging/task runners (Blink يعتمد على base) | إلزامي لأي وحدة Chromium |
| 8 | **Skia** | `third_party/skia @61778dec` | Raster للـ display items (Blink يستهلكه مباشرة عبر `cc/paint` أو canvas) | Blink Paint لا يملك بديلًا raster داخل الشجرة |
| 9 | **ICU** | `third_party/icu @d3c612f4` (نفس البين في V8 وChromium) | Unicode/locale/encoding للنصوص | النصوص العربية/الإنجليزية تتطلب ICU |
| 10 | **HarfBuzz** | `third_party/harfbuzz/src @c8f3caa9` | تشكيل النصوص (العربية إلزامية) | render Arabic بلا shaping = خاطئ |
| 11 | **FreeType** | `third_party/freetype/src @6065d6a4` | تحميل/Raster الخطوط | لا خطوط بدونه |
| 12 | **woff2** | `third_party/woff2` (in-tree في الشجرة) | WebFonts بتنسيق woff2 | بدونها fonts غير مدعومة تفشل صامتة |
| 13 | **libpng / libjpeg_turbo / libwebp / (AVIF)** | `third_party/libpng`, `libjpeg_turbo @640f254a`, `libwebp @68dd1c30`, `libgav1` | صور الصفحة (PNG/JPEG/WebP) | صفحات الويب الواقعية تستخدم هذه |
| 14 | **libxml/libxslt (HarfBuzz deps/blink?)** | انظر `third_party/` في الشجرة | (إن طلبته bindings/XSLT — ملاحظة: Blink لا يحتاجها للعرض الأساسي) | يُقرر عند gn gen فعلي |
| 15 | **zlib** | in-tree | ضغط | موارد |
| 16 | **ANGLE / SwiftShader / Dawn** — **لا** | — | رسوميات عبر GL/Vulkan | غير ملائمة لمسار UPAL/UltraGFX الحالي — قرار موثق: نعرض CPU raster أولًا (Skia software)؛ يمكن إضافة GL لاحقًا خلف UPAL surfaces |
| 17 | **content/** (level واحد فوق Blink) | `content/` (in-tree) | **اختياري:** إذا ثبُت أن LocalFrame/Page وحده غير كافٍ لدورة حياة frame (load callbacks, provisional loads) — يُقيَّم في أول بناء فعلي، ولا يُضاف إلا بدليل موثق (التكلفة: IPC/mojo). القرار الافتراضي: **لا content** — نستخدم `blink::LocalFrame`/`LocalFrameClient` مخصصًا | أصغر مسار حقيقي |
| 18 | **mojo** — فقط إذا (17) | — | IPC داخل العملية؟ لا — mojo للعمليات المتعددة | يُستبعد مع (17) |
| 19 | **build/buildtools** | in-tree + CIPD | GN/Ninja وقت البناء فقط | لا يصل تطبيقات النهائي |
| 20 | **gn/ninja/depot_tools** | مضيف البناء فقط | Engine Build Pipeline | يجب ألّا تظهر في أي SDK أو تطبيق |
| 21 | **devtools/inspector** — **لا في L2** | — | تصحيح | يُضاف لاحقًا خلف flag |
| 22 | **webrtc/ffmpeg** — **لا في L2** | — | — | غير ضرورية لصفحات L2/L3 |
| 23 | **dav1d/libaom/libvpx** — **لا في L2** | — | فيديو | مرحلة لاحقة (L4+) |

## التحقق من الاتساق بين البينّات (قبل أي بناء)

- V8: `3cf8db6c` — **مطابق حرفيًا** لما يثبّته Chromium @44de5024 في DEPS الجذر ✔
- ICU: `d3c612f4` — **نفس البين** في V8 DEPS وChromium DEPS ✔ (ميزة غير مقصودة من تقاطع V8 16.0.0 ورئيسه)
- Skia: `61778dec` — من DEPS الجذر (لا نظير له في V8 — إلزامي لبناء Blink) ✔
- libc++ الجذر Chromium: `94b3fb7c` ≠ libcxx داخل V8 DEPS `3630ae89` — **فرق متوقع وآمن**: عند بناء Blink داخل الشجرة يُستخدم بين الجذر؛ عند بناء V8 standalone يُستخدم بين V8. القاعدة: **لا خلط عبر الحدود** — النواة (Blink+V8 في الشجرة) تُبنى بأعلام الشجرة كلها مرة واحدة.
- partition_alloc: in-tree (لا بين منفصل) ✔
- Toolchain: clang hermetic `llvmorg-24-init-22088-g7ba4f04e-3` + lld — نفسه لـ V8 وللشجرة كاملة ✔

كل البينّات في `../tools/engine/blink-build-lock.json` مع sha256 للـ GCS objects.
