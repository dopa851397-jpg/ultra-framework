# الملف المرجعي الشامل لمشروع Ultra
## الرؤية والقرارات والمعمارية والتقنيات والحالة وخارطة الطريق

**تاريخ التجميع:** 1 ديسمبر 2026  
**الغرض:** مرجع موحد لمشاركته مع تطبيقات الذكاء الاصطناعي ووكلاء البرمجة.  
**المستودع المرتبط بالتوافق مع الويب:** https://github.com/dopa851397-jpg/my-web-renderer

---

## 1. تعليمات لأي ذكاء اصطناعي يقرأ الملف

هذه الوثيقة تجمع الرؤية والقرارات والأفكار والتقارير التاريخية. لا تعني أن كل ما ورد منفذ.

- افحص المستودع الفعلي والـ commit الحالي قبل اقتراح التعديلات أو الادعاء بوجود ميزة.
- ميّز بين القرار المعتمد، والهدف، والاقتراح، والحالة المبلغ عنها، والميزة غير المثبتة.
- لا تدّع دعم React/Vue أو صفحة ويب حقيقية قبل تشغيل تطبيقات فعلية واختبارات موثقة.
- لا تدّع دعم منصة قبل بناء واختبار حقيقيين عليها.
- لا تحذف اعتمادًا قبل إثبات البديل بالتوافق والاختبارات والأمان والترخيص والأداء.
- لا تعِد كتابة مكوّن ناضج من الصفر دون سبب هندسي واضح.
- لا تضع مفاتيح API أو أسرارًا داخل المستودع أو السجلات.
- عند التعارض بين هذا الملف والمستودع، تكون الشفرة والاختبارات الحالية هي المرجع، مع توثيق الفرق.
- المستخدم يفضل أن ينفذ الوكيل المراحل المفوضة ذاتيًا حتى النهاية دون توقف لطلب موافقة متكررة، مع احترام الموافقات اللازمة للأعمال الحساسة أو التدميرية.

## 2. الملخص التنفيذي

Ultra منظومة مستقلة لتطوير وبناء وتشغيل البرامج والتطبيقات. ليست متصفحًا، ولا Electron، ولا مجرد WebView wrapper، ولا محرك عرض فقط.

الرؤية الأساسية هي **Ultra HTML: لغة هجينة تبدأ بالتوافق العميق مع الويب وتتطور تدريجيًا إلى لغة مستقلة**. يبدأ المطور من HTML/CSS/JavaScript ومشاريع وأطر الويب الحالية، ثم يستخدم إمكانات Ultra تدريجيًا، وصولًا إلى تطبيقات Native مستقلة.

المشروع `my-web-renderer` مسار مرتبط بطبقة توافق الويب، لا المنتج النهائي كله. الهدف الاستفادة من مكونات محرك الويب اللازمة دون حمل واجهة متصفح كاملة أو جعل Chromium/Electron غلاف المنتج النهائي.

المبدأ: التوافق أولًا دون ادعاء مبكر، والاستقلال وNative execution تدريجيًا، مع قياس الأداء والذاكرة والحجم والاختبارات.

## 3. الأهداف

- دعم عميق لـ HTML5 وDOM وCSS وJavaScript وWeb APIs.
- تشغيل تطبيقات ويب فعلية وثقيلة وأطر حديثة.
- تجربة تطوير قريبة من Flutter: مشروع، تطوير، اختبار، Release، تطبيق مستقل.
- عدم اشتراط Node.js أو Bun على جهاز المستخدم النهائي.
- Native APIs وخدمات نظام موحدة.
- Runtime انتقائي يضم ما يحتاجه التطبيق فقط.
- نظام بناء سريع جدًا: incremental، cache، parallel، deterministic.
- منظومة أدوات: CLI وSDK وPackage Manager وInspector وDebugger وProfiler وHot Reload.
- دعم متعدد المنصات معماريًا، وإعلان الدعم بعد اختبارات فعلية فقط.
- تدقيق Third-party وتقليلها ودمج المتشابه واستبدال غير الضروري ببدائل مثبتة.

## 4. ما ليست عليه Ultra

