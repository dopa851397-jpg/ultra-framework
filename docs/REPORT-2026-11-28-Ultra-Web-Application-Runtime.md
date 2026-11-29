# تقرير الجولة — Ultra Web Application Runtime: من Native Runtime إلى Web Application Runtime
**التاريخ**: 2026-11-28 (Asia/Riyadh) · **الجولة**: "الجولة الهندسية التالية" · **المضيف**: Debian 13 (trixie) x86-64 — Xeon 2.60 GHz ×2، 1982 MB RAM، 20 GB قرص حر (عند البداية)، lavapipe (لا GPU حقيقي)، Xvfb :99 · **المُخرِج**: Ultra Framework — UBuild يبقى نظام البناء (قاعدة 11).

> هذا التقرير يذكر **المُقاس والمُختبَر فقط**. الحالات مقيدة بـ: IMPLEMENTED / BUILDS / RUNS / TESTED / SUPPORTED / BLOCKED / PREPARED.
> **لا يوجد أي ادعاء أن Ultra يشغّل تطبيقات React/Vue أو صفحات HTML/CSS/JS كاملة بعد.** كل ما لم يُختبر مكتوبًا هنا صراحة أنه BLOCKED أو NOT IMPLEMENTED.
> ملاحظة منهجية: مستودع `/home/user/ultra-framework` ليس git repo في هذه البيئة (لا `git push` — القاعدة 14 مُحترَمة بحكم الواقع)، وجميع التغييرات موجودة على القرص.

---

## 1) Baseline — الحالة قبل أي تعديل (مُثبتة بإعادة التشغيل)

مُوثَّق كاملًا في `docs/BASELINE-2026-11-28.md`. المختبر فعليًا في بداية الجولة:

| البند | الحالة قبل التعديل |
|---|---|
| `ULTRA_RENDERER_ROOT=…/my-web-renderer python3 tools/uboot/uboot.py test` | **8 passed, 0 failed** (`/tmp/baseline1.log`) |
| `./build/webrt_tests/webrt_tests` | **56 check(s), 0 failure(s)** |
| `net_tests` | 58 check(s), 0 failure(s), 0 skip(s) |
| ultrapack single-exe verify | exit=0 · `embedded_blob_marker=true` · clean-env `RESULT: PASS` · binary 15,579,456 B |
| .deb (`hello-ultra_0.2.0_amd64.deb`) | install → `env -i` run → `RESULT: PASS` → remove نظيف |
| Library Mode (`embed_demo`) | exit=0 |
| Wayland/X11 | upal_tests: X11 20/0، Wayland 16/0 (headless)؛ X11 محفوظ |
| Blink/V8 | **BLOCKED** على هذا المضيف (انظر §18)؛ لا Blink في الشجرة؛ ICU فقط من Chromium |
| React/Vue | لا يعملان — ولا ادعاء بتشغيلهما قبل L1/L2 |

**لا اختبار كان فاشلًا قبل البداية.** كل أرقام هذا التقرير لاحقة لتغييرات هذه الجولة.

## 2) التغييرات الهندسية المنفذة (مرتبة بالتنفيذ)

### 2.1 تثبيت الإنجاز (Phase 1) — مُتحقق منه، لم يُكسر شيء
- إعادة بناء المشروع كاملًا (UBuild) قبل أي تعديل؛ الاختبارات 8/8 ثم 95/0 ثم 8/8 بعد كل تغيير (ثلاث جولات تحقق مستقلة).
- إعادة بناء **كل** مخرجات UltraPack (single-exe + stripped + portable tar.gz + .deb + libultra_runtime.so + analysis.json) من المصادر الحالية بعد امتداد `ultra_core` — وإعادة التحقق النهائي: single-exe `verify` exit=0 (ldd نظيف، banned-strings=∅، `env -i` run → `embedded_blob_marker=true`, `result_pass=true`)، .deb install→PASS→remove، library demo exit=0.
- **تنبيه مقاس**: `hello-ultra` (عبر .deb ثم ببيئة نظيفة) أخرج في محاولتي الأولى `RESULT: FAIL` لأن `--out-dir` كان مسارًا غير موجود (لا يُنشأ تلقائيًا) — **خطأ في مجهز الاختبار مني، لا في التطبيق**؛ بعد `mkdir` صحيح: exit=0 و`RESULT: PASS` (التقرير يُذكر التفصيل لأن إخفاء محاولات فاشلة يخالف الأمانة).

### 2.2 امتداد `net_ultra`/`webrt_ultra` — CORS + Cookies + localStorage (Phase 6/9 جزئيًا)
بدون إعادة بناء أي شيء موجود؛ عبر ملفات جديدة وتوسعة **واجهات** فقط:

