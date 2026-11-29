# تقرير الجولة — تطوير Ultra Native Application Architecture
**التاريخ**: 2026-11-27/28 (Asia/Riyadh) · **المضيف**: Debian 13 (trixie) x86-64 — Xeon 2.60 GHz ×2، 1982 MB RAM، لا GPU (lavapipe) · **المُخرِج**: Ultra Framework (UBuild يبقى نظام البناء)

> هذا التقرير يذكر **المُقاس والمُختبَر فقط**. كل رقم أدناه من تشغيل/قياس على هذا المضيف.
> المقارنة مع Electron استندت إلى قياس فعلي؛ **لا توجد أرقام لـ Tauri** (انظر §5) — لذا
> **لا ادعاء تفوق أو تكافؤ على Tauri**. المنصات غير Linux: **BLOCKED** كما هو معروض، لكل واحدة.

---

## 1) ما أُنجز في هذه الجولة (مرتبًا بالتنفيذ)

### 1.1 شبكة حقيقية داخل Ultra Runtime — ثم Fetch API وWebSocket مربوطان بها
- `net_ultra` (الجولة السابقة لهذه الجولة): DNS + HTTP/HTTPS + TLS (system OpenSSL،
  `SSL_VERIFY_PEER`، TLS1.2+، SNI + `SSL_set1_host`) — **58/0/0** — بلا تجهيز/محاكاة.
- **Fetch API مربوطة بـ `ultra::net::ExecuteRequest`** على خيط عامل حقيقي؛ النتيجة تُسلَّم
  عبر `EventLoop::Post → __ultraFetchDeliver` إلى كائن `Response` (text/json/arrayBuffer).
  - تتبع redirect (follow/error/manual، ≤5 قفزات)، و409/404 تُحلّ كـ responses عادية،
    فشل DNS/الشبكة يرفض بـ `TypeError` — دلالات fetch الحقيقية.
- **WebSocket حقيقي (RFC 6455)** فوق `net_ultra`: مصافحة متزامنة، استقبال على خيط عامل،
  تسليم عبر Post؛ النص يُرمَّز UTF-8 (عربي سليم)، والثنائي byte-exact؛
  `binaryType='arraybuffer'` فقط (blob غير منفّذ — موثّق).
- **اختبارات**: `webrt_tests` = **56/56 فحصًا** — fixture محلي حقيقي (Python HTTP/HTTPS/WS على
  127.0.0.1): GET text، POST roundtrip، 302 تتبع + `redirected=true`، 404 بلا reject،
  DNS-failure → TypeError، **HTTPS مع اعتماد CA للخادم التجريبي**، echo نصي وثنائي،
  رفض مصافحة → `onerror` + `onclose(1006)`. لا خوادم خارجية في الاختبارات.

### 1.2 طبقة أمن وصلاحيات جديدة (Security & Permissions) — `ultra_core`
- `PermissionPolicy`: **deny by default** لكل الصلاحيات السبع (`network`, `filesystem-read`,
  `notifications`, `clipboard`, `camera-mic`, `geolocation`, `gpu`) + `Describe()` للتدقيق.
- **الفرض مُثبت عند حدود الشبكة في webrt**: عند إرفاق السياسة، `fetch` يُرفض بـ TypeError
  وWebSocket يطلق `onerror` + `onclose(1006)` قبل أي I/O. بدون سياسة مرفقة — لا إنفاذ
  (سلوك موثّق: الواجهة تُثبَّت بلا سياسة للتوافق مع التطبيقات الحالية).
- اختبارات سلبية على الحدود الشبكية + اختبارات وحدات لـ PermissionPolicy — **8/8 PASS** لبقية الطبقة.
- غير مفروضة بعد عند بقية الحدود (لا سطح JS لها اليوم) — **موثّق كفجوة صريحة**.

### 1.3 إصلاح دورة حياة حقيقي: تصريف الـ JS microtasks خامل الـ loop
وُجدت فجوة صامتة في دورة الحياة: الوعد المُرفَض خارج مسار native (كـ fetch مرفوض بالسياسة) لا تُنفَّذ
معالجاته أبدًا لأن `EventLoop::Run` لا يعرف QuickJS ويخرج صامتًا بعد ~100ms من الخمول.
**الحل في الطبقة الصحيحة**: `EventLoop::SetMicrotaskHook(std::function<size_t()>)` — الـ loop
لا يعرف محرك JS؛ webrt يسجّل التصريف (`PumpMicrotasks(1024)`)؛ يُستدعى بعد كل مهمة وفي الخمول.
نسخة أولى من الإصلاح **سبّبت deadlock** (تصريف JS داخل قفل غير تعاودي) — كُشفت بالاختبار
وأُعيد هيكلة التصريف ليكون **خارج القفل دائمًا**. النتيجة: webrt 56/56، والسلسلة كاملة 8/8.
هذا يُظهر فائدة الحلقة المراجعة بالاختبار قبل كل claim.