- ليست Electron بواجهة جديدة.
- ليست CEF أو Chromium داخل نافذة بوصف ذلك المنتج النهائي.
- ليست WebView wrapper.
- ليست متصفحًا للمستخدم النهائي.
- ليست مجرد محرك رسم HTML.
- ليست نظام تشغيل جديدًا؛ تعمل فوق أنظمة التشغيل.
- لا تفرض إعادة كتابة كل تطبيق ويب بلغة جديدة منذ اليوم الأول.

## 5. القرارات والقيود المعتمدة

### Ultra HTML
القرار المعتمد: لغة هجينة تبدأ بالتوافق مع الويب وتتطور تدريجيًا إلى لغة مستقلة. يجب أن:
- تبدأ من HTML/CSS/JavaScript ومعايير الويب.
- تدعم مكتبات وأطر الويب بعمق.
- تسمح بامتدادات Ultra تدريجيًا دون كسر المشاريع القديمة.
- لا تجبر المطور على ترك JavaScript/CSS في البداية.
- تتوسع إلى الأنواع والوحدات والحالة والتزامن والذاكرة والشبكات والصلاحيات وواجهات النظام والرسوميات.

### تصور Ultra Desktop Framework السابق
وردت اختيارات سابقة لذلك التصور: Windows كبداية، Hybrid engine، Single output، Balanced compatibility، وبناء مخصص. هذه لا تلغي الرؤية متعددة المنصات العامة.

### أدوات البناء المستبعدة من المنظومة النهائية
المستخدم لا يريد GN أو Ninja أو depot_tools، ولا يريد Clang كاعتماد دائم في المنظومة النهائية. الهدف بناء UBuild وأدوات Ultra الخاصة.

قيد هندسي: لا تحذف أدوات upstream اللازمة حاليًا لبناء Blink/V8 قبل وجود بديل مثبت. افصل بين أدوات مؤقتة لبناء مكونات خارجية وبين اعتماديات المنتج النهائي. استبدال مترجم C/C++ كامل مشروع ضخم مستقل، ولا ينبغي أن يوقف تقدم Ultra HTML أو المحرك.

## 6. Ultra HTML: تطور اللغة

### المرحلة A: Web-compatible
HTML5، DOM، CSS الحديث، JavaScript/ECMAScript، ES Modules، JSON، Promises، Async/Await، Fetch وواجهات الويب المطلوبة.

### المرحلة B: Ultra Extensions
أنواع ثابتة واختيارية، تحليل دلالي، typed components، وحدات وحزم، حالة وبيانات، مهام وتزامن، إدارة ذاكرة وموارد، Native APIs، صلاحيات وقدرات، ABI، ورسوميات ووسائط.

### المرحلة C: Native-first
تحويل الأجزاء التي يمكن تحليلها إلى تنفيذ Native، مع إبقاء مسار التوافق للميزات الديناميكية التي تتطلب سلوك الويب. لا يشترط أن تبقى كل صياغة Ultra المستقبلية مطابقة لصياغة HTML القديمة، لكن يجب أن يكون الانتقال تدريجيًا وغير كاسر.

### طبقات لغوية مقترحة
Ultra Markup، Ultra Style، Ultra Logic، Ultra Types، Ultra Modules، Ultra State، Ultra Tasks، Ultra Native، Ultra Data، Ultra Capabilities. هذه أسماء تنظيمية مقترحة وليست كلها قرارات نهائية أو ميزات منفذة.

## 7. المعمارية العامة

### Language Layer
HTML/Ultra parser، CSS parser، JavaScript integration، AST، semantic analysis، type checker، module resolver، diagnostics.

### Compiler Layer
Frontend، AST، Semantic IR، Multi-Level IR، optimizer، lowering، native code generation، bytecode/WASM عند الحاجة، linker، debug info، incremental compilation.

### Runtime Layer
Runtime Core، memory management، thread/task scheduler، event loop، timers، async primitives، Native ABI، JavaScript engine abstraction، networking، storage، security، resources، diagnostics.

### Web Compatibility Layer
HTML/DOM، CSS، style، layout، Web APIs، JavaScript bindings، image/font decoding، media، Canvas/WebGL/WebGPU وفق مراحل الدعم، واختبارات التوافق.

