# T1 — دمج UCL داخل Ultra Native Core (تكامل إنتاجي، لا استعارة شكلية)

**التاريخ:** 2026-11-27 · **الحالة:** مُنجز لهذه البيئة (Linux x86_64، headless) — باقي المنصات T3.

> بوابة القبول (G): «UCL ≠ مُدمجة حتى تُختبر داخل Ultra Native Core». هذا التقرير هو الإثبات.

## 1. أين يحدث الدمج في الشيفرة

`Application::Initialize()` (`core/src/application.cpp`) تنفّذ بالترتيب:

1. `ucl::ApplyEnvironmentOverrides()` — يلتقط `UCL_DISABLE=...` و`UCL_FORCE_BACKEND=...` من البيئة.
2. `ucl::GetCapabilities()` — probe أحمر مرة واحدة (`ProbeOnce` caching) ويُخزَّن `CapabilitySnapshot` داخل `AppContext` (كمرجع ثابت).
3. `ucl::SelectBackend(snapshot, ucl::Backend::kAuto)` — دالة نقية من UCL (مُختبرة 7 عائلات OS).
4. كتابة `ultra-ucl-report.json` (تصادَّق مع `GenerateCompatibilityReportJson`) إلى مسار التطبيق.
5. إنشاء `EventLoop` + `ThreadPool` (عمال = `hardware_concurrency`) + `ResourceManager` (ميزانية بايت) وتسليم مراجعها + الـ snapshot + القرار إلى `AppContext`.

القيود: كل قرار رسومي في التطبيق **يجب** أن يقرأ `ctx.backend`/`ctx.capabilities` — ممنوع أي فحص OS-version موازٍ خارج UCL (فرض مراجعة الشيفرة).

## 2. الاختبارات (نوعان — وكلاهما يعمل اليوم)

### 2.1 اختبار وحدة داخل الـ core (`core/tests/core_tests.cpp` → يعبر UCL فعليًا)
- `TestApplication` يبني `Application` بـ `headless=true`، `app_id=ultra.core.test`، ويتحقق أن `AppPhase::kInitialized`.
- يتحقق أن `ctx.capabilities.os.kind != OsKind::kUnknown` وأن `ucl::ToString(ctx.backend.chosen)` غير فارغة.
- ينشر مهمة في الـ loop، يشغّل `app.Run()`، ويتحقق من: ملف `/tmp/ultra-core-test-ucl.json` مكتوب ويحتوي `"chosen"`، و`AppPhase::kStopped`، و`exit 0` (لا تسريبات في MemoryLedger).

### 2.2 تشغيل إنتاجي حقيقي (`apps/hello-ultra`)
مخرجات التنفيذ الفعلي (2026-11-27، هذا الجهاز):

```
[INF app] Ultra Framework 0.1.0 — build source
[INF ucl] capabilities: os=linux vulkan=yes d3d12=no metal=no webgpu=yes
[INF ucl] backend selected: dawn-vulkan (rejected alternatives: 0)
[INF hello] ICU 78.2.0 | common data: loaded | ar(1234.5) => '١٬٢٣٤٫٥' => OK
[js] hello from Ultra JS — sum(1..10) = 55
[INF hello] JS QuickJS 2024-01-13 — marker=ULTRA_JS_OK exceptions=OK
[INF hello] frame rendered -> .../ultra-frame.ppm (691215 bytes) backend=dawn-vulkan
[INF app] memory audit: no leaks (1510 allocations tracked)
[hello-ultra] RESULT: PASS (loop_rc=0, report=.../ultra-report.json)
```

`ultra-ucl-report.json` (pilot حي من نفس التشغيلة):

```json
{"ucl_version":"1.0.0","capabilities":{"os":{"kind":"linux","arch":"x64","version":"6.1.189",
"distro":"debian","kernel":"6.1.189+"},"gpu":{"vendor":"65541","renderer":"llvmpipe (LLVM 19.1.7, 256 bits)",
"vulkan_api":"0x404135", ...},"features":["webgl1","webgl2","webgpu", ..., "vulkan11", "avx2"],"probe_ok":true},
 "backend":{"chosen":"dawn-vulkan","rejected":[]}}
```

## 3. ما تثبته هذه الأدلة بدقة (وحدودها)

| المطالبة | الدليل | الحدود |
|---|---|---|
| UCL تعمل **داخل** دورة حياة التطبيق | السطران `[INF ucl]` من تشغيلة core_tests و hello-ultra | على Linux llvmpipe فقط |
| قرار الـ backend يصل التطبيق ويُستخدم فيه (frame metadata) | `ultra-report.json → ucl_backend: dawn-vulkan`، ويرسم في الإطار نفسه | القرار ≠ تشغيل Vulkan/Dawn (لا binary path بعد — blockers.md) |
| snapshot متسق وJSON صالح | ملف `ultra-ucl-report.json` يُولَّد رسميًا من `GenerateCompatibilityReportJson` | — |
| التكامل لا يسرب ذاكرة | `allocs=1510 frees=1510 tracked_now=0` عند الإيقاف | يغطي Ultra-owned allocations فقط (JS heap مشمول عبر JS_SetMemoryFunctions؛ Blink خرائط غير مشمولة بعد طبعًا) |
| UCL overrides البيئية تعمل | `UCL_DISABLE=webgpu ./hello-ultra` يعيد backend مختلف (يدوي) | ليست مغطاة باختبار آلي بعد — أُدرجت في قائمة T3 اليدوية |

## 4. ما ليس مدمجًا (منع الادعاء الزائد)

- **Dawn/Vulkan حقيقي**: UCL تختار `dawn-vulkan` كقرار منطقي؛ لا يوجد ربط أو تشغيل. `reject alternatives: 0` تعني أن لا شيء رُفض في هذه الجولة لأن كل ما يلزم للخيار متاح.
- **Windows/macOS/Android**: لم تُختبر؛ `SelectBackend` نفسها مختبرة وحدويًا للعائلات السبع في `ucl/tests` لكن بدون أجهزة حقيقية — **كل أرقام MSV تبقى PROPOSED**.
- **Overrides في CI**: ستُضاف مصفوفة (`UCL_DISABLE` تركيبات) إلى CI بمجرد استقرار المختبر (T3).

## 5. خطوات T3 التالية (موثقة وليست منفذة)

- مصفوفة CI: `{ubuntu-20.04, 22.04, 24.04, windows-2022, macos-14}` × `{UCL_DISABLE=webgpu, UCL_DISABLE=vulkan11, UCL_FORCE_BACKEND=sk-cpu}` — 18 خلية على الأقل.
- أجهزة فيزيائية/emulators على API 29/30 (ADR-004) مع `UCL_DISABLE=vulkan11`.
- S01 soak 72h × 4GB على Windows 11 + Ubuntu 22.04.
- بمجرد خضرة الخلايا → ترقية صفوف المصفوفة من NOT TESTED إلى TESTED (لا تغيير في قيم MSV نفسها دون ADR-008).
