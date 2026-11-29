# ENGINE-BUILD-RUNBOOK — من "BLOCKED" إلى نافذة hello-html حقيقية

> الجمهور: مالك المشروع (`dopa851397-jpg`). هذه الورقة تنفذ **الإجراء الخارجي الوحيد** الباقي،
> وتوثيق ما يجب تسجيله قبل وبعد. لا تتضمن أي خطوة تعمل على مضيف التطوير المحدود (2 CPU/2 GB) — كل بناء Blink يحدث على الـ runner.

## 0) قبل البدء — الحالة المتوقعة (2026-11-29)
- `.github/workflows/ultra-engine.yml` جاهز وتم التحقق من بنيته (YAML) — لكنه **لم يُشغَّل مرة واحدة على GitHub** (لا `gh` CLI على مضيف التطوير، ولا push مصرح).
- `tools/engine/preflight.sh --blink` يخرج FAIL هنا (2<8 CPU، ~1<30 GB، ~6<110 GB) — هذا مقصود.
- حزمة **Ultra Web Engine SDK** موجودة ومُتحقق منها (انظر `docs/ENGINE-MANIFEST.md §12`) — لا تتضمن Blink بعد (`blink.status=NOT_BUILT`).
- `v8_js_tests` + `l1_audit` 24/24 + UBuild 9/9 — خضراء.

## 1) ادفع الـ workflow إلى مستودع قابل للدفع
المسار المرجح: مستودع `ultra-framework` نفسه بعد تحويله إلى git (أو أي مستودع يملك المالك عليه push وبه `tools/`).
`my-web-renderer` **لا يستخدم كشجرة بناء** (انظر REPORT §27.1) — يمكن نسخه إليه كملف توثيقي فقط إن رغب المالك (لن يبني منه شيء).

```
git add .github/workflows/ultra-engine.yml tools/engine tools/sdk v8_ultra
git commit -m "engine: Blink CI pipeline (manual, preflight-guarded)" && git push
```

## 2) سجّل الـ runner الذاتي `engine-linux-x64`
مواصفات إلزامية (الحد الأدنى — preflight يرفض أقل منها): **8 vCPU · 30 GB RAM · 110 GB قرص حر · Ubuntu 22.04/24.04 x86_64 · sudo · اتصال ≥ غيغابت مستقر لساعات**.
الخطوات القياسية: Settings → Actions → Runners → New self-hosted runner → Linux → نفّذ أوامر التكوين مع التسميات `self-hosted,engine-linux-x64` → شغّل الـ service.
لا تُفعّل runners مدفوعة أو عامة دون إذن صريح.

## 3) شغّل البناء
Actions → `ultra-engine` → Run workflow (`workflow_dispatch`):
| المدخل | القيمة | لماذا |
|---|---|---|
| `build_v8` | `true` | يعيد بناء V8 في جلسة مستقلة وبين موثق |
| `build_sdk` | `true` | يحزم Engine SDK + يتحقق منها فور البناء |
| `run_tests` | `true` | v8_js_tests + l1_audit (24/24 مطلوب حرفياً) |
| `build_blink` | `true` | **الخطوة الفاصلة** — build-blink (720 دقيقة timeout) |

البناء الأول يستغرق **6–14 ساعة** حسب الـ runner. التسلسل: preflight → apt+depot_tools → `gclient sync --nohooks --no-history -r src@44de5024` → تحقق rev-parse (src + src/v8 == 3cf8db6c) → gn gen (cc_wrapper=ccache) → `v8_monolith d8` → smoke `d8 --version` (16.0.137) → `blink_platform blink_bindings blink_core` → sha256 manifests.

## 4) ماذا يُسجَّل بعد اللون الأخضر (إلزامي)
1. `d8 --version` و`git -C src/v8 rev-parse HEAD` من السجل.
2. `artifacts-sha256.txt` (monolith + كل `libblink_*.a`) — تُلحق في `docs/ENGINE-MANIFEST.md` و`tools/engine/engine-lock.json` (قسم blink يوثّق commit + تاريخ البناء الأخضر).
3. `blink-build-manifest.json` و`blink-build.log` — يحفظان كـ artifact (لا يُرفع محتوى Chromium إلى git أبدًا).
4. تحديث `sbom.cdx.json` (مكوّن blink/chromium) و`THIRD-PARTY-NOTICES-ENGINE.md` (THIRD-PARTY-NOTICES الخاص بـ Chromium — البند 3).
5. إعادة حزم **Engine SDK بمكتبات Blink**:
   ```
   python3 tools/sdk/pack_engine_sdk.py --v8-root <src> \
     --blink-libs '<src>/out/Release/obj/third_party/blink/**/libblink_*.a' --require-blink
   python3 tools/sdk/verify_sdk_artifact.py --artifact <الناتج>
   ```
   يجب أن يتحول `blink.status` إلى `LINKED` داخل MANIFEST.json — وإلا فالـ packaging فاشلة.