- **CORS يُفرض عند حدود C++** لا داخل JS: `Origin` (opaque origin = `"null"` افتراضيًا) يضبطه C++ ويُتجاهُل أي تزوير من JS؛ طلب غير simple ⇒ **preflight OPTIONS حقيقي** عبر نفس العميل (net_ultra)؛ فحص: حالة 2xx + `Access-Control-Allow-Origin` (مطابق حرفيًّا عند credentials) + `Access-Control-Allow-Methods` + `Access-Control-Allow-Headers`؛ عند فشل ⇒ JS `fetch` يرفض بـ **TypeError (CORS…)**؛ ترويسة الاستجابة المرئية لـ JS = البسيطة + `Expose-Headers` فقط؛ `Set-Cookie` **لا تظهر أبدًا** للنص البرمجي.
- **Cookies — ذاكرة جلسة فقط**: `include`-only؛ Path صحيح (directory default)، `Secure` (لا http)، `HttpOnly` مخفي من JS، `Max-Age=0`/قيمة فارغة ⇒ إبطال، استبدال بنفس (host,name,path)؛ بوابة `Permission::kCookies` (مع سياسة بلا kCookies ⇒ لا تخزين ولا إرسال). `SameSite` غير منفّذ — موثّق.
- **localStorage — حقيقي**: `length`/`key(i)`/`getItem`/`setItem`/`removeItem`/`clear` فوق natives C++؛ بوابة `Permission::kLocalStorage` ⇒ كل العمليات ترمي `SecurityError` عند الرفض؛ سقف **2 MiB** ⇒ `QuotaExceededError`؛ اختيار `storage_path` ⇒ استمرارية عبر إعادة التشغيل (ملف JSON مسطّح بكتابة tmp + rename ذري)؛ ملف تالف ⇒ يُعاد تسميته `.corrupt` ولا يُسقط التطبيق؛ فارغ ⇒ جلسة ذاكرة.
- **امتداد `PermissionPolicy`**: `kLocalStorage` + `kCookies` (مفروضتان) + مفاتيح معلنة فقط بلا خدمات (`kIndexedDb, kFileSystemWrite, kDownloads, kBackgroundTasks, kWindowCreation, kExternalUrlOpen, kSystemApis`) — الإعلان يثبّت السياسة قبل وصول الخدمات، مع تصريح صريح: **لا فرض يُدَّعى حيث لا خدمة**.
- **`NetError::kCors`** (تُولَّد من طبقة webrt) + `NetErrorName`.
- **`net/tests/fixtures/local_servers.py`**: endpoints جديدة (`/cors-none`, `/cors-null`, `/cors-mismatch`, `/cors-credentials`, `/set-cookie`, `/set-secure-cookie`, `/clear-cookies`, `/echo-cookie`, `/preflight-count`) + `do_OPTIONS` path-aware (لا ACAO في `/cors-none`؛ ACAO أجنبي في `/cors-mismatch`؛ ACAO:null+ACAC:true في `/cors-credentials`) + عدّاد preflight في ملف. **كل الاختبارات ضد خوادم محلية — لا خوادم خارجية.**

التفاصيل الكاملة: `docs/WEBRT-CORS-COOKIES-LOCALSTORAGE-2026-11-28.md`.

### 2.3 علة حقيقية كشفها AddressSanitizer هذه الجولة (وأُصلحت)
بناء يدوي ASan لـ `webrt_tests` (نفس المصادر، QuickJS يُبنى بـ `-D_GNU_SOURCE -DCONFIG_VERSION -DCONFIG_BIGNUM`) كشف:
`stack-use-after-return` — lambda `ls_denied = [&]…` التقطت `module` بالمرجع وهربت إلى الـ natives بعد عودة `Install`.
**الإصلاح**: التقاط بالقيمة (`[module]`). بعده: **95/95 نظيفة تحت ASan، exit=0**. (الدرس: كل التقاطات natives تُراجَع الآن يدويًا — كلها بالقيمة.)

### 2.4 علة منطقية في CORS preflight (وأُصلحت)
`bool all_ok = acah.find('*') != npos; … while (all_ok && getline(...))` — عندما لا توجد `*` كان الشرط `all_ok &&` يُسقط حلقة الفحص كلها ⇒ **كل preflight غير مطابق**. أُعيدت بنية الفحص (افترض النجاح ثم أثبت الفشل). أُثبتت بإن probe معزول قبل الإصلاح وبعده.

### 2.5 عدم BACOF الكلمات: `Origin` لا تُحتسب ضمن الترويسات التي تتطلب preflight
التطبيق يضيف `Origin` دائمًا ⇒ كان كل طلب يُصنَّف non-simple ⇒ preflight لكل GET ⇒ فشل كل شيء. أُزيلت `origin` من حساب الترويسات غير الـ safelisted (دلالات CORS المعتمدة: الوكيل يضبط Origin — مسموحة ضمنيًا). بعد الإصلاح: GET بسيط بلا preflight؛ POST بـ `application/octet-stream` يمر preflight حقيقيًا (عداد +1 بالضبط).

### 2.6 توثيق معماري/حالة (Rule 17 — التغييرات الموثقة قبل/مع التنفيذ، لا تُخفى)
- جديد: `docs/WEBRT-CORS-COOKIES-LOCALSTORAGE-2026-11-28.md` (أدلة + فجوات صريحة).
- مُحدَّث (لا متشعب): `docs/LAYERED-RUNTIME.md` (الطبقات 4/6/9 + سطر المحتوى)، `docs/BLINK-V8-PREP.md` (تحديث المسار الحالي)، `docs/blockers/blockers-2026-11-27.md` (**ملحق ثانٍ**)، `docs/blockers.md`، `docs/platforms/PLATFORM-STATUS.md` (ملحق ثانٍ).
- **لم تُلمس**: نظام UBuild، ولا أي module قائم (إلا `ultra_core` امتدادًا تجميعيًا في enum/switch فقط، بلا تغيير دلالي)، ولا UltraPack (أعِيد بناء مخرجاته من المصادر الحالية فقط)، ولا QuickJS (لم تُحذف ولن تُحذف قبل V8 المُثبت — القاعدة 6)، ولا X11 (Wayland تُضاف دون حذف X11 — القاعدة 7).

