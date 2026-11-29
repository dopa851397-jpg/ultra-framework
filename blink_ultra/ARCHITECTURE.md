# blink_ultra — العمارة: من يملك ماذا ولماذا

المبدأ: **ثلاثة أصحاب مسؤولية، عقد ضيق واحد بين كل زوج.** Ultra لا يرث من Blink،
وBlink لا يعرف Ultra. كل الاتصال عبر: (أ) V8/Blink JS heap داخل نفس العملية،
(ب) عقد C++ ضيق صريح (Adapter)، (ج) أحداث في كلا الاتجاهين عبر طابور.

```
┌─────────────────────────── Ultra Native Runtime ───────────────────────────┐
│  UltraApplication  ·  UPAL (X11/Wayland)  ·  EventLoop (+ SetMicrotaskHook) │
│  net_ultra  ·  PermissionPolicy  ·  MemoryLedger  ·  ultrapack              │
└───────────────▲─────────────────────────────────────────────┬─────────────┘
                │ عقد Adapter (LoadURL/Evaluate/Input/...)    │ أحداث (paint/resize/close/DOM)
┌───────────────┴─────────────────────────────────────────────▼─────────────┐
│                          blink_ultra (هذا الموديول)                        │
│   ultra::blink::IRuntime  ←واجهة Ultra-side  ·  BlinkAdapter ←Blink-side   │
└───────────────▲─────────────────────────────────────────────┬─────────────┘
                │ Blink API (C++)                              │ Blink API (C++)
┌───────────────┴─────────────────────────────────────────────▼─────────────┐
│                     Blink داخل chromium @44de5024                          │
│  blink::WebContents? لا — لا content بشكل كامل؛ انظر "القرارات المعمارية"   │
│  blink::LocalFrame / Page / Document / StyleEngine / Layout / Paint        │
│  blink::ResourceFetcher (جسر نحو net_ultra) · WebIDL bindings (مولّدة)      │
└───────────────┬─────────────────────────────────────────────┬─────────────┘
                │ V8 API (Isolate/Context — نفس isolate لـ blink)            │
┌───────────────▼─────────────────────────────────────────────▼─────────────┐
│                    V8 16.0.137 @3cf8db6c (مبني داخل شجرة Blink)            │
└────────────────────────────────────────────────────────────────────────────┘
```

## 1) تقسيم المسؤوليات (لا يتداخل)

| الطبقة | تملك | لا تملك (صراحةً) |
|---|---|---|
| **Ultra Runtime** | دورة حياة التطبيق، النافذة الأم (UPAL)، الأحداث الأصلية (X11/Wayland)، EventLoop + microtask hook، net_ultra (HTTP/HTTPS/WebSocket/TLS/CORS/cookies)، PermissionPolicy (deny-by-default)، الذاكرة (MemoryLedger — عدّاد Ultra فقط)، التغليف (ultrapack)، التهيئة/الإقلاع | أي DOM/CSS/Layout/Paint/JS semantics؛ أي قرار أمني لا يمر عبر PermissionPolicy؛ أي سلسلة TLS خاصة به للمتصفح — net_ultra هي المالك الوحيد |
| **blink_ultra (Adapter)** | الترجمة بين UPAL Events ↔ blink::WebInputEvent؛ إدارة Page/Frame lifecycle؛ تمرير الإطارات المرسومة إلى سطح UltraGFX/Vulkan؛ نشر أحداث DOM المعنية فقط (Title/URL/FavIcon لاحقاً)؛ إدارة دورة حياة Isolate/Context المرتبطة بـ Page؛ فرض حد الذاكرة عبر V8 ResourceConstraints (نفس موقف v8_ultra) | أي منطق أعمال، أي DOM API اصطناعي، أي "bindings" تؤدي نتائج ثابتة |
| **Blink (upstream)** | HTML parsing، DOM، CSS parsing/cascade/computed style، StyleEngine، Layout، Paint (display items)، compositing (Blink impl-side)، Frame lifecycle، WebIDL bindings المولّدة، Event dispatch داخل الصفحة، Fonts/Text (HarfBuzz/FreeType)، Images (WebP/PNG/JPEG/AVIF decoders)، Animation (CC) | بروتوكولات الشبكة الخاصة بالمنصة (تستبدل بـ net_ultra bridge)، سياسات أذونات التطبيق (Ultra PermissionPolicy هي الحاكمة)، بصمة التطبيق/التغليف |
| **V8 (upstream)** | Isolate/Contexts، GC، JIT، microtasks queue | أي شيء على مستوى DOM |

## 2) القرارات المعمارية المثبتة سلفاً (مع سبب كل واحد)