### Native Platform Layer
Windowing، input، clipboard، filesystem، notifications، lifecycle، accessibility، dialogs، platform services، graphics backend abstraction.

### Graphics/Media
Scene graph، compositor، GPU abstraction، rasterization، text، image decoding، audio/video، shader management، resource cache.

### Developer Ecosystem
UBuild، CLI، SDK، Package Manager، templates، runner، Hot Reload، Inspector، Debugger، Profiler، test runner، packaging/signing، documentation.

## 8. مشروع my-web-renderer

المستودع: https://github.com/dopa851397-jpg/my-web-renderer

دوره تجهيز مكونات توافق الويب واستخراج/إعادة تنظيم ما يلزم من مصادر Chromium الرسمية أو غيرها.

### مكونات مرشحة بحسب الحاجة
Blink، V8، Skia، مكونات الصور والخطوط، GPU APIs، Web APIs، أجزاء الشبكة وTLS، WebIDL، أدوات الاختبار وWPT.

### ما لا نريد نقله بلا حاجة
Browser UI، tabs، address bar، خدمات حسابات ومزامنة المتصفح، خدمات تحديث أو telemetry غير مطلوبة، وأدوات بناء upstream كاعتماد نهائي دائم. لا تحذفها قبل تحليل الاعتماديات.

### استراتيجية الاستخراج
1. فحص المستودع وGit والـ commits.
2. إنشاء dependency graph.
3. تحديد المكونات اللازمة لكل ميزة.
4. كشف الاعتماديات المشتركة التي يصعب فصلها.
5. مراجعة التراخيص وSBOM.
6. تصميم حدود وواجهات فصل.
7. بناء targets صغيرة مستقلة.
8. اختبارات smoke لكل مكوّن.
9. قياس binary size وRAM وstartup.
10. حذف غير الضروري بعد إثبات عدم تأثيره.
11. تثبيت upstream revision وpatches وسجل التحديث.
12. عدم النسخ أو الحذف العشوائي.

## 9. JavaScript Engine Strategy

اعزل محرك JavaScript خلف واجهة مستقلة: JavaScriptEngine، EngineContext، ScriptValue/Object، NativeBinding، Promise/Async bridge، ModuleLoader، GC coordination، Inspector.

- **V8:** مرشح قوي لتوافق الويب الحديث، لكنه معقد وله تكلفة حجم وبناء. لا تدّع دمجه إلا إذا أثبت المستودع ذلك.
- **QuickJS:** خفيف للمراحل المبكرة أو التطبيقات الصغيرة، لكنه ليس بديلًا مكافئًا تلقائيًا لـ V8 لتطبيقات الويب الحديثة.
- **WebAssembly:** مناسب لبعض الوحدات المحمولة والمعزولة، لكنه لا يستبدل JavaScript أو DOM أو Web APIs.

التوصية: لا تربط Ultra بمحرك واحد؛ حافظ على abstraction واختر المحرك وفق profile والتوافق والاختبارات.

## 10. Native Runtime وواجهات النظام

مكونات: Ultra Native Core، lifecycle، event loop، thread pool، task scheduler، memory/resource manager، logging، platform abstraction، Native ABI، IPC عند الحاجة، permissions/capabilities، files/assets، networking، storage، accessibility، input/windowing.

Native ABI يحتاج أنواعًا واضحة، ملكية ذاكرة وlifetime محددين، معالجة أخطاء، callbacks، async boundaries، versioning وسياسة استقرار ABI.

### Runtime Profiles مقترحة
Minimal Native App، Web Compatibility App، Full Web App، Graphics-heavy App، Media App، Developer/Debug App. يضم التطبيق الوحدات المطلوبة فقط بعد تحليل dependency closure.

## 11. Graphics وRendering وLayout

التوجه: الاستفادة من محركات رسم ناضجة عند الحاجة، وبناء طبقة Ultra موحدة، وعدم الخلط بين Native UI وبين تنفيذ CSS كامل.

مكونات مقترحة: UltraGFX، UPAL، Scene Graph، Layout، Compositor، GPU backend، Raster backend، Text shaping، Font fallback، Image decoding/cache، Shader/pipeline cache.

