# Ultra — خارطة تنفيذ ذات تبعيات ومعايير قبول

التاريخ: 2026-12-01. خط الأساس: `447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6`.
هذه ليست قائمة ميزات منجزة. الحالات الفعلية في `ULTRA-ENGINEERING-STATUS.md` و`testing/`.

## الجولة الحالية: foundation → native vertical slice

| المرحلة | الهدف والملفات | التبعيات والتغيير | الاختبارات ومعيار القبول | المخاطر والنتيجة المتوقعة |
|---|---|---|---|---|
| E0 — Evidence | docs/ULTRA-ENGINEERING-STATUS.md، architecture/decisions، dependencies، testing/evidence | قراءة المرجع كاملاً؛ clone عام؛ baseline دون تعديل المصدر | commit/repo/refs موثقة؛ كل claim له نطاق واختبار/قيد؛ حفظ نتائج baseline | لا مصادقة خاصة؛ audit renderer انتقائي بالمحتوى وكامل بجرد المسارات. تقرير صادق لا قائمة إنجازات تاريخية |
| E1 — Build correctness | tools/uboot، tests/ubuild، tools/ultrapack | depfiles حقيقية، SHA-256 inputs/tool identity، object IDs غير متصادمة، artifact checks، publish ذري، archive من الأعضاء الحاليين فقط؛ الحفاظ على manifests العامة | header/edit/delete/corruption/missing glob/duplicate basename/source removal/dep closure/failed compile/no-change/parallel regression؛ كل repro القديم يصبح ناجحًا؛ 8 native suites لا تتراجع | تغيير cache schema يبطل cache القديم مرة واحدة؛ لا daemon/hermetic ادعاء. أساس صحيح للبناء المتزايد |
| E2 — Truthful gates + transport boundary | tools/audit-glibc-symbols.sh، CI، tests/ubuild، net/src/http.cpp، net/tests | رفض missing/non-ELF/archive؛ فحص executable مرتبط؛ credentials لا تعبر origin؛ skips صريحة | ELF موجب/سالب + archives/missing file ترفض؛ HTTP redirects حقيقية بين منافذ localhost مع credential stripping وsame-origin retention؛ لا إيقاف TLS | MSV sysroot غير متاح محليًا، لا CI جديد بلا push؛ يعزل source bug عن infra failure |
| E3 — Native static language slice | compiler/، tools/ultra/، tests/compiler/، apps/native-static/، docs/language/ | HTML syntax subset صريح → AST + spans → scalar constant type checking → target-neutral IR → deterministic scene lowering → C++ bootstrap عبر UBuild → core/gfx runtime؛ رفض JS/CSS/markup غير المدعوم | parse/semantic/type/IR/golden/invalid-input/fuzz smoke + compile/run/real pixel readback/reproducible package؛ برنامج native يعمل بلا Python/Node/Bun في runtime | ليس HTML5 parser/DOM ولا C++ replacement؛ ASCII font محدود؛ language profile versioned حتى يمكن توسيعه دون كسر web path |
| E4 — SDK proof + reports | tools/sdk/pack_sdk.py، tests/sdk/، docs/build/testing/benchmarks/dependencies، README، CHANGELOG | closure صريحة لـApplication SDK، لا adapter غير مربوط؛ registry مؤقت خارج tracked files؛ فحص shared link؛ دمج تقارير الأداء والتراخيص | pack→install→create→build→run→pack من مصادر حقيقية؛ SDK tests؛ diff/secret review؛ commits وformat-patch | حزمة SDK كبيرة لا تلتزم بـGit؛ ترخيص Ultra غير محسوم؛ النتيجة patches قابلة للتطبيق دون ادعاء push |

### نتيجة E0–E4 في هذه الجولة

- **E0: IMPLEMENTED** — baseline والمرجع ومصفوفة source/behavior محفوظة.
- **E1: IMPLEMENTED للنطاق المحلي** — 31 اختبار بناء/بوابة PASS؛ لا daemon/hermeticity.
- **E2: IMPLEMENTED للنطاق المعلن** — gates fail-closed وnet68/0 مع حماية redirects؛ MSV هذا المضيف FAIL متوقع وWayland PARTIAL ظاهرة.
- **E3: IMPLEMENTED لشريحة native-static-v0** — 22 اختبارًا PASS، منها actual ELF/pixels/relocation. اللغة الكاملة/UltraCC/web compatibility لم تتحقق.
- **E4: IMPLEMENTED لإثبات SDK المحلي والتقرير** — 18 اختبار أداة/registry PASS وتدفق SDK32/0؛ optional V8 معزول دون حذف؛ hashes ليست توقيعًا وSBOM/release/platforms ما تزال فجوات. commits محلية وpatches، لا push/CI جديد.

هذه النتائج لا تغلق المراحل E5–E10 أدناه. تفصيل الملفات والقياسات والأوامر في تقارير `testing/` و`benchmarks/` و`REPORT-2026-12-01-FOUNDATION.md`.

## الجولات التالية

