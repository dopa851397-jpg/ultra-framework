# Ultra Framework — حالة المنصات (PLATFORM-STATUS) — 2026-11-27

> القاعدة: لا توجد خلية SUPPORTED دون دليل مختبر (build + تشغيل + اختبارات المنصة).
> جدول `compatibility-test-matrix.csv` يبقى مرجع الـ 49 صفًا؛ كلها **NOT TESTED** ما عدا ما هنا.
> MSV لكل منصة = **PROPOSED** (ADR-008 لم يُرفَع؛ لا تغيير دون مختبر).

## ما بُني وشُغّل **في هذه الجلسة/هذه البيئة** (Linux x86_64 فقط)

| المحور | الحالة | الدليل |
|---|---|---|
| UBuild + Native Core + UCL (كشف lavapipe/vulkan) | **BUILDS + RUNS + TESTED (Linux x86_64)** | `uboot test` → 7/7 PASS؛ hello-ultra exit=0 |
| QuickJS عبر js_ultra (engine-agnostic interface) | **BUILDS + RUNS + TESTED** | js_tests: 10 مجموعات، كلها PASS (eval/modules/limits/GC/threads) |
| ICU 78.2 (C locales incl. ar@numbers=arab) | **BUILDS + RUNS + TESTED** | hello-ultra يطبع `١٬٢٣٤٫٥` حقيقي من icudtl.dat |
| UltraGFX (برنامجي) + رسم نص 5x7 | **BUILDS + RUNS + TESTED** | gfx_tests PASS؛ ultra-frame.ppm 691,215 بايت |
| UPAL — نافذة X11 أصلية (libX11) | **BUILDS + RUNS + TESTED (Xvfb)** | upal_tests 20/0 PASS تحت Xvfb |
| UPAL — Wayland backend (xdg-shell، shm، xkbcommon) | **BUILDS + RUNS + TESTED (headless)** | upal_tests 16/0 — X11 يبقى كما هو |
| Networking (DNS+HTTP/HTTPS+TLS+WS، OpenSSL النظام) | **TESTED** | net_tests 58/0/0 (redirect/timeout/cert/error/ws) |
| Fetch API + WebSocket (JS) على net_ultra — لا محاكاة | **TESTED** | webrt_tests 56/56 (Fixture محلي HTTP/HTTPS/WS) |
| Security & Permissions (PermissionPolicy deny-by-default، فرض عند حدود الشبكة) | **TESTED** | core_tests + webrt deny-policy |
| Native Packaging (A/B/C/D) — Linux | **TESTED** | single-exe/portable/.deb (dpkg install→run→remove)/libultra_runtime.so + embed demo؛ قياسات في docs/packaging/2026-11-27/ |
| Application Resource System — embedded blob (icudtl.dat داخل الملف) | **TESTED** | hello-ultra يعمل `env -i` بلا renderer خارجي → ICU من الذاكرة → PASS |
| gfxvulkan_ultra — Vulkan على lavapipe | **BUILDS + RUNS + TESTED (offscreen + swapchain)** | gfxvulkan_tests 14/14 PASS؛ vulkan_demo = 90 إطارًا على X11 (صورة مُؤرشفة `docs/assets/vk-triangle-xvfb.png`) |
| Application windowed runtime | **BUILDS + RUNS + TESTED (45 إطارًا، تدقيق ذاكرة نظيف)** | `ultra_app_demo` exit=0 |
| Web Runtime APIs (atob/btoa/TextEncoder/TextDecoder/URL/timers) + fetch/WS | **BUILDS + RUNS + TESTED** | webrt_tests 56/56 |
| SBOM (CycloneDX 1.6) + `uboot pack` | **RUNS** | sbom.cdx.json 26 مكوّن؛ hello_ultra tarball يشتغل (exit=0) |

**هذه الحالات «في هذه البيئة فقط» — لا يُستنتج دعم لأي distro/kernel/arch أخرى.**

## الباقي — بصراحة