أفكار مرجعية:
- Flutter: فصل Framework/Engine/Embedder، shader precompilation وpipeline caching.
- Qt Quick: Scene Graph وQML compilation وdisk cache.
- Slint: تحويل declarative UI إلى Native code وإزالة الثوابت وقت البناء.
- Avalonia: retained scene graph، Measure/Arrange، وتجميع invalidation.
- WebKit: فصل العمليات عند الحاجة.
- Servo: توازي محدود ومدروس لبعض مراحل style/layout وفك الصور.
- Ladybird: فصل المكتبات والعمليات المساعدة والعزل.

## 12. UBuild

الهدف نظام بناء مستقل وسريع جدًا، لا يعتمد نهائيًا على GN/Ninja/depot_tools/CMake، مع فصل بناء Ultra عن بناء upstream dependencies التي قد تتطلب أدوات مؤقتًا.

الخصائص:
- Persistent build daemon.
- Dependency/action graph.
- Parallel scheduling.
- Incremental builds.
- Content-addressed cache.
- Deterministic/hermetic builds.
- Remote cache/execution مستقبلًا.
- Fine-grained invalidation.
- Build profiles.
- Cross-compilation.
- Dependency scanning.
- Asset embedding/hash/compression.
- Diagnostics وتقارير قابلة لإعادة الإنتاج.

أفكار مستفادة:
- **Buck2:** daemon، action graph، hermetic build، cache، remote execution.
- **Rust incremental compiler:** query DAG وred-green algorithm وإعادة حساب المتأثر فقط.
- **Zig Build:** وصف بناء برمجي، cross-platform tasks، parallelism وcache.
- **Mold/ThinLTO:** دراسة الربط السريع والتوازي والكاش، مع benchmark قبل الاعتماد.

مقاييس إلزامية: clean build، warm build، no-change، one-file change، header/API change، cache hit/miss، parallel scaling، link/package time، peak memory، reproducibility.

## 13. Compiler وUltra IR وUltraCC

مسار المترجم المقترح:
Lexer، Parser، AST، name resolution، semantic analysis، type system، IR generation، optimization، lowering، code generation، object output، linker integration، debug symbols، diagnostics.

### Multi-Level IR
High-level UI/Markup IR، Semantic IR، Generic IR، Platform/ABI IR، Target-specific IR. يتيح خفض الواجهة والمنطق إلى Native أو Bytecode أو WASM بحسب الحاجة.

### UltraCC
يوجد مسار تجريبي لمترجم خاص. ورد تقرير سابق عن نحو 3,197 سطرًا و11 وحدة وتجربة ترجمة `bits.cc` إلى ELF، مع 11 دالة وحجم `.text` يقارب 3,995 بايت. هذه بيانات تاريخية يجب إعادة التحقق منها. لا تثبت دعم C++ كاملًا ولا استبدال Clang.

الاستراتيجية الواقعية: بناء مترجم Ultra أولًا، تثبيت ABI، دعم أهداف محددة، ثم توسيع C/C++ فقط عند الحاجة. لا تجعل استبدال Clang شرطًا لنجاح Ultra HTML.

## 14. تدقيق Third-party

لكل اعتماد سجل: الاسم والإصدار والمصدر والترخيص والوظيفة والحجم والاعتماديات المتعدية والواجهات المستخدمة والمخاطر الأمنية والصيانة والأداء والمنصات وإمكانية الاستبدال والاختبارات.

قبل الاستبدال اسأل:
- هل نستخدم كامل المكتبة أم جزءًا صغيرًا؟
- هل هناك تكرار وظيفي؟
- هل يمكن الدمج دون خلط المسؤوليات؟
- هل البديل يحافظ على السلوك؟
- هل اجتاز اختبارات توافق وأمان؟
- هل يقلل الحجم أو يحسن الأداء؟
- هل تكلفة صيانته أقل؟
- هل الترخيص يسمح؟

مجالات المراجعة: image codecs، fonts، compression، TLS/crypto، networking، JSON، Unicode/ICU، GPU، audio/video، logging، allocators، file formats، build tooling.