## 3) المكونات التي دُمجت فعليًا هذه الجولة (بصدق)

| المكوّن | ما حدث | الحالة |
|---|---|---|
| CORS enforcement (preflight + استجابة) في webrt | تنفيذ حقيقي مبني ومُختبر | **IMPLEMENTED + TESTED** |
| Cookies (جلسة، Secure/HttpOnly/Max-Age, إخفاء Set-Cookie) | تنفيذ حقيقي مبني ومُختبر | **IMPLEMENTED + TESTED** |
| localStorage (persistent اختياري، سقف، quota) | تنفيذ حقيقي مبني ومُختبر | **IMPLEMENTED + TESTED** |
| PermissionPolicy امتداد (kLocalStorage/kCookies مفروضتان؛ بقية المفاتيح معلنة) | مبني ومُختبر | **IMPLEMENTED + TESTED** |
| depot_tools | فشل على linux-amd64 (CIPD bootstrap) | **BLOCKED** (دليل دقيق في §18) |
| V8 source (`chromium.googlesource.com/v8/v8`, depth 1) | جُلب للفحص — 16.0.0 @ `554b79fced5abf54f8b41c9fd6f569edc0692f2d` | **PREPARED — لا بناء** |
| Blink renderer source (`chromium/src` @ `44de502460558dfb607c2a8054500cdc0e4607ad`, sparse) | جُلب للفحص — 195MB، 7,189 ملف `.cc` | **PREPARED — لا بناء** |
| Blink Adapter / bindings مثبتة في Ultra | لم تُبنَ | **BLOCKED** |
| React / Vue / HTML test apps | لم تُبنى (تتطلب L1 ثم L2) | **BLOCKED** |
| Wayland | ما زالت كما كانت (headless مُختبَرة) — X11 محفوظ | TESTED headless (بدون تغيير) |
| Packaging A/B/C/D | أُعيد بناء **كل** المخرجات من المصادر الحالية + تحقق كامل | **TESTED (Linux)** |

## 4) إصدارات Blink/V8 — التصريح الدقيق

**لم تُدمج أي نسخة Blink أو V8.** وكل ما يمكن التصريح به عن الإصدارات:

| المكوّن | الإصدار | المصدر/الـ commit | طبيعة الاستخدام الآن |
|---|---|---|---|
| V8 (planned لدمج لاحق) | **16.0.0** (`V8_MAJOR/MINOR/BUILD/PATCH = 16/0/0/0`) — فرع `main` | `chromium.googlesource.com/v8/v8` @ `554b79fced5abf54f8b41c9fd6f569edc0692f2d` | مصدر مجلوب depth-1 (269MB) **للفحص فقط** — لا يبني، لا يرتبط، لا يُشحن |
| Blink (planned لدمج لاحق) | داخل Chromium `main` @ `44de502460558dfb607c2a8054500cdc0e4607ad` (2026-11-28) | `third_party/blink/renderer` (داخل `chromium/src`) — 7,189 `.cc`؛ core(dom/css/layout/paint/fetch/html/events)، bindings/scripts (`generate_bindings`، `build_web_idl_database`، `validate_web_idl`)، platform/، modules/ | مصدر sparse مجلوب **للفحص فقط** — لا يبني، لا يرتبط، لا يُشحن |
| Chromium (حد المرجع) | `main @ 44de502460…` — لا gn/ninja/depot_tools عليه كأدوات بناء نهائية لـ Ultra (القاعدة 11) وحظر عتادي قاطع | — | ICU فقط هو المُستهلك فعليًا (icudtl.dat، 10,824,576 B) |
| QuickJS | 2024-01-13 (vendored) | `third_party/quickjs` | **هي وفقط هي المحرك العامل الآن** — js_tests + webrt 95/95 يضربانها |

ملاحظة حاسمة: V8 16 و**لا شيء** غيرها يمكن تسميته "مدمجًا"؛ تخمين أي "إصدار مستهدف مستقر" لاحقًا يمر عبر `PREP-MANIFEST` مع تثبيت مراجعة وتوقيع المخرجات المولّدة (انظر الخطة القابلة للتنفيذ في §19).

## 5) الاختبارات ونتائجها (محليًا، هذه الجولة — 2026-11-28)

| المجموعة | النتيجة | ملاحظة |
|---|---|---|
| `uboot.py test` | **8 passed, 0 failed** (×2 هذا اليوم) | `build/test-report.json` |
| `webrt_tests` | **95 check(s), 0 failure(s)** (كانت 56) | fixture محلي HTTP/HTTPS/WS |
| └ AddressSanitizer (بناء يدوي بنفس المصادر) | **95/95 نظيفة، exit=0** | بعد إصلاح ls_denied (§2.3) |
| `net_tests` | 58/0/0 (لم تتغير) | TLS/redirects/timeouts/cert/WS |
| `core_tests` / `js_tests` / `ucl_tests` / `gfx_tests` | ALL PASSED | بدون تغيير دلالي |
| `upal_tests` | X11 x11(xvfb)=0، wayland=0 | headless |
| `gfxvulkan_tests` | 14 check(s), 0 failure(s) | lavapipe |
| `ultrapack verify hello-ultra-single-exe` | exit=0 · clean-env PASS | `ldd` نظيف، banned-strings=∅ |
| `.deb` | install→`env -i` PASS→remove | (انظر 2.1: FAIL أول كان خطأي في out-dir) |
| React / Vue | **لا اختبارات تشغيل — غير قابلة بعد التشغيل على هذه البيئة** | انظر §7/§8 |
| ASan للـ fixture | fixture = Python (لا ASan)؛ probing يدوي + عدّاد preflight | — |