6. نشر tarball كـ **GitHub Release** (أو الاحتفاظ به artifact خاصًا) — إعادة البناء للاستهلاك ممنوعة.

## 5) الوصول إلى L2 (hello-html في نافذة Ultra + ReadbackRGB24)
بعد توفر Engine SDK بـ `blink.status=LINKED`:
1. تنفيذ `blink_ultra/ARCHITECTURE.md` — Adapter (IRuntime) ثم BlinkAdapter فوق `blink::LocalFrame/Page/Document`.
2. `apps/hello-html/` تُحمَّل عبر `file://` أولًا — نافذة UPAL مرئية.
3. الأدلة المطلوبة (§17 من REPORT): سجل التشغيل، إصدارات Blink/V8، لقطات شاشة للنافذة، نتائج ReadbackRGB24، معلومات GPU/soft-ras، إثبات أن المسار هو Blink داخل Ultra (ليس متصفحًا خارجيًا ولا محاكاة).
4. ملء `apps/hello-html/HELLO-HTML-ACCEPTANCE.md` (16 فحصًا) — التوقيع فقط بالنواتج الحقيقية.
5. تحديث `REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` §25/§27 — L2 → **BUILT+LINKED+RUNNING+TESTED** فقط بالأدلة.

## 5-bis) RTL/العربية — شرط لا تهاون
hello-html عربي/RTL؛ القبول يشمل تشكيل HarfBuzz وBiDi وأرقام CSS. أي قصّ نص أو انعكاس معطوف = فشل L2 حتى لو "ظهرت" الصفحة.

## 6) إن فشل البناء
- فشل preflight → لا تحكم الضغط — الـ runner لا يفي بالحدود.
- فشل في rev-parse v8 → بين المصدر تغيّر أو DEPS الجذر — لا تستبدل البين محليًا؛ راجع `blink-build-lock.json` وارفع تقريرًا.
- فشل ninja بسبب ذاكرة → زاده إلى ≥32 GB (المحدد المعتمد)؛ لا تُسقط أهداف blink_core لتسريع.
- أي فشل آخر: أرفق `blink-build.log` — لا تُضعف التحذيرات ولا تُعطّل التحقق.

## 7) ممنوعات ثابتة
لا `git push` إلا بإذن المالك؛ لا رفع شجرة Chromium إلى git؛ لا ادعاء L2+ قبل الأدلة؛ QuickJS يبقى الافتراضي حتى تكتمل بوابات blink_ultra.

---

## ملحق (2026-11-29، الجولة السابعة) — المسار القانوني للـ Workflow + أمن المفاتيح

**المسار القانوني الآن:** `.github/workflows/ultra-engine.yml` و`.github/workflows/github-actions-ucl.yml` (نُقلا من `ci/` — GitHub لا يرى أي شيء خارج `.github/workflows/`). كل المراجع في الوثائق حُدّثت. التسلسل التنفيذي للمحرك صار مفروضًا هندسيًا: `build-blink` الآن `needs: build-v8-linux-x64` — بلا V8 + L1 أخضرَين لا يبدأ Blink أصلًا (مع `build_v8=false` يُتخطى build-blink عمدًا، بحسب التصميم fail-fast).

**حادثة أمان (يجب التصرف حيالها الآن):** شارك المالك في محادثة المهمة مفتاح وصول شخصي (PAT) كامل الصلاحيات. القواعد:
1. لم يُستخدم المفتاح في هذا المشروع إطلاقًا (لا قراءة ولا تحقق ولا Push)، ولم يُكتب في أي ملف — فحص الأنماط (`ghp_`, `github_pat_`, `AKIA`, المفاتيح الخاصة…) على الشجرتين نظيف.
2. لأن المفتاح انكشف، **يجب إلغاءه فورًا**: Settings → Developer settings → Personal access tokens → Delete. ثم توليد مفتاح جديد بأقل صلاحيات (`repo` أو `workflow` فقط) وعمر قصير عند الحاجة الفعلية، أو استخدام `gh auth login` التفاعلي.
3. لا تُضع أي PAT في ملفات المستودع أو في workflow — القوالب هنا تستخدم `GITHUB_TOKEN` المدمج بـ `contents: read` فقط، والأسرار (إن لزم الأمر مستقبلًا) تُضبط في Settings → Secrets ولا تُمرّر عبر logs.

