# ربط Blink مع UPAL وUltraGFX — تصميم دورة العرض والتفاعل

## دورة حياة صفحة واحدة (التسلسل الزمني)

```
UltraApplication::Run()
  └─ EventLoop::Run()
       ├─ Window = upal::CreateWindow({title, w, h})
       ├─ IRuntime* rt = blink::CreateRuntime(cfg)
       ├─ rt->LoadURL("file:///apps/hello-html/index.html", &err)
       │     └─ Blink: SetDocumentUrl → DocumentParser → DOMContentLoaded → events
       ├─ rt->SetFrameReadyCallback(OnFrame, &framesink)   // RGB24 frames
       ├─ for each UPAL event (Window::WaitEvent):
       │     kResize  → rt->Resize(w,h)  → Blink LocalFrame::Resize + Layout + InkVisualOverflow
       │     kExpose  → rt->Invalidate() → إعادة إنتاج RGB24
       │     kKeyPress/kMouse* → rt->DispatchInputEvent(...) → blink::WebInputEvent
       │     kClose   → rt->Close() → Page::Close → LocalFrame detach → Isolate dispose
       ├─ framesink(rgb24, stride, w, h) → Window->PresentRGB24(...)  // أو Vulkan swapchain لاحقًا
       └─ SetMicrotaskHook([] { return ctx->PumpMicrotasks(1024); })   // الموجود في ultra/core
```

## 1) Native Window
- UPAL تملك النافذة (X11 اليوم؛ Wayland جاهز headless). لا تنشئ Blink نافذة.
- `WindowConfig{ width=1100, height=760, resizable=true }` لتطبيق hello-html.

## 2) Surface initialization
- المسار الافتراضي L2: **CPU raster**: Blink/Skia software raster → مخزن RGB24 → `PresentRGB24`.
  لا حاجة لـ OpenGL/Vulkan → لا ANGLE/SwiftShader → أقل اعتماديات ممكنة.
- مسار اختياري لاحق: `NativeDisplay()` + VK_KHR_xcb_surface (Vulkan) مع Skia Ganesh فوق Vulkan — يُقيَّم بعد L2، ليس قبله.

## 3) Graphics context
- لا "graphics context" بالمعنى GL في المسار الافتراضي — Skia raster فقط (software).
- UltraGFX يبقى للعناصر الأصلية (قوائم/أزرار خارطة النافذة) إن استُخدمت داخل التطبيق الأصلي المضيف — **لا** داخل منطقة صفحة الويب.

## 4) Frame scheduling
- ربط `requestAnimationFrame` بـ: UPAL display-refresh — حالياً عبر `SetMicrotaskHook` + `EventLoop::PostDelayed` — فاصل 16ms افتراضي. عند توفر إطار (Vulkan swapchain)، يُربط rAF بـ vblank.
- Blink يجدول style/layout/paint على BackgroundScheduler داخل العملية — قرار موثق: نستخدم **main thread في v8::MicrotasksScope وعقد مهام Blink مبسط**؛ إن رفض Blink الـ single-threaded scheduler في gn args، يُقبل `blink::scheduler` بخيوطه كما هي (main thread tags إلزامية لتوازي الـ binding مع V8) — يُثبت بالبناء.

## 5) Paint & Compositing
- Blink يرسم إلى `cc::PaintRecord` → Skia raster → CPU bitmap → RGB24 → PresentRGB24.
- Compositing الكامل (compositor thread, cc, threaded animation): **ليس في L2**؛ يُضاف بعد L3 (يربط rAF بسلاسة حقيقي).

## 6) Resize handling
- kResize → `rt->Resize(w,h)`: LocalFrame View size ← LayoutSize ← `ChromeClient::Resize` → `Document::ViewportSizeChanged` → layout → paint → FrameReady.
- اختبار: تغيير الحجم أثناء وجود فواصل أسطر وflexbox — يُتحقق بصريًا + بقيود reflow contour (ASan نظيف).

## 7/8/9/10) Input — Keyboard / Pointer / Scroll
- ترجمة UPAL `Event::kKeyPress` → `WebKeyboardEvent` (keysym→windowsKeyCode مبدئي؛ UTF-8 text يدخل كـ `insertText`).
- `MousePress/Release/Move` → `WebMouseEvent` (x/y، button).
- عجلة الفأرة/التمرير: UPAL حالياً لا يعرض kWheel — **فجوة معروفة في UPAL**؛ يجب إضافة kWheel لـ UPAL (حقل جديد متوافق — additive) أو تقريب role بعجلة عبر keysym عالي/منخفض؛ يُسجَّل في التقرير كعمل إلزامي لـ L3 (تمرير).

## 11) Text rendering
- Map بلا تغيير: blink::FontCache → FreeType + HarfBuzz → Skia TextBlob. النصوص العربية تتشكل عبر HarfBuzz (إلزامي). الخط الافتراضي للصفحة: Cairo/Noto — مثبتة على النظام؟ يُسجَّل ما يتوفر على المضيف؛ hello-html يستخدم `font-family: "Noto Naskh Arabic", "DejaVu Sans", sans-serif`.

## 12) Font loading
- FreeType system fonts (fontconfig على Linux) — Blink يجدها عبر Skia fontmgr. `@font-face` وwoff2 يعملان بمجرد توفر الملف محليًا (file:// في L2).

## 13) Image rendering
- Skia يحمل الصور؛ Blink يحلّل file:// عبر ResourceFetcher (ملف محلي — لا شبكة).

## 14) Window shutdown
- kClose → rt->Close(): EventLoop microtask drain → Page::Close → frame detach → V8 Isolate dispose → delete runtime. التحقق: عداد MemoryLedger لا يتسرب؛ ASan نظيف؛ لا أحداث بعد الإغلاق.

## 15) انقسام Linux/Wayland/X11
- L2 يُثبت على X11 (Xvfb)؛ Wayland يجب أن يعمل headless كما في UPAL — يُسجَّل عند أول تشغيل فعلي.

## ملاحظات صريحة (قيوداً معروفة الآن)
- لا Hardware-accelerated compositing في L2.
- لا Zoom ولا HiDPI scaling في L2.
- لا Popup/context-menu/devtools في L2.
- تمرير العجلة يتطلب امتداد UPAL أولًا (مذكور أعلاه).