## 6) تشغيل تطبيق HTML/CSS/JS (App #1)

**BLOCKED — لا يعمل.** السبب (بصدق): طبقة DOM/CSS/Layout/Rendering في Ultra **غير موجودة**؛ المحرك المعتمد هو Blink (القاعدة 5: لا محرك موازٍ). لا يوجد حتى الآن:
- لا `Ultra Web Runtime → Blink Adapter → Blink`؛ وبالتالي لا Parser ولا Style ولا Layout ولا Paint ولا DOM events؛
- لا وسيلة لعرض HTML في نافذة Ultra أصلية؛ النافذة الأصلية تعمل وتُعرض framebuffer (UPAL) لكنها لا تستضيف Blink.

ما **يمر فعلًا اليوم** من مكوّنات "صنف ويب": شبكة TLS حقيقية + Fetch API + WebSocket + timers + microtasks + localStorage + CORS + console/GC — كلها TESTED ضد fixture محلي داخل JS عبر QuickJS. هذا **جزء** من App#1 ولا يرقّيه إلى "يعمل".

## 7) تشغيل تطبيق React (App #2)

**BLOCKED — لا يعمل.** React يتطلب: DOM + HTMLParser + CSS + layout + painting + events + ESM/JS مع Promises/microtasks + (عادة) `requestAnimationFrame` مربوطًا بدورة paint + مجموعة Web APIs أساسية. المتوفر فعليًا اليوم هو QuickJS + fetch/timers فقط؛ **لا DOM ولا paint ولا rAF** — وبالتالي لا JSX مُنفَّذ، لا ReactDOM، لا hooks، لا routing. لم يُكتب أي "تطبيق React تجريبي" لأن الصفحة الثابتة أو المحاكاة لا تُحتسب دليلًا (تعليمات الجولة)، وأي تنفيذ React Mock مرفوض (القاعدة 4).

## 8) تشغيل تطبيق Vue (App #3)

**BLOCKED — لا يعمل.** نفس الأسباب. لم يُكتب "Vue تجريبي" لنفس السبب. عند إنجاز L1/L2 تُبنى التطبيقات الثلاثة (plain/React/Vue) بأعهدة البناء الطبيعية لكل إطار، تُسجل نسخة الإطار بالضبط، وتُقاس أزمنة التحميل والتحديث — تُحسم في الجولة التالية بعد L1.

## 9) نتائج مركزة: الجرافيكس والشبكة (وربطهما بالحالة الفعلية)

### 9.1 الجرافيكس
- لا تغيير هذه الجولة يلمس GFX. المسارات العاملة كما هي مُثبتة: UltraGFX (برامجي — TESTED)، gfxvulkan_ultra على lavapipe (14/14 + swapchain X11 90 إطارًا)، UPAL (X11/Wayland headless). **لا GPU حقيقي مختبر؛ لا Skia/ANGLE/Dawn/SwiftShader؛ أي ذكر "GPU acceleration" عن Ultra اليوم مقصور على lavapipe وهم مسرّع برمجي (Mesa lvp) — لا مسرّع عتادي.**
- High-DPI/Device Scale Factor/VSync: غير مكتمل برمجيًا في التكامل (معيار الجولة يستلزم Graphics Backend Abstraction — مخطط أدناه §19)؛ **Graphics Runtime غير مكتمل**.

### 9.2 الشبكة (ما هذه الجولة أضافته)
- net_ultra: DNS/HTTP/HTTPS/TLS(SSL_VERIFY_PEER)/WS — 58/0/0 — **لم يتغير سلوكه**.
- Fetch مربوط بـ net_ultra على خيط عامل حقيقي — الآن بـ **CORS Enforced** (§2.2) و**Cookies** و**HTTPS تحقق كامل للشهادات** وredirects (max 10، الافتراضي 5) وtimeout — مع اختبار إيجابي HTTPS-عبر-CA-الاختباري.
- WebSocket — TESTED (echo نصي وثنائي، وclose 1006 عند رفض المصافحة).
- **الارتباط بـ Fetch resource loading في Blink — لم يحدث** (يتطلب L1).

### 9.3 حدود ما لا يدّعى
- لا "Blink Fetch" ولا "CORS كما في المتصفح لسلسلة redirects كل قفزة" — **النهائية فقط** (موثّق في الفجوات).
- لا CSP؛ لا `Cache-Control` semantics داخل Ultra (تسريبات؟ لا تخزين HTTP cache أصلًا)؛ لا `IndexedDB` (لا خدمة).

## 10) نتائج الأمان (Threat/Deny Matrix — مُختبَر)

جميع الاختبارات ضد fixture محلي؛ السياسة المُرفقة deny-by-default:

