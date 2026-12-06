# Ultra system boundaries — 2026-12-01

المرجع الحالي: `docs/ULTRA-ENGINEERING-STATUS.md`. الرسم أدناه **معمارية مستهدفة تدريجية** وليس إعلانًا بأن كل صندوق منفذ.

```mermaid
flowchart TD
  Source[HTML / CSS / JavaScript / Ultra extensions] --> Frontend[Ultra Language: parse + source spans + diagnostics]
  Frontend --> Sem[Semantic analysis / types / modules]
  Sem --> HIR[Semantic IR: target-neutral]
  HIR --> Lower[Optimization + lowering]
  Lower --> NIR[Native / Scene / ABI IR]
  Lower --> Web[Web Compatibility adapter]
  NIR --> Codegen[Code generation: C++ bootstrap first]
  Codegen --> UBuild[UBuild action graph]
  UBuild --> App[Native application artifact]
  Web --> Blink[Blink / DOM / CSS / layout — not integrated]
  Blink --> JS[JavaScriptEngine interface / V8 matching upstream]
  App --> Runtime[Ultra Runtime core]
  Runtime --> JS
  JS --> QuickJS[QuickJS lightweight profile]
  Runtime --> Native[Native platform / UPAL]
  Runtime --> Net[Networking / storage / permissions]
  Runtime --> Gfx[Graphics / scene / compositor]
  Gfx --> Native
  Runtime --> Package[Packaging: dependency closure + assets + notices]
  UBuild --> Package
  SDK[CLI / SDK / developer tools] --> UBuild
  SDK --> Runtime
  Upstream[Isolated upstream GN/Ninja/Clang build] --> EngineSDK[Pinned engine artifacts]
  EngineSDK --> Blink
  EngineSDK --> JS
```

## ما نحافظ عليه
- `core` لا يستورد Blink/V8؛ runtime host يحقن `IAppWindow` وJS microtask hook.
- `js::Engine` و`Context` و`Value`: API واحدة، QuickJS الافتراضي، V8 اختياري خلف C ABI؛ لا نخلط libc++ وlibstdc++ عبر أنواع C++.
- `net` يحتفظ بـOpenSSL لا TLS بديل؛ `gfx` و`gfxvulkan` وظيفتان مختلفتان لا نحذف إحداهما لمجرد التشابه.
- `UBuild` manifests تبقى مدخل البناء؛ SDK consumers لا يعيدون بناء engine.

## فصل مطلوب، لا إعادة كتابة شاملة
1. Frontend وIR مكتبة أدوات مستقلة عن host runtime/CPU؛ profile native-static محدود وversioned. لا parser بديل لـBlink لجميع تطبيقات الويب.
2. C++ bootstrap backend مؤقت معروف، GCC الحالي أداة تطوير لا شرط runtime؛ لا ادعاء أن UltraCC موجود أو يستبدل Clang.
3. build cache/storage backend وسلامة actions قابلة للتطور إلى daemon لاحقًا؛ الإخفاق الصريح يسبق التسريع.
4. Packaging يستهلك قائمة objects الفعلية لا glob stale. SDK module closure صريح بدل كل مكتبة اكتشفت بالصدفة.
5. native bindings عامة تحتاج ABI/version/lifetime spec لاحقًا؛ واجهة V8 وحدها ليست ABI كاملًا للنظام.
6. القرارات القديمة في `docs/adr/` محفوظة؛ القرارات الجديدة الملزمة لهذه الجولة في `docs/architecture/decisions/` مع supersession صريح حيث يلزم.

## التكرار الذي لم نحذفه
- URL وbase64 في net/webrt لهما semantics مختلفة؛ يلزم differential tests قبل توحيدهما.
- loops compilation في uboot/CLI/pack_sdk/ultrapack: نقلها إلى action API تدريجيًا بعد tests؛ لا rewrite دفعة واحدة.
- my-web-renderer وpinned upstream engine شجرتان بمراجعتين مختلفتين. renderer اليوم مصدر ICU وتدقيق فقط؛ ربط Blink/V8 يتم من DEPS متطابقة، لا خلط archives.

## المنصات
Linux x86_64 هو نطاق اختبارات هذه الجولة فقط. platform headers الحالية ليست دليل تشغيل Windows/macOS/mobile. iOS لا يعود WKWebView silently؛ مسار التوزيع/المحرك قرار مفتوح، native-only ممكن مع اختبار مستقل لاحقًا.

## Implemented seam in this round

The native-static-v0 path now exists as separate Python passes in `compiler/ultra/`, consumed by `ultra compile`. It emits three versioned IR artifacts and C++, then a generated UBuild module linked only to core/UCL/gfx. The scene contract is deterministic monospace text flow, not browser layout. Full E2E tests read every output pixel and execute relocated native packages without developer tools.

`actions.py` supplies local build freshness/publication; CLI SDK compilation shares its dependency/tool primitives. `pack_sdk.py` uses explicit roots/closure and rejects undefined shared symbols. The SDK full-rebuild compile loop and engine verifier remain separate implementations; consolidation remains incremental work. ADR0004 explains why small native closure is valid here but is not evidence arbitrary JS apps can be pruned.
