# التكامل: UPAL + gfxvulkan + Application windowed (Phases 2/3/6)

> مرجع تنفيذي لما بُني وشُغّل فعليًا في 2026-11-27. لا يخلط المنفَّذ بالمخطَّط.

## المعمارية المنجزة

```
┌──────────────────────────── X11 (libX11) ────────────────────────────┐
│  upal_ultra  ─ نافذة حقيقية (XCreateWindow) + WM_DELETE + أحداث       │
│                 Resize/Expose/KeyPress/Mouse + Present/Readback RGB24 │
└───────┬──────────────────────────────────────────────────┬───────────┘
        │ IAppWindow (core/include/ultra/app_window.hpp)   │ XGetXCBConnection
        ▼                                                  ▼
┌─ ultra_core (Application windowed) ─┐        ┌─ gfxvulkan_ultra ───────────────┐
│ opts.windowed + window_factory      │        │ VulkanDevice (lavapipe/GPU)     │
│ SetFrameCallback(frame, delta_s)    │        │ VulkanOffscreenRenderer (tests) │
│ مضخة إطارات داخل EventLoop          │        │ VulkanSwapchainRenderer (XCB)   │
│ kClose → loop.Quit → تدقيق تسريبات  │        │ مثلث RGB حقيقي + push constants │
└─────────────────────────────────────┘        └─────────────────────────────────┘
```

## المكوّنات والأدلة

| وحدة | الملفات | الإثبات |
|---|---|---|
| `upal_ultra` | `upal/src/x11_window.cpp`, `upal/include/.../upal.hpp` | `upal/tests/upal_tests.cpp` — 20/20 PASS تحت Xvfb (window حقيقي، blit=present، readback بكسل-بكسل tolerance≤8، حقن WM_DELETE/resize/key عبر XSendEvent، WaitEvent بلا حظر، رفض صورة أكبر من النافذة) |
| `gfxvulkan_ultra` | `gfxvulkan/src/vulkan_device.cpp`, SPIR-V مضمّن (`triangle_spv.hpp`، مولّد بـ glslangValidator + spirv-val) | `gfxvulkan/tests/gfxvulkan_tests.cpp` — 14/14 PASS (جهاز llvmpipe 1.4.305، مثلث 760 بكسل، التدوير يغيّر الصورة 3141 بايت مختلف، زاوية صحيحة تبقي الزاوية الClear) |
| swapchain حي | `apps/vulkan-demo/` | 90 إطارًا على نافذة X11 480×320؛ لقطة مؤرشفة `docs/assets/vk-triangle-xvfb.png` |
| App Runtime windowed | `core/src/application.cpp` + `upal/include/ultra/upal/upal_window_adapter.hpp` + `apps/ultra-app-demo/` | 45 إطارًا؛ `kClose` يُوقف الحلقة؛ تدقيق ذاكرة ختامي (exit=2 عند أي تسريب — عمل أثناء التطوير حين التقط إطار `Framebuffer` حيًا على المكدس) |

## حدود صادقة

- **X11 فقط.** Wayland غير منفّذ. Windows/macOS غير منفذين. (B9 في blockers)
- UPAL **لا** يقدّم تعريض حتى vsync تلقائيًا: الربح البسيط (XPutImage) متزامن مع XFlush فقط؛
  vulkan_demo يستخدم FIFO/MAILBOX حسب الـ swapchain (MAILBOX عند توفره — lavapipe يقدمه).
- PresentRGB24 يدعم depth 24 و32 فقط؛ أعماق أخرى → فشل صريح مسجّل (لا مسار صامت).
- لا دعم DPI/IME/multiclick/scroll — الـ أحداث أساسية فقط.
- `vulkan_demo` يُنهي نفسه بعد `ULTRA_VULKAN_FRAMES` (افتراضي 90) أو عند إغلاق النافذة.
- IAppWindow واجهة مقصودة بحدود دنيا — لا تُرفع لتغطي X11 بالكامل؛ أي backend جديد ينفذها.

## قرارات تصميمية مؤرشفة

- **UPAL بلا اعتمادية X11 في الواجهة** — النواة لا ترى X11؛ `IAppWindow` في core تلغي حلقة
  الاعتماديات (core ← upal). Adapter (`UpalWindowAdapter`) يربط الاتجاه الصحيح.
- **SPIR-V مُضمّن** (مولّد مرة واحدة، committed) — بناء المنتج لا يطلب glslang؛ التوليد مهمة
  prep منعزلة كما تفرضه قواعد الجولة.
- **قراءة البكسلات في الاختبارات عبر XGetImage/UPAL** — تحقق من ما هو معروض فعليًا، لا من نية الرسم.