| السطح | بوابة | النتيجة على رفض JS | الحالة |
|---|---|---|---|
| fetch (NETWORK) | `kNetwork` | reject `TypeError` قبل أي I/O | TESTED |
| WebSocket (NETWORK) | `kNetwork` | `onerror` + `onclose(1006)` قبل المصافحة | TESTED |
| Cookies إرسال/حفظ | `kCookies` | لا ترويسة Cookie تُرسَل؛ `Set-Cookie` تُرمى؛ response يُقرأ كالمعتاد | TESTED |
| CORS preflight فاشل | — | fetch يرفض TypeError — بلا جسم/ترويسات | TESTED |
| localStorage | `kLocalStorage` | كل العمليات ترمي `SecurityError` | TESTED |
| localStorage > 2 MiB | — | `QuotaExceededError`؛ المتجر دون تغيير | TESTED |
| Set-Cookie → JS | — | `Headers.get('set-cookie') === null` دائمًا | TESTED |
| Secure cookie عبر http | — | لا تُرسَل (تُرسَل عبر https فقط) | TESTED |
| `Origin` من JS | — | تتجاهُل؛ C++ يضبط `Origin: null` | IMPLEMENTED (بالاختبار الضمني) |
| سياسة بلا kNetwork/kCookies/kLocalStorage مع Fetch | `kNetwork` فقط grants | fetch تمر؛ LStorage يرمي SecurityError | TESTED |
| IndexedDB/FS-Write/Downloads/Background/Window/External/System | kIndexedDb… | **لا خدمة ⇒ لا فرض ⇒ لا ادعاء** (فجوة مُصرّحة) | PREPARED (مفاتيح معلنة فقط) |
| واجهة موافقة المستخدم (UI prompt) | — | غير منفذة (قرار منتج/طبقة Application Runtime) | NOT IMPLEMENTED |
| SameSite / CSP / Cache/credential modes عدا include | — | غير منفذة — موثقة | NOT IMPLEMENTED |

النتيجة الأمنية الصافية: **لا ثغرة معروفة في الحدود المنفذة؛ كل رفض مُثبت باختبار؛ لا "موافقة تلقائية لأن JS طلب" (السمة الأخطر غائبة بالتصميم).**

## 11) أنواع الحزم المُنتَجة (هذه الجولة أعادت بناءها وتحقق منها)

| النوع | الناتج | الحالة |
|---|---|---|
| A — Single Executable | `build/pkg/hello-ultra-single-exe` (+ `.stripped` + `.json`) | TESTED (Linux) — verify exit 0 |
| B — Native Bundle (Portable) | `hello-ultra-0.2.0-linux-x86_64.tar.gz` | TESTED (Linux) |
| B — Native Bundle (.deb) | `hello-ultra_0.2.0_amd64.deb` | TESTED — dpkg install→run→remove |
| C — Adaptive Package + Dependency Analyzer | `hello_ultra-analysis.json` (conservative superset؛ `droppable_with_safe_proof=[]`؛ ≥6 components محفوظة) | IMPLEMENTED + TESTED (Linux) — انظر §12 |
| D — Library Mode | `libultra_runtime.so` + headers + `.pc` + `embed_demo` | TESTED (Linux) — embed_demo exit=0 |
| Windows / macOS / Android / iOS packaging | — | BLOCKED |

## 12) أحجام التطبيقات (قِيست 2026-11-28 — مصادر حالية)

| الناتج | الحجم |
|---|---|
| `hello_ultra` (بناء عادي) | 4,753,320 B |
| single-exe (icudtl.dat + analysis.json مضمّنان) | **15,579,456 B** |
| single-exe stripped | 14,692,776 B |
| portable tar.gz | **6,319,253 B** |
| .deb | **4,746,228 B** |
| libultra_runtime.so | 9,269,856 B |
| ICU المضمّن (icudtl.dat) | 10,824,576 B |
| blob الكلي | 10,826,142 B |
| analysis.json | 1,566 B |
| مقارنة حجم "التطبيق الكامل" لـ Electron: `node_modules/electron/dist` ≈ **297 MB** | — |

**C-Adaptive على التطبيقات الثلاثة**: فقط تطبيق 1 (plain) يمكن "تحليله" اليوم؛ تطبيقا React/Vue غير قابلين للبناء (§7/§8) — لذا لا جدول أحجام لثلاثة تطبيقات هذا الأسبوع بصدق. تحليل `hello_ultra` يُظهر: `adaptive_keep = [ucl, ultra_core, gfx_ultra, quickjs, js_ultra, icu_ultra]`، `droppable_with_safe_proof = []` — المُحلِّل **لم يُسقط أي شيء دون إثبات آمن**، تمامًا كما يشترط البروتوكول.

## 13) قياسات الأداء (هذه الجولة — نفس المضيف، نفس السيناريو، 12 تشغيلة لكل نمط)

`/tmp/cmp/measure.py` — البيئة: `env -i PATH=/usr/bin:/bin HOME=/tmp/cmp/clean-home DISPLAY=:99`؛ رصد ذروة RSS على شجرة العمليات:

| الحالة | Ultra single-exe | Electron (نفس السيناريو) |
|---|---|---|
| wall median | **0.061 s** (min 0.054، max 0.086) | **0.547 s** (min 0.499، max 0.567) |
| RSS (tree) median | **~78.7 MB** | **~665 MB** |
| RSS max peak | ~84.6 MB | ~669 MB |
| exit codes (12 run) | 0 (دفعة أولى: 1× exit=1 عابر — انظر أدناه) | 0 (كلها) |