لا تستبدل مكتبات معقدة مثل TLS أو codecs من الصفر لمجرد الاستقلال؛ ذلك قد يرفع المخاطر والتكلفة.

## 15. الشبكات وWeb APIs

واجهات مستهدفة حسب الأولوية: URL، DNS، HTTP/HTTPS، TLS، Fetch، WebSocket، CORS، Cookies، LocalStorage، SessionStorage، IndexedDB، Cache API، AbortController، Streams، Promises، Timers، Workers، Service Workers، Permissions، File APIs، Clipboard، Notifications، Web Crypto.

وجود دالة أولية لا يعني دعم API بالكامل؛ حدد مستوى الدعم والاختبارات.

## 16. الصور والخطوط والوسائط

منظومة مستقلة تشمل اكتشاف الصيغ، فك الترميز، التحقق من البيانات، حدود الموارد، فك متوازٍ، cache، GPU upload، color management، animated images، SVG، fonts/fallback، text shaping، audio/video decode/playback، streaming.

اختيار المكتبات يجب أن يعتمد على التوافق والترخيص والأمان والأداء والحجم، لا على التخمين.

## 17. الأمان والعزل

متطلبات: JavaScript isolation، sandbox، process isolation عند الحاجة، least privilege، capability/permission model، secure IPC، safe native bindings، memory safety، input validation، TLS validation، resource limits، file boundaries، vulnerability scanning، SBOM، license audit، fuzzing، sanitizers، regression tests.

يمكن دراسة Ladybird وWebKit وChromium sandbox كمرجع، دون نسخ بنية متصفح كاملة.

## 18. الأطر والمشاريع المرجعية

### Flutter
طبقات Framework/Engine/Embedder/Runner، Hot Reload، AOT، Impeller، shader precompilation، pipeline state caching. لا تفرض Widgets على Ultra إذا أضر ذلك بتوافق HTML/CSS.

### Qt Quick / QML
Declarative language، QML compilation، disk cache، dependency scanning، lint/language server/profiler، Scene Graph.

### Slint
UI markup إلى Native code، compiler pipeline، compile-time constant elimination، تقليل allocations.

### React Native New Architecture
JSI بدل bridge serialization التقليدي، Fabric renderer، C++ core، immutable trees، concurrent rendering، TurboModules، typed codegen.

### Avalonia
فصل Controls/Layout/Visual/Rendering/Platform، retained scene graph، Measure/Arrange، dirty invalidation، compositor.

### Servo
فصل Script/Layout/Renderer، parallel style/layout حيث يصح، parallel image decoding. لا تستبدل Blink به دون قياس توافق ونضج.

### Ladybird
Modular engine، helper processes للشبكة والصور والتركيب والوسائط، IPC، isolation وsandboxing. خذ أفكار الفصل لا تستبدل المحرك كله تلقائيًا.

### Tauri
استفد من CLI وbundling وplugins وpermissions وasset embedding فقط. **Tauri يعتمد على WebView النظام، وهذا ليس مسار المنتج النهائي المطلوب.**

### WebKit
Multi-process architecture: UI، WebContent، Networking، GPU/compositing، shared memory وIPC.

### Buck2 / Rust Compiler / Zig / MLIR
Build daemon وaction graph وcache؛ incremental query DAG وred-green؛ cross-platform build tasks؛ multi-level IR وlowering pipelines.

## 19. أفكار هندسية جديدة مقترحة

1. Ultra Persistent Build Daemon.
2. Semantic Incremental Compilation.
3. Multi-Level Ultra IR.
4. Compile-Time UI.
5. Retained Scene Graph.
6. Parallel Web Pipeline.
7. Direct Native ABI.
8. Application-Specific Runtime.
9. Precompiled Graphics Pipeline.
10. Memory-Mapped Shared Modules.
11. Dependency-aware Packaging.
12. Unified Resource Graph.
13. Capability-based Native APIs.
14. Compatibility Profiles لكل API.
15. Differential Compatibility Testing.
16. Automatic Third-party Usage Audit.
17. Build/Runtime Feedback Loop.
18. Native/Web Hybrid Components.
19. Hot Reload عبر dependency graph.
20. Reproducible Performance Lab.

