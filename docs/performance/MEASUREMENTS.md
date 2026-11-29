# Ultra Framework — القياسات الحقيقية (MEASUREMENTS)

> **لا أرقام مُختلقة.** كل رقم في هذا الملف خرج من `apps/ultra-bench` على **هذه الآلة بالذات**:
> Intel Xeon @ 2.60 GHz · نواتان · 1,982 MB RAM · Linux (glibc 2.41) · GCC (release `-O2`) ·
> QuickJS 2024-01-13 · ICU 78.2 (icudtl.dat من my-web-renderer) · UltraGFX برمجي ·
> lavapipe (llvmpipe LLVM 19.1.7, Vulkan 1.4.305 على CPU).
> **هذه ليست مقارنة بمنافسين ولا «أداء المنتج عالميًا» — إنها خط أساس موثّق لإعادة القياس.**

## إعادة الإنتاج

```bash
python3 tools/uboot/uboot.py build ultra_bench
./build/ultra_bench/ultra_bench        # JSON lines على stdout
```

## النتيجة المُسجَّلة (2026-11-27)

| metric | value | الوحدة | المعنى |
|---|---|---|---|
| js_fib25_quickjs | 18.0 | ms | fib(25) في QuickJS (أفضل من 3 جولات) |
| js_small_script_x10000 | 200.0 | ms | 10,000 تقييم لسكريبت قصير (حلقة 100 تكرار + جمع) |
| icu_format_ar_x10000 | 4.0 | ms | 10,000 تنسيق `1234567.891` بأرقام عربية (`ar@numbers=arab`) — **تحقق end-to-end من ICU data المحملة** |
| gfx_frame_800x600_x60 | 55.0 | ms | 60 إطارًا (gradient + circle + نص 5x7) زمنًا كليًا |
| gfx_frame_800x600_avg | 0.917 | ms/frame | متوسط إطار UltraGFX |
| gfx_frame_800x600_fps_equiv | 1091 | frames/s | مكافئ نظري (وليس ادعاء إنتاج بمعدل 1090 fps على شاشة) |
| vk_lavapipe_offscreen_128px_x120 | 19.0 | ms | 120 إطار Vulkan offscreen (مثلث) على lavapipe |
| vk_lavapipe_avg_frame | 0.158 | ms/frame | متوسط إطار lavapipe offscreen 128×128 |

## بيئة القياس مقابل ما **ليس** صالحًا فيه

- الأرقام أعلاه تعكس **CPU ضعيفًا نواتين** مع Vulkan بالكامل على المعالج (لا GPU حقيقي هنا).
  على أي جهاز ب GPU حقيقي ستختلف أرقام Vulkan جذريًا — ولا يُدَّعى العكس.
- `gfx_frame_*` يقيس UltraGFX البرمجي فقط؛ لا علاقة له بـ Vulkan/Skia.
- زمن بدء العملية، الذاكرة العاملة (RSS)، واستهلاك الطاقة **لم تُقس بعد** — هذا نطاق مفتوح
  مُوثّق هنا وليس مدّعى.

## ما يجب قياسه لاحقًا (Beaten Track)

1. ~~JS: مقارنة QuickJS مقابل V8 بعد رفع حظر B1~~ — **أُنجزت (2026-11-28 نهاية اليوم)** على نفس الجهاز (`tools/engine/run_engine_bench.sh both`؛ التفاصيل والأرقام: `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` §8 — V8: eval_1k 2.576ms، fib24 1.909ms، loop200k 11.762ms، heap 3.93 MB؛ QuickJS: 14.943 / 10.279 / 257.090 ms / 61 KB). تبقى قياسات RSS/الطاقة منفصلة.
2. lavapipe مع أطوال إطار داخل نافذة حقيقية عبر XCB swapchain (redraw كامل 480×320).
3. UCL probe: زمن اكتشاف القدرات (حاليًا ضمن ~عشرات ms غير مقيسة بدقة).
4. ذاكرة: peak RSS لhello_ultra (~56 MB مرصودة في سجل التشغيل، غير مُدققة بعد عبر massif/heaptrack).
