# Blockers — أُعيد تنظيمه (2026-11-27)

النسخة الحالية الكاملة والمعتمدة: **`docs/blockers/blockers-2026-11-27.md`**
(محدّثة هذه الجولة: B1 صار BUILT+LINKED+TESTED، B3 Vulkan/lavapipe، B7 نافذة X11، B8 مُغلق، B9/B10 جديدتان).

ملخص الحالة (محدّث 2026-11-28 — نهاية اليوم): لا Blink (B1/B2 مبنيان جزئيًا: **V8 مبني+مربوط+مختبَر**، Blink ما زال BLOCKED) · لا Skia/Dawn/ANGLE (B3) · MSV PROPOSED/NOT TESTED (B4) · لا مختبر T3 (B5) ·
ICU CLDR ar ملاحظة (B6) · ~~لا Wayland~~ (منفّذة ومُختبرة headless — X11 محفوظ) · ~~لا شبكة/TLS (B10)~~ **مُغلق موسّعًا**
(net_ultra 58/0/0 فوق مقابس حقيقية + SSL_VERIFY_PEER؛ Fetch/WS مربوطان به — webrt **95/0** مع CORS/preflight + Cookies + localStorage هذه الجولة) ·
Windows/macOS لا يزالان محجوبين (B9 جزئي — Windows/macOS ينتظران lab/هدف).
ما هو منفّذ فعليًا: Native Core · UCL · UltraGFX · QuickJS عبر js_ultra + webrt_ultra ·
UPAL (X11) · gfxvulkan_ultra (lavapipe) · Application windowed — الكل مُختبَر (انظر `docs/platforms/PLATFORM-STATUS.md`).

ملحق 2026-11-28 (الجولة الثالثة): أُضيف Ultra SDK + CLI + Registry + Application Build Pipeline (Linux فقط، مُختبَر، 27/0 في tests/sdk/sdk_flow_test.sh). **تحديث نهاية اليوم (الجولة الرابعة)**: V8 16.0.0 أصبح **BUILT+LINKED+TESTED** (`v8_js_tests` PASS، UBuild 9/9 PASS — راجع الملخص المحدّث أعلاه و`docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`)؛ Blink ما زال غير مبني (B2، وB1 خاص بـ Blink) بلا تغيير؛ لا إطار ويب يعمل؛ المنصات غير Linux BLOCKED؛ Tauri غير مقاسة؛ GPU غير مختبر. راجع docs/SDK-ARCHITECTURE.md §9.

ملحق 2026-11-28 (الجولة الخامسة — Blink Native Integration): **V8 أُعيد تثبيته على البين الذي تفرضه DEPS الجذر لـ Blink**: V8 **16.0.137** @`3cf8db6c` (نفس بين Chromium @`44de5024`)؛ **BUILT+TESTED** (NINJA_EXIT=0 · d8 `V8 version 16.0.137` · UBuild 9/9 · `l1_audit` 24/24 · bench مُعاد القياس)؛ 16.0.0 مؤرشف (`out/Release-v8-16.0.0-554b79fc/`). التفاصيل: `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` + `docs/ENGINE-MANIFEST.md`. Blink ما زال **BLOCKED** (الموارد: 2 CPU/2 GB/~7 GB — يُتطلب ≥8–16 CPU/≥32 GB/≥110 GB + runner `engine-linux-x64`؛ pipeline كاملة جاهزة في `.github/workflows/ultra-engine.yml` مع `build-blink` يدوي). أُصلح أيضًا تقلب `upal_tests` (XOpenDisplay يُرفَض تحت الحمل — retry 3×60ms) — upal 20/20 تحت الحمل. hello-html مصدر جاهز (تحقق نحوي فقط — لا يُدَّعى عرضًا). راجع التقرير الرئيسي في الأعلى.