### E5 — UBuild Next (بعد E1/E4)
- **الهدف:** CAS محلي لكل action، persistent daemon، DAG scheduler بين modules، explicit inputs/outputs/env/toolchain.
- **الملفات:** tools/uboot/action/cache/daemon (تقسيم عند وجود تطبيق فعلي، لا ملفات فارغة)؛ manifests versioned؛ benchmark driver.
- **التغييرات:** authenticated local IPC، process lifecycle، locking، cache verification/eviction، content-based dependency tracking؛ phase منفصلة لـsandbox/hermetic builds.
- **الاختبارات:** daemon restart/crash/concurrent clients، header shadowing، source-set changes، corrupt cache، no-change/one-file/API change، clean/repeat byte identity، jobs=1/2/4 على الأجهزة المتاحة.
- **القبول:** إخراج مماثل لبناء نظيف، عدم استعمال artifact قديم، نشر samples كاملة للزمن/RSS/link/package؛ لا تحسين معلن بلا قياس.
- **المخاطر:** الملفات المولدة، سلوك include search، link dependencies وremote cache trust. يبدأ محليًا ولا يعلن remote execution.

### E6 — Runtime hardening (بالتوازي بعد E1)
- **الهدف:** إصلاح lifecycle/signal/callback ownership وsafe native binding؛ permission policy في كل host.
- **الملفات:** core/، js/، webrt/، net/، sdk/templates، tests/security.
- **التبعيات:** ASan/UBSan/LSan وthread/timeout cases؛ generic C ABI versioning ADR.
- **القبول:** no UAF/leaks في corpus المعلن؛ async cancellation/late events/shutdown tests؛ test limits للعزل والذاكرة. لا OS sandbox حتى تنفيذ وتشغيل حقيقيين.
- **المخاطر:** single-process native code لا يمكن اعتباره sandbox، DNS blocking وURL/CORS spec gaps.

### E7 — Web engine L2–L5 (يتطلب runner فعلي)
- **الهدف:** Blink pinned + V8 من نفس Chromium DEPS، native embedder، HTML/CSS/DOM/JS/resource loading، نافذة UPAL حقيقية.
- **الملفات:** tools/engine، blink_ultra source adapter، graphics/platform boundary، apps/hello-html، WPT harness.
- **التبعيات:** runner بموارد preflight؛ لا استخراج عشوائي من renderer المقلم؛ codegen/licensing/upstream patch log؛ إبقاء أدوات upstream مؤقتًا.
- **الاختبارات/القبول:** build targets→link embedder→window pixels→DOM/events/fetch→pack يعمل على مضيف نظيف؛ WPT معلنة بـPASS/FAIL/SKIP/INFRA؛ لا اعتبار V8 فقط محرك ويب.
- **المخاطر:** ABI/ICU revisions، Mojo/base/generated headers، sandbox؛ iOS قانوني/تقني مفتوح، لا WebView كمنتج نهائي.

### E8 — Compatibility corpus (بعد E7)
- **الملفات:** tests/frameworks لكل React/Vue/Svelte/Angular/Solid/Next/Nuxt مع lockfiles وproduction bundles، tests/web-platform.
- **الهدف:** تطبيقات فعلية بها routing/state/events/styles/network/storage/errors؛ SSR/hydration منفصل عن bundle client؛ build tooling dev-only.
- **القبول:** اختبارات تفاعل ومقارنة DOM/geometry/pixels مع متصفح مرجعي على نفس الحالة؛ Hello World لا يكفي؛ documented per-feature support.
- **المخاطر:** تحوّل build success إلى runtime claim؛ Node مطلوب لـSSR server غير portable تلقائيًا، ولا يفرض على مستخدم التطبيق النهائي.

### E9 — Language + graphics expansion (بعد E3/E6، ويب عبر E7)
- **الهدف:** modules/components/state/tasks/native ABI، multi-level IR وincremental semantics، retained scene/compositor/text/images.
- **الملفات:** compiler مراحل منفصلة، runtime APIs، gfx، language conformance suites.
- **التبعيات:** مواصفات types/ownership/async قبل التوسعة؛ MLIR/Buck2/Rust/Zig أفكار لا اعتماديات مفروضة؛ مكتبات shaping/codecs ناضجة مع تدقيق.
- **القبول:** spec + implementation + negative/positive tests + pixel/runtime differential + measurements؛ targets متعددة لا تتسرّب إلى Semantic IR.
- **المخاطر:** الإفراط في regex/compile-time shortcuts، كسر CSS/JS؛ fallback ويب صريح وليس تقريبًا صامتًا.

### E10 — SDK/Developer Tools/Release/Platforms
- **الهدف:** dependency solver + lockfiles، debugger/inspector/profiler، state-preserving hot reload، profiles فعالة، signing/deployment، Win/Linux ثم macOS/mobile حسب المختبر.
- **الملفات:** tools/، registry/، sdk/، platform backends، CI matrices، release manifests.
- **القبول:** install/build/run/package/debug/upgrade من clean machine، SBOM مطابق للartifact وتراخيص كاملة، reproducible unsigned artifact، platform smoke قبل SUPPORTED.
- **المخاطر/التبعيات:** license owner decision، certificates/signing وstores، sandbox لكل منصة؛ لا دمج إلى main أو دفع releases تلقائيًا.