هذه مقترحات تحتاج ترتيبًا وتجارب، وليست كلها قرارات معتمدة.

## 20. مسارات تشغيل التطبيقات

- **Web Compatibility:** للمشاريع القائمة التي تتطلب توافق HTML/CSS/JS.
- **Ultra Native:** للمشاريع التي تستخدم إمكانات Ultra القابلة للتحويل إلى Native.
- **Hybrid:** يجمع مكونات ويب ومكونات Native.
- **WebAssembly:** لوحدات محمولة ومعزولة حيث يكون مناسبًا.

يختار النظام المسار وفق تحليل المكونات والاعتماديات، لا بالتخمين.

## 21. أطر الويب المستهدفة للاختبار

React، Vue، Angular، Svelte، Solid، Next.js، Nuxt، SPA، SSR/hydration حيث تسمح المعمارية، مكتبات UI، Canvas/WebGL، dashboards، IDEs وتطبيقات إنتاجية ثقيلة.

لكل إطار اختبر build، startup، routing، state، events، DOM، CSS، network، storage، workers، graphics، fonts/images، production bundle، error handling.

صفحة المثال الافتراضية لا تثبت دعم إطار كامل؛ يجب تشغيل تطبيق حقيقي وتفاعلاته واعتمادياته.

## 22. الاختبارات وضمان الجودة

Unit، integration، end-to-end، WPT، HTML parser، CSS، DOM، JS، Web APIs، framework smoke، native platform، graphics، image/font/media، networking/TLS، security، fuzz، reproducible build، performance.

قارن مع متصفح مرجعي على الحالات نفسها: DOM، computed styles، geometry، render output، JS results، network behavior، events.

كل تقرير يسجل commit hash، OS/architecture، toolchain، flags، hardware، suite version، passed/failed/skipped/infra، logs، limitations، reproduction command.

## 23. الأداء والحجم

قِس cold/warm startup، first frame، interactive time، CPU، RAM idle/workload، GPU، frame time/jank، build times، package/installed size، power، network overhead.

قارن Electron وTauri وFlutter وQt/QML وAvalonia وNative التقليدي، مع توضيح اختلاف Tauri لاعتماده WebView. يجب أن تكون المقارنة على التطبيق نفسه والجهاز نفسه ووضع Release والبيانات نفسها، مع تكرار الاختبار ونشر الأوامر والنتائج.

## 24. المنصات

الرؤية تشمل Windows وLinux وmacOS وAndroid وiOS. ميّز بين Planned وIn progress وBuilt وTested وSupported. لا تستخدم SUPPORTED قبل نجاح بناء واختبارات موثقة على المنصة.

## 25. الحالة التاريخية المبلغ عنها

**تنبيه:** هذه لقطة تقارير سابقة، خصوصًا 27 نوفمبر 2026 تقريبًا، وليست تأكيدًا للحالة الحالية في 1 ديسمبر 2026. أعد فحص المستودع.

### عناصر أُبلغ عن عملها على Linux/X11
- UBuild مستقل.
- Ultra Native Core.
- UCL.
- ICU 78.2.
- QuickJS خلف واجهة مستقلة.
- X11/UPAL.
- Vulkan وlavapipe للاختبار.
- Web Runtime APIs أولية.
- Packaging وSBOM.
- 21 وحدة بناء.
- 7/7 مجموعات اختبار في تقرير.
- X11 تحت Xvfb.
- تقرير صفر تسريبات في الاختبارات المذكورة.

### عناصر أُبلغ أنها غير منفذة أو غير مثبتة في تلك اللقطة
- Blink integration.
- V8 integration في تلك المرحلة.
- Skia وANGLE وDawn.
- HTML/CSS/DOM engine متكامل.
- web-smoke حقيقي وصفحة ويب فعلية.
- React/Vue.
- Networking/TLS متكامل.
- Wayland.
- Windows/macOS/Android/iOS.
- MSV وSUPPORT لم يكونا مثبتين؛ MSV كانت PROPOSED؛ ترخيص Ultra كان NOASSERTION.