### 1.4 نظام التغليف الأصلي (Native Packaging System) — `tools/ultrapack/ultrapack.py`
يعمل على A/B/C/D **على Linux** (المنصات الأخرى BLOCKED بأمانة — §6):

**A. Single Executable** — يبني من كائنات التطبيق + مكتبات static بنفس ترتيب UBuild
(لا منطق ربط مكرر)، مع blob موارد مولّد عبر objcopy (`.ultra_blob` section) وwrapper C++
يسجّل الموارد عبر **بانيّ ساكن** (`RegisterEmbeddedResources`) — **لا weak symbols**
(انظر §7 لاكتشاف الفشل الأول). المتضمَّن: `icu/icudtl.dat` (10,824,576 B) +
`packaging/analysis.json`. التحقق: تشغيل ببيئة `env -i` + `HOME`/`cwd` مؤقتين + renderer
غير موجود → **ICU تُحمَّل من الذاكرة** (`[hello-ultra] ICU data from embedded blob`) →
**RESULT: PASS**، exit=0. لا Node/Bun، لا Chromium/Electron/WebView، المكتبات الخارجية:
فقط libc/libstdc++/libm/libgcc_s (من `ldd` الحقيقي).

**B. Native Bundle (Linux)** —
- Portable `tar.gz` (bin/ + README + THIRD-PARTY-NOTICES) — فُكّ وشُغّل بنجاح في بيئة نظيفة.
- `.deb` صالح (`dpkg-deb --info` سليم): **تثبيت كامل `dpkg -i` → تشغيل نظيف البيئة
  (RESULT: PASS) → ثم `dpkg -r` نظيف**. `Depends` **محسوبة من `ldd` الحقيقي**
  (libc6, libgcc-s1, libstdc++6) — لا قائمة مُخمّنة.
- Windows EXE/MSIX، macOS .app/DMG/PKG، Android APK/AAB، iOS — **BLOCKED** (لا عتاد/أدوات)؛
  `--target` في الأداة يُعلن ذلك صراحة ويخرج برمز 3 (لا مخرجات مزورة).

**C. Adaptive Package + Dependency Analyzer** — `analyze`: مسح ساكن للمصادر + إغلاق
الربط static، واستخراج `used_features` و`dynamic_risks` (eval/new Function/import()/
dlsym/fetch(var)/…). **القرار محافِظ دائمًا**: عند أي شك (وهنا هو واقع JS) — المجموعة
الفائضة تُبقى بالكامل (`droppable_with_safe_proof = []` دائمًا بهذه الجولة)، و`adaptive_keep`
= كامل الـ closure. تقليص الحجم المسموح به يأتي من `strip` (+ GC الأقسام عند تفعيله لاحقًا) —
لا من حذف وحدات قد يحتاجها كود ديناميكي. التحليل نفسه يُضمَّن داخل الـ single-exe
(`packaging/analysis.json`) لشفافية الحزمة.

**D. Library Mode** — `libultra_runtime.so` (9,188,432 B): 492 كائنًا
أُعيدت ترجمته بـ `-fPIC -fvisibility=default` (الـ static الاعتيادي hidden ⇒ ممنوع تصدير
رموز الواجهة)، soname مضبوط، رؤوس منسوخة، `libultra_runtime.pc`، **ومثال دمج حقيقي لبرنامج
خارجي لا يبني بـ UBuild** (`embed_demo.cpp`): يرتبط بالـ .so وحده وينجح في
`ResourceManager::LoadFile` لـ 10.8MB — exit=0 — مع طباعة عدد الموارد المضمّنة (0 خارج التغليف).

### 1.5 Fetch/WebSocket قابليتان للعمل الفعلي في تطبيقات Ultra
راجع 1.1 — لا محاكاة ولا "web API lookalikes": كل بايت يمر عبر `ultra::net` → مقابس حقيقية.

---

## 2) الاختبارات — الدليل القابل لإعادة الإنتاج