1. **Isolate واحد لكل Page.** V8 عالمي واحد لكل تطبيق؛ صفحة Ultra واحدة ↔ isolate واحد؛ سياقات جديدة لإطارات فرعية لاحقاً. السبب: مطابق لنموذج Chromium ولـ v8_ultra (Isolate::Scope إلزامي — درس L1).
2. **Blink يدير V8 داخليًا، وUltra لا تتدخل في تفاصيل Isolate** في مسار HTML الحقيقي. مسار QuickJS/V8 الحالي (`EngineKind::kV8`) يبقى كما هو للتطبيقات الأصلية (native JS) — المساران منفصلان عمداً: ميزات Web تتطلب Isolate تملكه Blink (bindings are Blink objects).
3. **EventLoop واحد — لا ثاني.** Blink يسجّل delayed tasks في EventLoop الجذر عبر عقد المهام؛ الـ microtasks تُستنزف عبر `SetMicrotaskHook` الموجود في `core/event_loop.cpp` (نفس الآلية التي تستخدمها webrt). لا خيط جانبي لاستنزاف microtasks؛ لا unbounded drain.
4. **الشبكة: blink::ResourceFetcher ← جسر net_ultra** (L4). التسلسل: طلب صفحة/مورد → `net_ultra::HttpClient` (أو WebSocket) → الاستجابة (stream) → ResourceFetcher. CORS file-check يبقى في net_ultra ويُطبق قبل التسليم لـ Blink. لا يُسمح لـ Blink بمقبس خام؛ كل شيء عبر net_ultra (أو يرفض بوضوح).
5. **التخزين:** localStorage/cookies لـ Blink تُخزَّن عبر جسر فوق تخزين Ultra الحالي (نفس ما يفعله webrt — جلسة + أمن HttpOnly/Secure)؛ حصص 2 MiB؛ deny-by-default.
6. **Security origins:** `blink::SecurityOrigin` (من الـ URL نفسه) تُربط بـ PermissionPolicy موجودة — أي إذن غير معلن = مرفوض. لا توجد "جلسة متصفح" تملك صلاحيات افتراضية.
7. **لا content browser process.** ما نستخدمه: blink (renderer-only pieces: LocalFrame/Page/Document/...). ما **نفقده** بهذا: IPC/multi-process isolation — مقبول لهذا المنتج (تطبيق واحد يملك نفسه) ويوثَّق كقيد أمني صريح: Ultra لا يعد بعزل المواقع عن بعضها؛ كل تطبيق هو أصل واحد منطقي.
8. **العرض:** Blink Paint → display items → إما (أ) **Skia** (يعتمد عليه Blink فعليًا لraster) أو (ب) ترحيل display items إلى UltraGFX — القرار يُؤجل لأول بناء فعلي (Skia داخل Chromium إلزامي عمليًا لأسلوب Paint؛ إعادة تطبيق paint إلى UltraGFX غير واقعي، وهذا توثيق صريح للقيد، لا اختيار وهمي).
9. **Native window:** UPAL ينشئ النافذة والسطح؛ التكامل الأدنى = UPAL PresentRGB24 للإطار المرستر (الناتج: صفحة داخل نافذة Ultra) أو Vulkan surface عبر NativeDisplay() للتكامل الأعمق — يُثبت في L2 بالأدلة.

## 3) عقد الـ Adapter (الواجهة الضيقة) — التصميم، لا التنفيذ

```cpp
namespace ultra::blink {
// Ultra-side — يُبنى بـ g++ النظام؛ لا رؤوس Blink تعبر هذا الحد.
class IRuntime {
 public:
  virtual ~IRuntime() = default;
  virtual bool LoadURL(const char* url, /* file:// للـ L2 */ std::string* error) = 0;
  virtual bool EvaluateScript(const char* utf8_source, size_t len, std::string* result, std::string* error) = 0;
  virtual bool DispatchInputEvent(const ultra::upal::Event& ev) = 0;   // UPAL → Blink
  virtual bool Resize(uint32_t width, uint32_t height) = 0;            // من Event::kResize
  virtual void SetFrameReadyCallback(void(*cb)(void* userdata, const uint8_t* rgb24, size_t stride,
                                              uint32_t w, uint32_t h), void* userdata) = 0;  // Blink → UPAL
  virtual void SetConsoleMessageCallback(void(*cb)(void* userdata, const char* level, const char* utf8), void* userdata) = 0;
  virtual void Close() = 0;   // يدمر Page/Isolate — idempotent
};
std::unique_ptr<IRuntime> CreateRuntime(const RuntimeConfig& cfg);   // nullptr + سجل خطأ صريح
}  // namespace ultra::blink
```
Blink-side: `BlinkAdapter : public ultra::blink::IRuntime` فوق LocalFrame/Page/Document — يُبنى بـ libc++ Blink (نفس toolchain الشجرة).

## 4) الترتيب في البناء والصيانة

1. Engine build pipeline (CI) يبني: `src/v8` (monolith، نفس البين) + `third_party/blink/renderer` → ناتجان: مكتبات Blink الساكنة + monolith.
2. UBuild (`blink_ultra` module، اختيارية) تربط الناتج — بلا GN/Ninja في تطبيقات المستخدم.
3. `ultra create` لاحقاً يولّد مشروعًا يعتمد على SDK الجاهز — لا Chromium.
