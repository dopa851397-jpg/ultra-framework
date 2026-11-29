# webrt — CORS + Cookies + localStorage + امتداد PermissionPolicy (2026-11-28)

**الحالة: IMPLEMENTED + TESTED (95/95 فحصًا على هذا المضيف، و95/95 نظيفة تحت AddressSanitizer).**
**لا تُرقّى أي حالة إلى SUPPORTED** — الدعم الكامل يتطلب Blink/V8 ومختبر منصات.

هذه الوثيقة تسجّل ما أُضيف هذه الجولة إلى `net_ultra`/`webrt_ultra`/`ultra_core`:
فرض CORS (preflight + استجابة)، وملفات تعريف الارتباط، وlocalStorage، ومفاتيح صلاحيات جديدة.
كل اختبار يعمل ضد fixture محلي (`net/tests/fixtures/local_servers.py`) — **لا خوادم خارجية**.

## 1) ما نُفِّذ

### 1.1 CORS — فرض عند حدود C++ (ليس عند واجهة JS)
- `WebRuntimeOptions::app_origin` (الافتراضي `"null"` — opaque origin للتطبيقات الأصلية؛
  لا يُسمح للنص البرمجي بتزويره: ترويسة `Origin` تُضاف في C++ وتُتجاهُل أي قيمة من JS).
- `WebRuntimeOptions::cors_policy` — `CorsPolicy::kEnforce` (افتراضي) أو `kOff`
  (قرار صريح من التطبيق فقط؛ لا يُفعل ضمنيًا).
- طلب **simple** (GET/HEAD/POST بترويسات safelisted فقط): لا preflight؛ تُفحص `Access-Control-Allow-Origin`
  في الاستجابة النهائية (مع `Access-Control-Allow-Credentials: true` وACAO مطابقة عند
  `credentials:'include'`).
- طلب **non-simple**: يُرسل **preflight OPTIONS** حقيقيًا عبر `net_ultra::ExecuteRequest`
  (خيط العميل blocking نفسه) ويُتحقق من: HTTP 2xx + ACAO + ACAM (تغطية الميثود) + ACAH
  (تغطية كل ترويسة غير safelisted)؛ عند credentials: ACAO يجب أن يُطابق الأصل **حرفيًا** (`*` مرفوض).
- عند الفشل: JS `fetch` يرفض بـ **TypeError** تحمل `CORS policy blocked the request: …`
  (نفس سلوك المتصفح — لا جسم/ترويسات تُسلَّم للنص البرمجي عند الحظر).
- ترويسة `Origin` لا تُحتسب ضمن الترويسات التي تتطلب preflight (وكيل المستخدم يضبطها — مسموحة ضمنيًا).
- الاستجابة المرئية لـ JS: تُرشَّح في C++ — البسيطة (content-type, cache-control, …) + `Access-Control-Expose-Headers`
  فقط؛ و`Set-Cookie` **لا تصل أبدًا** للنص البرمجي.

### 1.2 Cookies — ذاكرة جلسة فقط (لا شيء يُكتب على القرص)
- تُخزَّن/تُرسل فقط مع `credentials:'include'`؛ الافتراضي (`same-origin`/`omit`) لا يرسل شيئًا
  — وهو الوضع الصحيح لأصل opaque.
- بوابة `Permission::kCookies`: مع سياسة مرفقة لا تمنحها ⇒ لا إرسال ولا تخزين (الطلبات نفسها تمر).
- دعم: `Path` (الدليل الافتراضي عند الغياب)، `Secure` (لا تُرسل عبر http)، `HttpOnly`
  (مخفية من JS — لا تظهر في `Headers` أصلًا)، `Max-Age=0`/قيمة فارغة ⇒ إبطال، استبدال
  بنفس (host,name,path)، `SameSite` **غير منفّذ** (موثّق كفجوة — التطبيقات الأصلية opaque
  وليست browsers multi-site؛ لا يُدَّعى تطبيقه).
- `Set-Cookie` لا تظهر للنص البرمجي إطلاقًا (تُستهلك قبل الترشيح).

### 1.3 localStorage — حقيقي، persistent اختياري، بسقف
- JS API أصلية: `localStorage` + `length` + `key(i)` + `getItem/setItem/removeItem/clear`.
- بوابة `Permission::kLocalStorage` — عند الرفض: كل العمليات ترمي **SecurityError**
  (لا فشل صامت).