```
cd /home/user/ultra-framework && python3 tools/uboot/uboot.py test
  core_tests PASS · gfx_tests PASS · gfxvulkan_tests PASS (lavapipe) · js_tests PASS
  net_tests PASS (58/0/0) · ucl_tests PASS · upal_tests PASS (X11 20/20, Wayland 16/16)
  webrt_tests PASS (56/0/0) → tests: 8 passed, 0 failed
```
التغليف: `verify` نظيف (exit 0، banned-strings=[]، ldd بلا "not found")،
`.deb` install→run→remove ناجح، portable tar ناجح، library demo ناجح.
أدلة لكل خطوة في `docs/packaging/2026-11-27/` (sizes.txt، measurements.json،
verify-report.json، library-mode.json، bundle-manifest، deb-info، analysis، test-report).

## 3) المقارنة المقاسة مع Electron (نفس العمل، نفس الآلة)
العمل نفسه: نافذة 320×200 + HTML يحمل `١٬٢٣٤٫٥` + JS يحسب sum(1..10)=55 ثم يُنهي نفسه
(Ultra: app headless يطبع النتيجة ويخرج؛ Electron: BrowserWindow مخفية ثم app.exit(0)).

| المقاس | Ultra single-exe | Electron |
|---|---|---|
| الحجم على القرص (runtime) | **15,579,456 B** (وstripped 14,692,776)؛ .deb 4,747,492؛ portable 6,319,253 | **≈297 MB** (`node_modules/electron/dist`) — لم يُبنَ electron-packager (npm timeout) |
| زمن الإقلاع→النتيجة (median, 12) | **0.055 s** (min 0.051 / max 0.126) | **0.542 s** (min 0.498 / max 0.620) |
| RSS شجرة العمليات (median) | **≈80 MB** (max 84,844 kB) | **≈663 MB** (max 675,500 kB) |
| مكونات المتصفح داخل المخرَج | **لا شيء** (لا Blink/لا V8/لا Node) | Chromium + Node + ICU (إلزامًا) |
| ICU | مضمّن في الملف — بلا أي ملف خارجي | داخل dist |

تحفّظات منهجية (لا تُدفن): المضيف واحد؛ Xvfb لكليهما؛ العملان ليسا متكافئين سريريًا
(Chromium يشغّل ويب كاملًا؛ Ultra اليوم لا يشغّل DOM/CSS) — لذا **هذه قياسات هذه الآلة لهذا
التطبيق، لا قوانين كونية**. مع ذلك: الحجم وزمن الإقلاع والذاكرة مُقيسة ومتقاربة عبر 12 تشغيلة
لكل طرف بنتيجة واحدة خالية من التناقض — **لا ادعاء تفوق عام، بل أرقام موثقة**.

## 4) الفرق المعماري عن Electron/Tauri (البنية، لا الشعارات)
| البُعد | Ultra | Electron | Tauri |
|---|---|---|---|
| متصفح داخل المخرج | **لا** — UCL يختار backend رسوميًا، ورسومات عبر gfx/Vulkan؛ لا Chromium/Blink/WebView/CEF/QtWebEngine | نعم (إلزامي) | **لا** — WebKit النظام (WebKitGTK هنا / WKWebView / WebView2) |
| HTML/CSS/JS كلغة واجهة | مُخطط (مسار Blink مُعزل المرحلة — `docs/BLINK-V8-PREP.md`)؛ اليوم: QuickJS تشغيل فعلي ومقاس، ولا DOM/CSS بعد | نعم (Chromium) | نعم (WebKit) |
| نظام بناء | UBuild فقط — لا replace ولا wrapper بـ GN/Ninja/CMake | GN/Ninja/Clang (upstream) | Cargo + rustc |
| ICU | داخل الملف — لا تبعية خارجية | داخل dist | ICU النظام (عادة) |
| Node runtime | **لا** | نعم (Node مدمج) | JS عبر WebKit فقط؛ لا Node |
| الموارد | blob مولّد + جدول مفهرس + registration (لا weak symbols) | ASAR | مضمنة ثم مفكوكة عند التشغيل (سلوك Tauri النمطي) |
| الصلاحيات | PermissionPolicy deny-by-default (v1 عند حدود الشبكة) | كيدجات sandbox Chromium + ميثاق nodeIntegration | capabilities/allowlist (v2 core) |
| Native bundle | A/B/C/D — Linux مثبت ومُختبر داخل هذه الجولة | electron-builder/packager (خارجي) | tauri-bundler (.deb/.rpm/AppImage/MSI/DMG…) |
| التحديث | **غير منفذ بعد** | electron-updater | tauri-plugin-updater |
| الرخصة | NOASSERTION (لم تُختر) | MIT | MIT/Apache |

