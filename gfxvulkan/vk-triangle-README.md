# vk-triangle — برهان Vulkan حقيقي في Ultra (توثيق 2026-11-27)

**الغرض**: إثبات أن Ultra تستطيع تكوين `VkInstance` → `VkPhysicalDevice` → `VkDevice` →
طابور رسوميات → تسليم عمل فعلي (`vkQueueSubmit` + `vkWaitForFences`) — بلا GLFW/SDL،
بلا Dawn، بلا طبقة خارجية.

**المرمّزات**: `gfxvulkan/shaders/triangle.vert` / `triangle.frag` → SPIR-V
(`*.vert.spv` / `*.frag.spv`) → مضمّنة كـ `triangle.vert.spv`/`triangle.frag.spv` ثم كـ
`triangle_spv.hpp` (uint32_t arrays — لا قراءة ملفات في وقت التشغيل).
`triangle.frag` أخضر #50D1C5 قطريًا على خلفية #0B1020.

**البرامج**:
- `gfxvulkan_tests` — offscreen: lavapipe، جهاز + طابور + إطار 1 + إعادة قراءة (15 فحصًا).
- `vulkan_demo` — swapchain حقيقي على X11: **90 إطارًا** مُشغّلة كاملة (rرسالة image acquire + present + fence).
  اللقطة المؤرشفة: `docs/assets/vk-triangle-xvfb.png` (Xvfb — لا GPU مادي).

**البيئة**: Debian 13، lavapipe (`lvp_icd.json`) — كل ما سبق على هذا المضيف فقط.
لا Vulkan على GPU حقيقي حتى الآن — لا SUPPORTED لذلك.

**حدود صادقة**:
- لا تفاعل مع جلسة مستخدم حقيقية (تكبير/إغلاق حقيقي) — الاختبارات تحت Xvfb/headless.
- الدمج مع UCL يتم عبر `ucl_backend_selector` (dawn-vulkan تم اختياره على هذا المضيف) —
  لكن **Dawn نفسه غير مضمّن**؛ المسار الحالي هو gfxvulkan_ultra المباشر/lavapipe.
- لا XCB/Xlib swapchain على Wayland بعد (Wayland backend في UPAL غير مربوط بـ Vulkan هنا).

**إعادة الإنتاج**:
```bash
python3 tools/uboot/uboot.py build vulkan_demo && ./build/vulkan_demo --frames 90
# يعرض النافذة عبر X11/Xvfb ويكتب اللقطة الممررة عبر --screenshot (اختياري)
```