قد تكون الحالة تغيرت بعد ذلك. لا تعتمد هذه القائمة لوصف الوضع الحالي دون فحص.

### تقارير UBuild أقدم
في بيئة Linux x64/GCC 14.2.0 ورد: 7 مجموعات اختبار، 142 تحققًا، صفر إخفاقات؛ 100 ملف/103 مهام في 18,368ms؛ cache restore 170ms؛ no-change 304ms؛ one-file change 700ms؛ jobs=2 speedup 2.00x. هذه أرقام تجريبية مرتبطة بالبيئة والنسخة.

### تقارير V8 وWPT أقدم
ورد تقرير V8 بنتيجة 17/17. وWPT wasm/jsapi: 40 ملفًا، 17 PASS و14 FAIL و8 INFRA و1 NOTRUN، و465 subtests ناجحة. كما ورد WebIDL inventory لإصدار Chromium `157.0.8103.73 (8de0be8d)`: 764 production IDL و32 test IDL و544 interfaces و181 dictionaries و88 enums و45 callbacks. هذه بيانات تاريخية لا تثبت اكتمال Web APIs.

### UltraCC
ورد تقرير عن 3,197 سطرًا و11 وحدة وتجربة `bits.cc` إلى ELF و11 دالة و`.text` نحو 3,995 بايت. لا يثبت ذلك دعم C++ كاملًا أو الاستغناء عن Clang.

## 26. خارطة طريق مقترحة

### المرحلة 0: تثبيت الأساس
فحص المستودعات والـ commits، توثيق الحالة، CI، artifacts، dependency graph، SBOM/license audit، وبوابات تمنع الادعاءات غير المثبتة.

### المرحلة 1: UBuild Next
Build graph، daemon، content cache، incremental queries، deterministic builds، parallel scheduling، dependency scanning، performance reports.

### المرحلة 2: Native Core وPlatform
Lifecycle، event loop، tasks، memory/resources، ABI، UPAL، Wayland عند الأولوية، وتجهيز Windows backend.

### المرحلة 3: Networking وRuntime APIs
HTTP/HTTPS/TLS، DNS، Fetch، WebSocket، CORS/cookies، storage، اختبارات أمن وشبكة.

### المرحلة 4: JavaScript Runtime
تثبيت abstraction، QuickJS للمسار الخفيف، تجهيز V8 لمسار توافق الويب، DOM bindings، async، inspector/debug.

### المرحلة 5: Web Engine Integration
dependency plan لـ Blink، تجهيز build runner، HTML/DOM/CSS، أول صفحة حقيقية داخل نافذة Ultra، layout، JS+DOM، الموارد والصور والخطوط، web smoke tests.

### المرحلة 6: Framework Compatibility
تطبيقات حقيقية واختبار React وVue وSvelte وAngular حسب الأولوية، وتوثيق الفجوات.

### المرحلة 7: Ultra HTML Compiler
Grammar، parser، semantics، types، modules، IR، optimizer، ABI bindings، codegen، diagnostics.

### المرحلة 8: Native UI وGraphics
Scene graph، invalidation، compositor، GPU، shader precompile، text/images/media، hybrid components.

### المرحلة 9: Developer Experience
CLI، SDK، package manager، templates، hot reload، inspector، debugger، profiler، test runner.

### المرحلة 10: Packaging وRelease
App-specific runtime، dependency pruning، resource embedding، signing، reproducible release، SBOM/license report، ومخرجات المنصات.

### المرحلة 11: Multi-platform
Linux، Windows، macOS، Android، iOS وفق الأولوية والاختبارات.

## 27. Definition of Done

لا تعتبر الميزة مكتملة حتى توجد مواصفات، وتنفيذ فعلي لا stub/mock، واختبارات unit/integration/regression، وقياسات عند الحاجة، ومراجعة أمنية واعتماديات، وحدود دعم موثقة، وبناء قابل للتكرار من commit محدد، ولا تتجاوز الادعاءات نتائج الاختبارات.