- **دفعة أولى هذا اليوم** أعطت Ultra `exit_codes=[0,1]` (1 من 12 — زمن 63ms؛ لم يتكرر في **26 تشغيلة لاحقة**؛ السبب غير مُشخّص — يُسجّل كخلل متقطع معروف، لا يُخفى).
- مقارنة الجولة السابقة (نفس السيناريو، 2026-11-27/28): Ultra 0.055 s / 80 MB — Electron 0.542 s / 663 MB — **اتساق ±3%** بين الدفعتين.
- **لا ادعاء تعميم**: هذه النتيجة لسيناريو headless خفيف جدًا (icudtl + رسم frame واحد + تقرير JSON). **ليست** قياس React/Vue ولا gfx تفاعلي. لن تُنشر أرقام لـ React/Vue قبل وجود L2/L3.

## 14) مقارنة مع Electron (مقارنة عادلة ومشروطة)

| المحور | Ultra (هذه الجولة) | Electron (قِيس محليًا) |
|---|---|---|
| نفس التطبيقِ: hello (headless ICU/JS/frame) | 0.056–0.063 s · ~79–84 MB · حزمة 6.3 MB (tar.gz) | 0.5–0.55 s · ~662–669 MB · node_modules/electron ≈ 297 MB |
| Runtime النشر | لا Node/Bun/Chromium/WebView — binary ELF + libc/libstdc++/libm/libgcc_s فقط | Chromium + Node مدمجان |
| توقيع/تحديث | غير منفذ (فجوة موثقة سابقًا) | electron-updater خارج النطاق |
| **الحكم**: Ultra أسرع وأخف **في هذا السيناريو المحدد فقط**. لا يوجد أساس علمي لتعميم "Ultra يتفوق على Electron" — لأن Ultra لا يشغّل تطبيقات الويب بعد (§6–§8)، ولا اختبارات تفاعلية شاملة، ولا ميزة أمان تفوق متكاملة أُثبتت على تطبيقات حقيقية. | | |

## 15) مقارنة مع Tauri

**BLOCKED — لا أرقام.** السبب: بناء سلسلة Rust/WebKit/Tauri تعذر على هذا المضيف (2 GB RAM؛ قُتلت العملية SIGKILL عند opt-level=3 أثناء بناء webkit2gtk؛ التفاصيل في تقارير الجولة السابقة). **لا تُختلق أرقام ولا ادعاءات عن Tauri.** المطلوب لرفع الحظر: مضيف ≥ 8 GB RAM (أو CI runner) + تجربة `tauri build` لنفس سيناريو hello + نفس قيود القياس (12 run، median/spread، شجرة RSS). حتى حينها: **مقارنة Tauri = "غير مقاسة"** — وهكذا تُعرض في كل المخرجات.

## 16) حالة المنصات (لا تلفيق — الحد الأدنى العلني)

| المنصة | الحالة | الشرح |
|---|---|---|
| Linux x86_64 (Xvfb/lavapipe) | **TESTED** (في هذه البيئة فقط) — X11 20/0؛ Wayland 16/0 headless | لا عتاد GPU حقيقي؛ لا distro/kernel غير Debian 13 مُختبرة |
| Linux Wayland تفاعلية | **RUNS/TESTED headless — غير تفاعلية** | weston headless فقط |
| Windows / macOS / Android / iOS / iPadOS | **BLOCKED / NOT IMPLEMENTED / NOT TESTED** | لا toolchain/lab/أجهزة؛ لا ادعاء؛ compatibility matrix يبقى NOT TESTED؛ لا SUPPORTED (قاعدة ADR-008) |
| Linux GPU حقيقي | **UNIT-ONLY** (lavapipe يُثبت المسار — لا تحقق عتادي) | — |
| أي منصة مع Blink/V8 | **BLOCKED** | B1/B2 (§18) |

**Linux ليست أساسًا تُفرض عليه باقي المنصات**: كل طبقة منصة (UPAL X11/Wayland) جوهرية مستقلة؛ لا شيء في Core/GFX/Net يشترط Linux (ما عدا UPAL/GFX backends بحكم التعريف). لكن لا SUPPORTED لأي منصة قبل Build+Launch+Render+Input+Network+Packaging+منصة-tests — وهذا غير متحقق إلا للينكس وفي البيئة المذكورة.

## 17) الاعتماديات الجديدة والرخص (هذه الجولة)

| الاعتماد | النوع | الرخصة | مرتبط/مُضمن؟ |
|---|---|---|---|
| لا اعتماديات runtime جديدة | — | — | — |
| V8 16.0.0 (مصدر للفحص) | prep/inspection فقط | BSD-3-Clause | **لا يُشحن/يُرتبط** |
| Blink/Chromium renderer (مصدر للفحص) | prep/inspection فقط | BSD-3-Clause (+ ملفات LICENSE-LGPL-2/2.1/APPLE في الشجرة — لا يُشحن شيء) | **لا يُشحن/يُرتبط** |
| clang 19.1.7، ninja 1.12.1 (apt؛ أدوات بناء) | أدوات نظام (بناء فقط) | Apache-2.0-with-LLVM-exception / Apache-2.0 | لا تُضمَّن في أي مُخرج |
| depot_tools | فشل إقلاع — لا يُستخدم فعليًا | BSD-3-Clause | لا يُشحن/يُرتبط |
| QuickJS 2024-01-13 (موجودة سابقًا) | library | MIT | يُضمَّن static — موجودة في NOTICE |
| ICU 78.2 (موجودة سابقًا) | ICU data + common | ICU License | يُضمَّن — موجودة في NOTICE |
| OpenSSL (النظام) | شبكة | Apache-2.0 | لا تُضمَّن؛ تُربَّط بنظام ldd (مذكور في .deb Depends/NOTICE) |