**حالة git للمستودع (وقت كتابة هذا الملحق):** `ultra-framework` **ليس مستودع git** بعد — انظر `docs/ENGINE-CI-PREP-2026-11-29.md` لقائمة الملفات المقترحة للـ commit الأول وأوامر التهيئة الجاهزة للنسخ. لا commit ولا push نُفّذ.

---

## ملحق 2026-11-29 — الإطلاق على GitHub (أدلة تشغيل حقيقية)

- المستودع: `https://github.com/dopa851397-jpg/ultra-framework` — **PRIVATE** · الفرع `main` · آخر ما دُفع حتى وقت هذا الملحق: `80ec28d` (l1_audit base_dir محمول).
- workflows النشطة: **ultra-compat** · **ultra-engine**.
- **ultra-compat — أخضر بالكامل**: run `46285080622` (success) — `build-and-test-linux` ✅ (UBuild: 8 وحدات + 7 اختبارات + ultra_window) · `msv-symbol-gate-ubuntu2004` ✅ (GCC 10 + glibc 2.31 / GLIBCXX 3.4.28 / CXXABI 1.3.12 + symbol audit) · `compat-report` ✅. التشغيل السابق `46264275736` صدر قبل push اللقطة الأخيرة وكانت النتيجة نفسها.
- **ultra-engine**: `blink-prepare-audit` ✅ success في كل تشغيل (sparse checkout عند `44de5024…`). `build-v8-linux-x64`:
  - تشغيل `46262351250` → فشل ترجمة GN (clang 18 لا يجمع `<expected>` + انحراف pin GN غير موثق `5471d517`).
  - تشغيل `46263281071` → GN بُني بنجاح (pin `e533b592` مطابق DEPS + مترجم llvm-build المثبَّت) → فشل `gn gen` (لا glib-2.0).
  - تشغيل `46264034119` → **V8 بُني كاملًا `[2307/2307]`، `V8 version 16.0.137`، `d8 smoke: ok 2`** ثم فشل عند `test -f …/out/Release/libv8_monolith.a` — **علة مسار من حرف واحد**: الصحيح `out/Release/obj/libv8_monolith.a`.
  - تشغيل `46271356747` (بعد التصحيح) → كل المراحل حتى `Run engine checks` خضراء: ninja كاملة · `libv8_monolith.a` عُثر عليها في obj/ · `V8 version 16.0.137` ✅ · d8 smoke ✅ · `libultra_v8core.a` بُنيت ✅ · `v8_js_tests` PASS ✅ · ثم `l1_audit`: 23/24 PASS — الفشل الوحيد `[module-eval] base_dir does not exist: /home/user` (مسار جهاز التطوير مضمّن حرفيًا).
  - `80ec28d`: base_dir أصبح `std::filesystem::current_path()` → تشغيل `46285080612` يعيد بناء المحرك مرة أخرى (انظر Run النهائي في سجل التزامن).
- إعادة بناء V8 كاملة على GitHub-hosted runners تستهلك **~2–2.5 ساعة**؛ ccache موقوفة عمليًا حتى تُحل حصة التخزين على مستوى الحساب (كل تشغيل يرى ذاكرة كاش باردة/مرفوضة).
- artifacts: الحصة مستنفدة على مستوى الحساب (تحقق API: `total_count=0` في الريبوين) — كل `upload-artifact` أصبح `continue-on-error` والدليل يُطبع في السجل (`Print test report + SBOM to log`).
- `workflow_dispatch` مع `build_v8=false, build_blink=true` (run `46264449308`) = **نجح وتخطّى Blink بالكامل** — fail-fast للترتيب `build-blink needs build-v8-linux-x64` مثبت.
- لا runner ذاتي `engine-linux-x64` (`total_count: 0`) → **Blink BLOCKED**؛ التعليمات في `docs/SELF-HOSTED-RUNNER-ENGINE.md`. لا تطلق `build_blink=true` بدون الجهاز الموثق.
- hello-ultra-end-to-end: skipped بتصميم (لا مرآة my-web-renderer). nightly-physical-lab: skipped بتصميم (لا ULTRA_LAB_ENABLED).