| المنصة | الحالة | السبب |
|---|---|---|
| Windows (كل الإصدارات) | **NOT IMPLEMENTED / NOT TESTED** | لا toolchain، لا Lab؛ راجع B4/B5 |
| macOS (كل الإصدارات) | **NOT IMPLEMENTED / NOT TESTED** | نفس السبب |
| Android | **NOT IMPLEMENTED / NOT TESTED** | نفس السبب؛ UCL يمهّد الكشف فقط |
| iOS | **NOT IMPLEMENTED / NOT TESTED** | نفس السبب + لا Xcode |
| Linux Wayland تفاعلي | **RUNS/TESTED headless فقط** | upal_tests 16/0 تحت weston --backend=headless؛ لا جلسة تفاعلية كاملة |
| Linux x11 مع GPU حقيقي (Mesa/proprietary) | **UNIT-TESTED ONLY** | lavapipe يُثبت المسار؛ لا تحقق على GPU حقيقي |
| أي منصة مع Blink/V8/Skia | **BLOCKED** | B1/B2/B3 في `docs/blockers/blockers-2026-11-27.md` |

## ملحق 2026-11-28 — ما تغيّر منذ 2026-11-27
- net_ultra (DNS/HTTP/HTTPS/TLS/WS) + Fetch/WebSocket + PermissionPolicy — جديدة ومثبتة بالاختبار.
- Native Packaging A/B/C/D — جديدة؛ القياسات مقابل Electron موثقة؛ Tauri BLOCKED (نفاد ذاكرة 2GB).
- تفاصيل كاملة: `docs/REPORT-2026-11-28-Ultra-Native-Application-Architecture.md`.

## ملحق ثانٍ 2026-11-28 (الجولة الحالية — Web Application Runtime)
- **CORS + Cookies + localStorage + امتداد PermissionPolicy** — جديدة ومثبتة بالاختبار
  (webrt_tests **95/0** + ASan نظيف) — `docs/WEBRT-CORS-COOKIES-LOCALSTORAGE-2026-11-28.md`.
  فرض عند حدود C++؛ البوابات: `kNetwork`/`kCookies`/`kLocalStorage`.
- **المقارنة المُعاد قياسها هذه الجولة (نفس المضيف، 12 تشغيلة)**: Ultra median 0.061s / RSS ~78.7MB؛
  Electron median 0.547s / RSS ~665MB. (دفعة سابقة أظهرت 1/12 exit=1 عابرًا لم يتكرر في 26 تشغيلة —
  مسجّل كخلل متقطع غير مُشخّص).
- **Blink — ما زال BLOCKED** (الموارد)؛ **V8 — لم يعد BLOCKED**: بُني ومربوط ومُختبر على مضيف التطوير
  (2026-11-28 — `v8_js_tests` PASS، UBuild 9/9 PASS؛ راجع `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`).
  V8 يُستخدم اختياريًا خلف واجهة js::Engine (QuickJS هو الافتراضي)؛ **لا SUPPORTED ولا ادعاء ويب/React/Vue على أي منصة** — لا DOM ولا Blink.
- Windows/macOS/Android/iOS — ما زالوا NOT IMPLEMENTED/NOT TESTED. Wayland ما زال headless فقط.

## الخلاصة

- **SUPPORTED (عامة) لأي منصة: لا يوجد.** هذا مقصود وصحيح.
- **مختبر التوافق T3: غير منفّذ** — CI جاهزة (`.github/workflows/github-actions-ucl.yml`) واللاب الفيزيائي معلّق (B5).
- الطريق الوحيد لرفع أي خلية: build على الهدف + تشغيل الاختبارات على الهدف + توثيق في CSV + ADR-008.

## ملحق 2026-11-28 (الجولة الثالثة — SDK)

- **Linux x86_64**: أُضيف Ultra SDK (ultra-sdk-0.1.0-linux-x64) + أدوات CLI/Registry — **TESTED** على هذا المضيف فقط (install/verify/build/run/pack/deb/install/remove). لا يغيّر أي حكم آخر.
- **أطر الويب** (React/Vue/Svelte/Angular/Solid/Preact): كشف تلقائي من package.json — **التشغيل BLOCKED** (لا DOM حتى L1/L2). لا SUPPORTED ولا تلميح دعم.
- **Windows / macOS / Android / iOS**: SDK/CLI غير موجودين عليها — **BLOCKED**؛ لا SUPPORTED (ADR-008).
- **Blink**: **غير مبني** (الموارد). **V8**: لم يعد محظورًا — بُني ورُبط واختُبر على مضيف التطوير (`v8_js_tests` PASS، UBuild 9/9 PASS؛ 2026-11-28)؛ يُستخدم اختياريًا خلف واجهة js::Engine والافتراضي QuickJS؛ SDK يحمل Ultra Native Runtime فقط.
- **GPU حقيقي**: ما زال lavapipe فقط (برمجي). لا ادعاء مسرّع عتادي.