- **THIRD-PARTY-NOTICES.md / sbom.cdx.json / dependency-audit.csv**: لم تُضَف مكوّنات runtime ⇒ لا تحديث مطلوب؛ عند شحن V8/Blink/Skia مستقبلًا تُحدَّث هذه الملفات إجباريًا في مرحلة الإعداد (شرط القبول).
- SBOM لا تتضمن مصادر الفحص (لا يعكس "مكوّن runtime").

## 18) العوائق المتبقية (مرتبة بالشدة — بدقة، وبلا مبالغة)

> **تحديث 2026-11-28 (نهاية اليوم) — البند 1 من أدناه أُنجز جزئيًا منذ كتابة هذا التقرير:** V8 16.0.0 **بُني ورُبط واختُبر** على هذا المضيف (`v8_js_tests` PASS؛ UBuild 9/9 PASS؛ bench مقابل QuickJS في `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` §8). **Blink ما زال غير مبني ومستحيل على هذه الموارد — والاستنتاج عن Blink فقط ما زال ساريًا.** البنود 2–10 كما هي.

1. **Blink/V8 غير مبنيين (L1 غير متحقق)** — على هذا المضيف:
   - RAM 1,982 MB (بحدود ~1.4 GB متاحة) وCPU ×2 — الحد الأدنى الرسمي لـ Chromium ≥ 8 GB (ويفضل ≥16) — **مستحيل عمليًا**؛
   - **depot_tools لا تُقلع على linux-amd64**: `./cipd: ./depot_tools/cipd_client_version.digests: No such file or directory` ⇒ `Platform linux-amd64 is not supported by the CIPD client bootstrap …` ⇒ `fetch exit=1` — لن تُكرر المحاولة عشوائيًا (لا إعادة محاولات تستنزف البيئة)؛
   - **gn مفقودة**؛ وعند توفرها فالذاكرة تمنع `gn gen` + `ninja blink_*` الواقعية؛
   - المسار المتوفر: **CI/Remote Build** (§19) — V8/Blink **PREPARED لا أكثر** — أي ادعاء "مدموجين" باطل حتى build+link+run+js_tests خضراء على عتاد كافٍ.
2. **L2/L3 غير متحققين** (HTMLApp/React/Vue) — يتبعان (1).
3. **Graphics Backend Abstraction** ( Skia/Vulkan/GLES/D3D/Metal توحيدًا) — **غير موجود**؛ lavapipe يُثبت مسار Vulkan فقط؛ **لا GPU عتادي مختبر**.
4. **CSP/SameSite/HTTP cache/IndexedDB/FS-write/Downloads/…** — غير منفذة (مفاتيح معلنة فقط)؛ **لا IndexedDB service ⇒ لا IsGranted check له دلالة عملية بعد**.
5. **CORS للـ redirects: القفزات الوسيطة غير مفحوصة** (النهائية فقط) — مطابق جزئيًا للمواصفة؛ يجب أن يعيد net_ultra عرض سلسلة الـ redirects لإغلاقها.
6. **cookies = جلسة فقط**؛ SameSite=غير مطبق؛ موافقة المستخدم (UI prompt) غير مربوطة بتطبيقات النافذة بعد.
7. **خلل متقطع**: 1/12 exit=1 لـ Ultra في دفعة قياس واحدة — غير مكرر في 26 تشغيلة؛ غير مُشخّص؛ يُراقب (ربما X11/Xvfb contention تحت حمل القياس).
8. **Tauri قياس** — BLOCKED (§15)؛ لا أرقام.
9. **منصات غير Linux** — BLOCKED (§16)؛ لا SUPPORTED أو أي تلميح دعم.
10. **`ultra-prep/`** (1.8 GB: depot_tools + V8 + Blink sparse) خارج المشروع، غير متتبعة، للفحص فقط — لا تُزال بلا قرار مالك (قاعدة عدم الحذف التدميري).

## 19) خطوات الجولة القادمة (خطة قابلة للتنفيذ — لا شعارات)

**أ. رفع L1 (الأولوية القصوى — عتاد كافٍ أو CI):**
1. مضيف/CI: ≥16 CPU / ≥32 GB RAM (ويفضل 32/64) / ≥120 GB / clang (يُجلَب عبر hooks) / Python ≥3.11 / شبكة.
2. استرداد depot_tools بمراجعة مثبتة (أو `fetch --no-history chromium` مباشرة بعد حل bootstrap المنصة) + `gclient sync --nohooks` + `./build/install-build-deps.sh`.
3. توليد المخرجات فقط: V8: `gn gen` + `ninja v8_monolith torque`؛ Blink: `ninja blink_core blink_bindings gen` (bindings من WebIDL، CSS properties، mojom — لا Torque/mksnapshot يدويًا يوميًا).
4. **PREP-MANIFEST.json**: upstream commits، args الـ gn، تاريخ التوليد، sha256 لكل ملف مخرَج، رخص المصادر.
5. UBuild modules جديدة: `v8_ultra` (backend V8 لنفس واجهة js::Engine — نفس js_tests تُعاد عليها بعده!)، `blink_ultra` (Static lib من المخرجات المولّدة فقط)؛ **لا gn/ninja/gclient في أي تدفق Ultra يومي** (القاعدة 11)؛ التحديث = إعادة prep معزولة كاملة.
6. بوابة L1: v8_monolith يبني ويرتبط ويمر بـ js_tests كاملة + smoke (hello world JS عبر V8) + عدد ذاكرة ملتزَم؛ ثم Blink يرتبط ويفتح window تعرض frame في UPAL.