- سقف **2 MiB** (مفاتيح+قيم UTF-8) ⇒ تجاوز ⇒ **QuotaExceededError** وعدم الكتابة (المتجر يبقى كما كان).
- `WebRuntimeOptions::storage_path`: ملف JSON مسطّح (كتابة tmp ثم rename ذري)؛ فارغ ⇒ جلسة
  في الذاكرة فقط. ملف **تالف** ⇒ يُعاد تسميته إلى `<path>.corrupt` (لا يُمحى) ويبدأ التطبيق فارغًا — لا انهيار.
- الاستمرارية عبر إعادة التشغيل مُختبَرة (حالتان متتاليتان على نفس الملف).

### 1.4 امتداد PermissionPolicy (مفاتيح معلنة فقط)
`kIndexedDb, kFileSystemWrite, kDownloads, kBackgroundTasks, kWindowCreation,
kExternalUrlOpen, kSystemApis` — **لا توجد خدمات تنفذها اليوم**؛ الإعلان المبكر يثبّت
السياسة قبل وصول الخدمات. لا فرض يُدَّعى حيث لا خدمة تستهلك المفتاح.

## 2) الاختبارات (webrt_tests — 95 فحصًا، كلها خضراء محليًا)
- atob/btoa، TextEncoder/TextDecoder، URL، المؤقتات، fetch GET/POST/302/404/DNS-fail/HTTPS-CA/Headers
  (السابق) + **الجديد**:
- localStorage: set/get/length/key/remove/clear؛ سقف الحصة (ValueError عند >2MiB يُتوقع)؛
  الاستمرارية عبر ملف؛ ملف تالف يُعاد تسميته؛ الرفض بالسياسة (SecurityError).
- CORS: ACAO:null تمر؛ بلا ACAO تُرفض؛ ACAO أجنبي تُرفض؛ preflight يُطلق لطلب non-simple
  (عداد +1)؛ preflight بلا ACAO يمنع التنفيذ؛ preflight ACAO أجنبي يمنع التنفيذ؛
  credentials include مع `ACAO:null+ACAC:true` تمر (بسيط وغير بسيط)؛ `ACAO:*` مع include يُرفض.
- Cookies: التخزين والإرسال مع include؛ لا إرسال افتراضيًا؛ إخفاء Set-Cookie عن JS؛
  Secure لا تُرسل عبر http؛ Max-Age=0 إبطال؛ سياسة بلا kCookies ⇒ لا تخزين (kNetwork فقط لا يكفي).
- سياسة kNetwork فقط: fetch تمر، localStorage ترمي SecurityError.
- addressSanitizer (بناء يدوي بنفس المصادر): **95/95، بلا أخطاء ذاكرة**.

## 3) الفجوات الموثقة (لا تجميل)
- **فحص CORS للـ redirects على كل قفزة غير مطبق** — تُفحص الاستجابة النهائية فقط (المتصفحات
  تفحص كل قفزة). إن لزم: يجب أن يعيد net_ultra كشف سلسلة الـ redirects.
- **SameSite غير منفّذ**؛ ملفات الارتباط ذاكرة جلسة فقط (لا شيء على القرص؛ لا تغطي إعادة تشغيل
  التطبيق عمدًا).
- **CSP غير مربوطة** (تتطلب Blink/V8 — مُسجَّلة في الخطة).
- **WebSocket بلا بوابة كوكيز** (RFC لا يفرضها؛ ترويسة Origin موسومة `null` ولا تُتحقق هنا).
- `credentials:'include'` هو الوحيد الفعّال؛ الممايزة `same-origin` تُعامل كـ `omit`
  دائمًا (أصل opaque) — موثّق بدل محاكاة.
- سقف localStorage ثابت (2 MiB) — غير قابل للضبط عبر `WebRuntimeOptions` (قرار بسيط عمدًا).
- لا يوجد تهيئة ui/موافقة مستخدم (prompt) — PermissionPolicy هي طبقة القرار فقط؛ الربط بواجهة
  الموافقة تابع لـ Ultra Application Runtime.

## 4) الملفات المعدلة
`webrt/src/webrt.cpp` · `webrt/src/webrt_net_helpers.{hpp,cpp}` (جديد) ·
`webrt/include/ultra/webrt/webrt.hpp` · `net/include/ultra/net/net.hpp` (+`NetError::kCors`) ·
`net/src/dns.cpp` (اسم kCors) · `core/include/ultra/permissions.hpp` · `core/src/permissions.cpp` ·
`webrt/ultra.ub.json` (include لـ net) · `webrt/tests/webrt_tests.cpp` ·
`net/tests/fixtures/local_servers.py` (مسارات CORS/كوكيز + do_OPTIONS path-aware) ·
`webrt/tests/ultra.ub.json` (بدون تغيير).