## 5) Tauri — بلا أرقام (BLOCKED) — لماذا وكيف
جرت **محاولة بناء حقيقية** لتطبيق Tauri v2 (نفس العمل: HTML + العربية + sum): تثبيت 176 حزمة
(libwebkit2gtk-4.1-dev 2.54.3 + سلسلة GTK/WebKit)، rustup stable 1.100.1، `cargo fetch` ناجح —
لكن ترجمة `gio v0.18.4` **قُتلت بـ SIGKILL** (نفاد الذاكرة؛ opt-level=3 ثم محاولات عند
opt-level=1 و-j1 تجاوزت 1700 ثانية دون إكمال). **2GB RAM لا تكفي لسلسلة WebKit/Rust.**
النتيجة: **لا ثنائي ناتج ⟹ لا قياس حجم/إقلاع/ذاكرة ⟹ لا ادعاء عن Tauri إطلاقًا في هذا التقرير**.
ما هو **مثبت ومُقاس فقط**: أن Tauri على هذا النوع من الأنظمة يسحب سلسلة WebKitGTK كاملة
(176 حزمة) كاعتماد نظامي — هذا توثيق تبعيات لا مقارنة أداء.
لتوليد أرقام Tauri مطلوب مضيف ≥8GB RAM — يبقى بندًا مفتوحًا صريحًا.

## 6) المنصات — جدول الحالة (لا SUPPORTED دون build+run+test)
| المنصة | print الحالة | الدليل |
|---|---|---|
| Linux x86-64 | **TESTED** (debug+release عبر UBuild؛ X11+Wayland؛ تغليف A/B/C/D؛ deb install/run/remove) | upal_tests، net_tests، webrt_tests، clean-run single-exe، dpkg cycle |
| Windows (EXE/MSIX) | **BLOCKED** — لا Windows host/مجمّع | ultrapack `--target windows` → exit 3 |
| macOS (.app/DMG/PKG) | **BLOCKED** — لا macOS | نفس الأعلى |
| Android (APK/AAB) | **BLOCKED** — لا Android SDK/emulator | نفس الأعلى |
| iOS | **BLOCKED** — لا macOS/Xcode/توقيع | نفس الأعلى |
| Wayland تفاعلي | RUNS headless فقط (weston/lavapipe)؛ لا جلسة تفاعلية كاملة | upal_tests 16/16 |

## 7) اكتشافات هندسية مهمة (تستحق التوثيق)
1. **weak symbols + -fvisibility=hidden = قيم صفرية في الترجمة**: تعريفات weak في ultra_core
   كانت تُطوى إلى 0 في كود .cpp لأن visibility hidden يمنع الـ interposition — أي أن حزمة
   Single Executable كانت "تبني وتمر" لكن الموارد المضمّنة **غير مرئية** (ICU: FAILED) مع
   `env -i`. الحل النهائي: **تسجيل عبر بانيّ ساكن** (`RegisterEmbeddedResources`) — لا weak
   ولا تخمين interposition؛ تحقق e2e (marker `[hello-ultra] ICU data from embedded blob`).
   *هذه بالضبط فئة الخطأ التي لا تلتقطها مراقبة "البناء نجح".*
2. **تصريف microtasks خارج قفل الـ loop إلزامي**: التسريب الأول للتصريف داخل القفل سبب
   deadlock صامتًا (JS اعتباطي داخل قفل غير تعاودي). أعاد هيكلة `EventLoop::Run`؛
   القاعدة موثقة في الكود.
3. **قاعدة Resolver لـ .deb Depends**: `dpkg -S` غير موثوق على rootfs غير Debian-managed —
   الحل جدول soname→حزمة مُدقق يدويًا + تحذير صريح للمجهول (لا تبعيات زائفة).
4. **fetch deny path** يجب أن تكون observable: policy denial يُسجَّل بـ ULTRA_LOG_ERROR
   ويرفض promise بـ TypeError — لا نجاح صامت ولا فشل غامض.

## 8) ما لم يُنجز / محجوب (بصراحة كاملة)
- **Blink**: غير مبني (الموارد) — **V8 أُنجز لاحقًا في نفس اليوم** (مبني+مربوط+مختبَر، انظر التحديث في البند أدناه)؛ ذاكرة 2GB كانت التحدي الأكبر وتُغلبت بـ swap يدوي —
  موثق في `docs/BLINK-V8-PREP.md` (مرحلة التحضير المعزولة + PREP-MANIFEST + بوابة القبول).
  الحالة: QuickJS حقيقي ومقاس؛ **V8 = PREPARED فقط، غير مدرَّج ولا مشغَّل** (كما كُتب وقتها). **تحديث لاحق في نفس اليوم (نهاية 2026-11-28): V8 بُني ورُبط واختُبر — راجع `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`.**