ملحق 2026-11-29 (الجولة السادسة — استكمال Blink Native):
- **Blink ما زال BLOCKED** — لم تتغير الأدلة: لا موارد محلية (2 CPU/~1.9 GB/~6 GB مقابل ≥8 CPU/≥30 GB/≥110 GB — تُحقق منها `tools/engine/preflight.sh` وتُخرج FAIL حاسمًا)، ولا `gh` CLI، ولا runner `engine-linux-x64` مسجلًا حتى الآن، ولا push مصرح.
- **`my-web-renderer` (المستودع المشار إليه) غير صالح كقاعدة بناء Blink** — 0 workflows، نظام بناء Chromium أُزيل بالكامل (موثق في README المستودع)، بين V8 **15.8.62.31** (لا يطابق 16.0.137 المُثبت عبر DEPS الجذر)، شجرته المحلية تحمل تغييرات Phase-1 غير محفوظة (4,795 ملفًا — تُركت كما هي). القرار والدليل: `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` §27.1.
- **ما اكتمل**: حزمة **Ultra Web Engine SDK** الحقيقية + متحقق إلزامي (`tools/sdk/pack_engine_sdk.py` / `verify_sdk_artifact.py`) — artifact `ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` (48,094,917 بايت، sha256 `d8daca6e…172496a`، `blink.status=NOT_BUILT`)؛ workflow `.github/workflows/ultra-engine.yml` اكتمل (build_v8/build_sdk/run_tests/build_blink + preflight + ccache) لكنه **لم يُنفَّذ على GitHub بعد**.
- **الإجراء الخارجي الوحيد لفك الحظر:** دفع الـ workflow + `tools/` إلى مستودع يملك المالك صلاحيات push له، تسجيل runner ذاتي باسم `engine-linux-x64` بمواصفات موثقة، ثم `workflow_dispatch` بـ`build_blink=true`. حتى ذلك: لا Blink، لا L2–L7، ولا «Ultra يدعم React/Vue».

ملحق 2026-11-29 (الجولة السابعة — الإطلاق على GitHub):

- **B-Blink (جديد/مُوثَّق): لا self-hosted runner** — `GET /repos/dopa851397-jpg/ultra-framework/actions/runners` → `total_count: 0`. Blink يبقى **BLOCKED** رسميًا حتى يوفر المالك جهازًا بالمواصفات (≥8 vCPU / ≥30 GB / ≥110 GB / Ubuntu 22.04–24.04 / وسوم `self-hosted, linux, x64, engine-linux-x64`). التعليمات: `docs/SELF-HOSTED-RUNNER-ENGINE.md`. تشغيل `build-blink` يدوي حصرًا ويفشل-سريعًا بدون `build-v8-linux-x64` أخضر في نفس الـ run (مثبت: run `46264449308`).
- **B-Quota (جديد): حصة artifacts/cache على مستوى الحساب مستنفدة** — كل الـ `upload-artifact` أصبح `continue-on-error` والدليل يُطبع في السجل؛ ccache موقوفة عمليًا. لا حذف قمت به من جانبي. الإجراء الخارجي الوحيد: انتظار 6–12 ساعة أو حذف المالك لمخلفات قديمة أو ترقية الخطة (إذن صريح).
- **B-l1-audit-CI**: تشغيل `46271356747` بنى V8 كاملًا على GitHub للمونوليث (`[2307/2307]`) و`V8 version 16.0.137` + smoke OK، ثم `l1_audit` فشلت بجذر وحيد `/home/user` (مضمّن في l1_audit.cpp) → أُصلحت بـ`current_path()` (`80ec28d`). محليًا l1_audit = **24/24**؛ على GitHub بانتظار أول تشغيل كامل أخضر (`46285080612`).
- **ما أُغلق/تقدّم هذه الجولة:** ultra-compat أخضر بالكامل (build/tests/MSV/compat-report) · MSV gate على ubuntu:20.04/GCC-10 أخضر · إلحاقات CI/README (time.hpp، AppContext، wayland/xkbcommon/glib deps، علة المسار obj/، GN pin e533b592، صلاحية exec للتدقيق، «workflow file issue» YAML) — كل علة بأدلة Run ID/سطر سجل، لا تخمين.
- **ما لم يتغير:** Blink غير مبني؛ L2–L7 كلها BLOCKED؛ لا DOM/CSS؛ لا React/Vue؛ hello-ultra لم تُشغَّل على CI (لا مرآة)؛ Windows/macOS (B9)؛ T3/Android (B5)؛ GPU/Tauri غير مقاسة؛ hello-html نحوي فقط.
- **الإجراء الخارجي الوحيد لفك كل الحظر المتعلق بـ Blink:** تسجيل الـ runner (المالك) ثم `build_blink=true`، بعيدًا عن أي hosted runner أو موارد مدفوعة بدون إذن كتابي.