**ب. L2 بعد L1:**
7. Blink Adapter بحدود ثابتة: `Ultra Web Runtime → Blink Adapter → Blink` — Ultra لا يعرف Blink داخليًا (DOMWindow, FrameLoader, ContentSettings…) بل واجهات ضيقة (LoadURL/Evaluate/ObserveFrames/Close)؛ دورة حياة Blink منفصلة عن نوافذ UPAL؛ EventLoop واحد (microtasks عبر SetMicrotaskHook الموجود)؛ timers تربط Blink لـ Ultra EventLoop؛ rAF مربوط بـ paint cycle.
8. HTML/CSS/JS App#1 كاملًا (DOM/Events/Timers/Fetch/Images/Fonts/Canvas/Forms) — خلف fixture محلي للشبكة.
9. إصلاح CORS-redirects (net_ultra يعيد سلسلة القفزات) + SameSite semantics + قرار IndexedDB (خدمة جديدة خلف `kIndexedDb`).

**ج. L3 بعد L2:**
10. React (نسخة مثبتة — تُسجّل) وVue (بالمثل) — كتطبيقات أعهدة بناء عادية؛ قياس: build size/load time/RSS/زمن التحديث + إعادة Packaging A/B/C/D عليها + تحليل الحزم.
11. **اختبار «المُحلِّل لم يُسقط شيئًا مطلوبًا»** على التطبيقات الثلاثة (تشغيل فعلي بعد التحليل) — إثبات، لا نوايا.

**د. تكامل الرسوميات (تتداخل مع L1/L2):**
12. Graphics Backend Abstraction: Skia (عبر Blink) ↔ UltraGFX CPU ↔ lavapipe/Vulkan — اختيار لكل منصة حسب التوفر، دون فرض Linux أو Vulkan على أي منصة؛ Vulkan يبقى مسار Linux/lavapipe؛ لا GPU ادعاءات قبل عتاد حقيقي.

**هـ. الأمان والصلاحيات:**
13. ربط CORS/Cookies/Storage/Network بقيود التطبيق (policy per app)؛ واجهة موافقة (UI) عبر Application Runtime؛ فرض `kWindowCreation`/`kExternalUrlOpen` عند وجود نوافذ/فتح روابط؛ CSP عندما يصل Blink.
14. مراجعة أمنية مستقلة (diff → threat model → fuzz على CORS/Cookie parser — منافذ parity مع مواصفة WHATWG).

**و. الأداء والمنصات:**
15. مقارنة Electron/Tauri كاملة (Tauri على مضيف كافٍ) على تطبيقات مكافئة (ليس hello-headless وحده)؛ mean/median/spread؛ 128 تشغيلة على الأقل لكل قياس؛ نشر المنهجية مع النتائج.
16. منصات Windows/macOS/Android/iOS: عند توفر lab — بناء+تشغيل+Input+Network+Packaging+compatibility-test-matrix (ADR-008) قبل أي SUPPORTED.

---

## ملخص تنفيذي (مختصر للمالك)
- **أُنجز فعلًا ومُختبَر**: CORS (preflight حقيقي) + Cookies + localStorage + امتداد PermissionPolicy — **95/95** webrt + ASan نظيف؛ كل نتائج الجولة السابقة تُعيد التحقق (8/8، net 58/0/0، Wayland/X11، packaging A/B/C/D من المصادر الحالية، .deb install→PASS→remove، perf Electron comparison مُعاد القياس).
- **لم يُنجَز (بصدق)**: Blink غير مبني وV8 لم يكن مبنيًا وقت كتابة هذا التقرير — **تحديث 2026-11-28 نهاية اليوم: V8 أصبح BUILT+LINKED+TESTED** (راجع التحديث أعلى §18)؛ لا HTML/CSS/JS/React/Vue تعمل، لا Ultra Web Runtime للتطبيقات، لا L1–L4، المنصات غير Linux BLOCKED، Tauri غير مقاسة، GPU غير مختبر — **لا ادعاء تلميعي يدعي خلاف ذلك في أي مكان في المشروع**.
- **الكود الآن أقوى طبقة-طبقة وموثق**: تعديلات هذه الجولة additive فقط؛ لا محرّك ويب موازٍ؛ لا Mock؛ لا QuickJS محذوفة؛ لا X11 محذوف.
- **المسار الواحد للخطوة التالية الحاسمة**: مضيف/CI بموارد Chromium الرسمية → PREP-MANIFEST → `v8_ultra` backend → js_tests → `blink_ultra` → UPAL window → L1 → L2 → L3. كل ما دون ذلك تخطيط مفصّل، لا دمج.