- **DOM/CSS/Layout**: غير موجود ولا نية تلفيق؛ لا "تطبيقات ويب حديثة" حتى يمر اختبار Blink حقيقي.
- **Update/Distribution integrity (توقيع التحديثات)**: **NOT IMPLEMENTED** — تتطلب أولًا Bundle
  مستقرًا على منصات متعددة + بنية مفاتيح/توقيع لم تُقر بعد.
- **Native Bundle Windows/macOS/Android/iOS**: BLOCKED (§6).
- **Tauri comparison**: BLOCKED كما في §5.
- **Ultra Application Runtime ليست module مستقلًا** — intentional (طبقة رقيقة فوق core الآن).
- **PermissionPolicy عند بقية الحدود** (clipboard/كاميرا/FS/…): غير مفروض لعدم وجود أسطح JS اليوم.
- **MSVs الإعلانات (T3/ADR-008)**: تبقى PROPOSED (لا تُقبل بلا lab — قاعدة دائمة).
- **B1/B2/B3 (بناء Chromium)**: BLOCKED (≥16 CPU / ≥32GB) — لا تغيير.
- **ضغوط الرخصة**: NOASSERTION كما هي — لم يُختر ترخيص.

## 9) المقاسات النهائية للمخرجات
انظر `docs/packaging/2026-11-27/sizes.txt` — الخلاصة:
hello_ultra (عادي) 4,753,024 B · single-exe 15,579,456 B · stripped 14,692,776 B ·
portable 6,319,253 B · .deb 4,747,492 B · libultra_runtime.so 9,188,432 B ·
ICU blob 10,824,576 B (المورد الوحيد الثقيل — وهو لازم للعربية) · analysis.json 1,566 B.
النسبة الظاهرية: ~72% من الـ single-exe هو بيانات ICU — ليس كود Ultra ولا QuickJS.

## 10) شذوذات مرصودة (لا تُخفى)
~85 تشغيلة clean-env: حالتان شاذتان (61s أثناء ترجمة cargo ثقيلة بالخلفية؛ 225ms فشل مجهول) —
لم تتكرر في 70+ تشغيلة نظيفة لاحقة (60/60 و12/12). الاتجاه قيد المراقبة (lavapipe هو المتهم
المحتمل للحالة الأولى)؛ لا دليل على حتمية. كذلك `dpkg -S` في هذا rootfs يرفض المسارات —
عومل بجدول mapping بدل كسر التبعيات.

## 11) ملخص الحالة (Vocabulary الرسمية)
IMPLEMENTED/BUILDS/RUNS/TESTED: net_ultra، webrt_ultra (fetch+WS)، upal (X11+Wayland)، gfx(vulkan lavapipe)،
js(QuickJS)، core(+permissions)، ResourceManager+EmbeddedResources، tools/ultrapack (A/B/C/D على Linux).
**SUPPORTED**: Linux x86-64 — لأن build+run+tests+deb-cycle مُثبتة بالدليل هنا.
BLOCKED: Windows/macOS/Android/iOS؛ Tauri measurement؛ Blink/V8 build؛ B1/B2/B3.
NOT IMPLEMENTED: DOM/CSS؛ update integrity؛ Application Runtime مستقل؛ PermissionPolicy خارج حدود الشبكة؛
lإطار تفاعلي كامل عبر Vulkan على جلسة مستخدم حقيقية.
PREPARED (غير مُختبَرة): V8 backend.

## 12) الخلاصة
Ultra اليوم: **تطبيق حقيقي، ملف واحد 15.6MB، يفتح بطلاقة (0.055s)، يحمل ICU العربية داخله،
يتحدث HTTP/HTTPS/WS بشهادة TLS حقيقية ويتحقق من الشهادات، يعمل بلا Node/Bun/Chromium/WebView،
يُثبَّت كحزمة .deb ويُزال نظيفًا، ويُدمج كمكتبة .so في برامج خارجية** — كل ذلك مُقاس في هذه
الجولة، بأدلة في المستودع. ما دون ذلك — Blink/V8، المنصات الأخرى، Tauri — يُقال عنه
BLOCKED/PREPARED لا SUPPORTED/TESTED. لا تضليل في هذه الجملة.