أمثلة:
- وجود HTML parser لا يعني اكتمال HTML.
- رسم PNG لا يعني دعم صور الويب كلها.
- Vulkan backend لا يعني WebGPU.
- QuickJS لا يعني توافق V8.
- فتح نافذة لا يعني دعم تطبيق ويب.
- صفحة React بسيطة لا تعني دعم React بالكامل.
- Linux/X11 لا يعني دعم كل Linux أو بقية الأنظمة.

## 28. قرارات مفتوحة تحتاج ADR

- حدود Ultra HTML بين markup واللغة العامة.
- نموذج المكونات والحالة.
- مستوى توافق JavaScript لكل runtime profile.
- دور V8 طويل الأمد.
- حدود Blink وما يمكن فصله.
- Skia مقابل Ultra renderer.
- GPU abstraction.
- صيغة IR وlowering stages.
- نطاق UltraCC: Ultra فقط أم C/C++ subset؟
- استراتيجية C/C++ upstream.
- package manager وإدارة الإصدارات.
- أول منصتين مدعومتين رسميًا.
- التغليف لكل منصة.
- العزل بين التطبيقات.
- APIs التي تكون Native وتلك التي تبقى Web-compatible.
- مستوى Service Workers وIndexedDB وWebGPU والوسائط.

## 29. تعليمات مختصرة لوكيل البرمجة

1. افحص git status والفرع والـ commit والملفات والبناء والاختبارات وCI.
2. اقرأ الوثائق وقارنها بالشفرة.
3. صنّف كل ميزة: IMPLEMENTED / PARTIAL / STUB / PROPOSED / NOT TESTED / BROKEN.
4. لا تبدأ إعادة كتابة واسعة قبل إثبات الحاجة.
5. اختر أصغر vertical slice حقيقي من البداية للنهاية.
6. أضف الاختبارات وشغّلها.
7. قِس الأداء قبل وبعد إذا كان التحسين هدفًا.
8. راجع التراخيص وSBOM عند إضافة/حذف اعتماد.
9. وثّق الملفات والأوامر والنتائج والقيود.
10. لا تصف mock أو TODO بأنه مكتمل.
11. لا تغيّر قرارات المستخدم الصريحة بصمت.
12. أكمل المراحل المفوضة ذاتيًا دون طلب موافقة متكرر على الخطوات الروتينية.
13. لا تستخدم مفاتيح أو أسرار مكشوفة.

## 30. المصطلحات

| المصطلح | المعنى |
|---|---|
| Ultra | منظومة اللغة والمترجم وRuntime والبناء والأدوات |
| Ultra HTML | لغة هجينة تبدأ بتوافق الويب وتتطور للاستقلال |
| UltraCC | مسار مترجم تجريبي |
| UBuild | نظام بناء Ultra |
| Ultra Native Core | خدمات Runtime الأصلية |
| UPAL | طبقة تجريد المنصات |
| UltraGFX | طبقة الرسوميات المقترحة |
| UCL | مكوّن ورد في تقارير المشروع؛ تحقق من نطاقه الحالي بالمستودع |
| Web Compatibility | طبقة تشغيل وتوافق تطبيقات الويب |
| Runtime Profile | مجموعة المكونات المضمنة حسب احتياج التطبيق |
| Native ABI | واجهة الربط الثنائية مع المكونات الأصلية |
| WPT | Web Platform Tests |
| ADR | Architecture Decision Record |
| SBOM | Software Bill of Materials |

## 31. الخلاصة

Ultra منظومة متكاملة وليست محرك عرض أو مترجمًا منفردًا. Ultra HTML هي نقطة الدخول من عالم الويب إلى لغة مستقلة. UBuild أساس سرعة التطوير. Ultra Compiler أساس التحول إلى Native. Ultra Runtime أساس التشغيل والخدمات. و`my-web-renderer` مسار التوافق مع الويب دون حمل متصفح كامل كمنتج نهائي.

النجاح يقاس بتطبيقات حقيقية، وتوافق موثق، وأداء وحجم وذاكرة مقاسة، واختبارات قابلة للتكرار، وبناء موثوق لكل منصة. لا تضَحِّ بالتوافق من أجل Native مبكر، ولا تجعل غلاف المتصفح حلًا نهائيًا؛ اعتمد معمارية هجينة متعددة المسارات تتطور بالاختبار والقياس.
