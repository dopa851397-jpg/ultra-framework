# تكامل واجهة ويب (WebRuntime APIs) — ما هو منفّذ (Phase 5)

> **هذا ليس متصفحًا.** ما هنا هو المجموعة الفرعية من واجهات JS المتاحة في بيئة الويب، مطبّقة
> وحقيقية على محرك QuickJS. كل بند يتضمن دليلًا يُعاد تشغيله.

## المنفَّذ والمُختبَر (`webrt_ultra` — 34 فحصًا PASS)

| الـ API | النطاق المُعلن بصراحة | الدليل |
|---|---|---|
| `atob` / `btoa` | Latin1 فقط؛ whitespace stripping؛ padding صارم؛ أخطاء TypeError | webrt_tests: decode/encode/roundtrip/binary/أخطاء |
| `TextEncoder` | UTF-8 (مخرج Uint8Array حقيقي) | فحص أحرف عربية = 10 بايت، U+1D11E = 4 بايت |
| `TextDecoder` | utf-8 فقط؛ ملصقات أخرى → RangeError؛ overlong/surrogates/>U+10FFFF → U+FFFD؛ مقطع مبتور → U+FFFD | اختبارات الاستبدال في webrt_tests |
| `URL` | **absolute URLs فقط**؛ userinfo/IPv6/port/path/query/fragment/origin؛ المخططات الخاصة تحصل على `/` | اختبارات parse كاملة + رفض صريح للـ relative (TypeError) |
| `setTimeout` / `clearTimeout` / `setInterval` / `clearInterval` | تُدار عبر **Ultra EventLoop نفسه** (ليست وهمًا داخل JS)؛ حد 1024 مؤقّرًا نشطًا؛ `RangeError` عند التجاوز؛ الإلغاء self-clearing داخل الكولباك مدعوم | 3 مؤقتات في الاختبار + interval يتوقف بعد 3 ضربات |
| تنفيذ داخل Ultra EventLoop | المؤقرات fire من `PostDelayed` داخل `EventLoop::Run` | `loop.Run()` يُنهي نفسه عند 100 جولة خمول |

**غير المنفَّذ عمدًا (مُعلن)**: fetch/XHR/WebSocket، Workers، Storage/Cookies، crypto،
custom elements، Shadow DOM — كلها تحتاج **web engine** (انظر `web-engine-integration.md`).

## كيفية الاستخدام

```cpp
ultra::EventLoop loop;
auto engine = ultra::js::Engine::Create(ultra::js::EngineKind::kQuickJS);
auto ctx = engine->NewContext();
ultra::js::InstallConsole(*ctx);
auto runtime = ultra::webrt::WebRuntime::Install(ctx.get(), loop);   // يرمي/nullptr + سجل عند الفشل
loop.Run();    // يشغّل المؤقرات ثم يهدأ تلقائيًا
```

## ثغرات/تنازلات معروفة ومُوثقة

- `TextDecoder` لا يدمج تتابعات الاستبدال المتتالية في U+FFFD واحد كما تفعل المتصفحات في بعض
  الحالات (ينتج U+FFFD لكل بايت مخالف) — اختيار موثّق، وليس تخمينًا صامتًا.
- `URL` لا يطبّع percent-encoding ولا يدعم IDNA/punycode — رفض صريح بدل تنفيذ ناقص.
- `setTimeout` بلا trailing args بمعنى المعيار (الوسيط يبدأ من الوسيط الثالث) — مدعوم عبر
  wrapper بـ `apply` — لكن لا يوجد `Date.now()`/`performance.now()` bindings منفصلة بعد.
- المؤقرات: إذا دُمّر Context قبل الحلقة، المؤقرات المعلّقة تُبلَّغ عن نفسها ولا تُنفذ (حماية).
