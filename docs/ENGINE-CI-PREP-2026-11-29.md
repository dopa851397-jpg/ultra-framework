# ENGINE-CI-PREP — تدقيق جاهزية Ultra Engine لـ GitHub Actions (2026-11-29، الجولة السابعة)

> المستودع: `ultra-framework` (لم يُنفَّذ أي commit/push؛ `.git` تهيئة محلية فقط لأغراض الفحص).
> المستودع المرافق `my-web-renderer`: **لم يُمَس** — تغييراته المحلية (Phase-1) محمية بالكامل.

## 1) الفحص المنفّذ

| البند | النتيجة |
|---|---|
| قراءة `ENGINE-BUILD-RUNBOOK.md` و`ci/engine-build.yml` (نقلت إلى `.github/workflows/ultra-engine.yml`) و`tools/engine/preflight.sh` و`tools/sdk/pack_engine_sdk.py` و`tools/sdk/verify_sdk_artifact.py` و`tools/engine/engine-lock.json` و`docs/ENGINE-MANIFEST.md` و`docs/SDK-ARCHITECTURE.md` و`docs/blockers.md` | تمت — وكل مراجع `ci/…` حُدّثت إلى المسار القانوني |
| `git status --short` / `git diff --stat` / `--cached` في **my-web-renderer** | **4,795 ملفًا متغيرًا: 4,792 محذوفة** (4,789 تحت `icu/` + `REACHABLE.txt`، `REMOVED.txt` (34 MB)، `UNREACHABLE.txt` — حذف نصوص السجل)، **3 معدّلة** (وضع الملف فقط، 0 أسطر: `icu/scripts/make_data_assembly.py` · `icu/source/common/rbbicst.pl` · `icu/source/i18n/regexcst.pl`)، **0 جديدة، 0 مرحلة (cached)، 0 في staging** |
| `ultra-framework` git؟ | **لا — لم يكن مستودع git**. أُنشئت `.git` محلية (`git init -b main`) لتمكين الفحص فقط؛ لا commit ولا push نُفّذ؛ لم يُضف أي ملف إلى staging |
| ملفات >10 MB في الشجرة | `build/*` (ثنائيّات مبنية — يتجاهلها git) · `sdk-dist/*` (مولّد — أُضيف للتجاهل) · **`registry/blobs/cf89…8200.tar.gz` (12 MB — حُسم: مستبعدة من git، تُبقى محليًا، §4)** |
| ملفات حساسة/أسرار | **لا شيء على القرص**: لا `ghp_`/`github_pat_`/`AKIA…`/`BEGIN PRIVATE KEY`/`.env`/`*.pem`/`*.key`/`id_rsa` في أي من الشجرتين |
| فحص YAML | كلا الـ workflows صالحان (jobs والأدوار أدناه) |
| تطابق الأربطة | Chromium `44de5024…` ⇐ engine-lock = blink-build-lock = workflow env؛ V8 `3cf8db6c…` (16.0.137) ⇐ الثلاثة نفسها؛ GN `e533b592…` = lock = workflow؛ ICU `d3c612f4` = DEPS الجذر؛ SBOM يحوي V8 16.0.137 |
| ما الذي سيُضاف لو شُغّل `git add .` | **309 ملف · ≈17.6 MB** (تفصيل §4) — بعد تحديث `.gitignore` هذه الجولة (أُضيف `sdk-dist/`, `.ccache*/`, `.env*`, مفاتيح، `.netrc`, `secrets/`, والمخرجات الآلية `/ultra-frame.ppm`, `/ultra-report.json`, `/ultra-ucl-report.json`, `/ultra-app-demo-ucl.json`) |

## 2) ما تغيّر هذه الجولة (كله محلي، بلا commit/push)

1. **`.github/workflows/` أُنشئت** ونُقلا إليها:
   - `ultra-engine.yml` (كان `ci/engine-build.yml`) — GitHub لا يرى `ci/**` إطلاقًا. تعديلات: المسار في `on.push.paths`؛ تعليق الترتيب؛ **`build-blink` صار `needs: build-v8-linux-x64`** (fail-fast — بلا V8+L1 أخضرَين لا يبدأ Blink)؛ `timeout-minutes: 180` (v8) و`30` (blink-prepare-audit)؛ تعليق يوثّق سلوك `build_v8=false` (تخطي build-blink عمدًا).
   - `github-actions-ucl.yml` (كان `ci/github-actions-ucl.yml`) — سلوكه كما هو؛ أُضيفت مهل زمنية للوظائف الخمس (60/60/30/15/120 دقيقة).
2. **`.gitignore`** استُكمل (انظر الجدول أعلاه).
3. **كل المراجع** إلى المسارين القديمين تحدّثت آليًا في 24+ ملفًا (docs/README/REQUIREMENTS/blink_ultra/preflight.sh).
4. **`docs/ENGINE-BUILD-RUNBOOK.md`** أُضيف إليه ملحق: المسار القانوني + حادثة تسريب PAT (لم يُستخدم ولم يُخزَّن؛ **يجب إلغاءه**).
5. لم يُمَس: `my-web-renderer/` (4,795 ملف)؛ `.git` في أي مكان غير ultra-framework؛ أي ملف ثالث؛ لا `git reset/clean/checkout/stash`؛ لا `git push`.

## 3) نتائج الاختبارات (هذه الجولة)

| الاختبار | النتيجة |
|---|---|
| YAML parse كلا الـ workflows | PASS (jobs: ultra-engine = build-v8-linux-x64 / blink-prepare-audit / build-blink؛ ucl = 5 وظائف) |
| تطابق الأربطة (سكربت فحص آلي) | 7/7 PASS (بعد تصحيح فحص SBOM: `44de5024` **لا** يوجد في SBOM عمدًا — Blink غير مبني؛ سيُضاف بعد أول build-blink أخضر) |
| `tools/engine/preflight.sh --blink` | FAIL حاسم (2<8 CPU، 1<30 GB، 6<110 GB) — السلوك المطلوب على هذا المضيف |
| `tools/engine/preflight.sh --v8` | FAIL (RAM 1<2 GB؛ disk 6<12 GB) — المضيف لا يبني من جديد؛ مخرجات V8 موجودة مسبقًا |
| `tools/engine/preflight.sh --sdk` | FAIL (disk 6<10 GB) |
| `python3 tools/uboot/uboot.py test` (الكاملة) | **9/9 PASS** — `/home/user/ultra-framework/build/test-report.json` |
| `tools/engine/l1_audit` | **24/24 PASS** (`=== L1-AUDIT-SUMMARY passed=24 failed=0 ===`) |
| `python3 tools/sdk/verify_sdk_artifact.py --artifact build/engine-sdk-dist/ultra-engine-sdk-linux-x64-16.0.137+3cf8db6.tar.gz` | **VERIFY-ENGINE-SDK-RESULT=PASS** · sha256 `d8daca6e…172496a` · `blink.status=NOT_BUILT` |
| اختبار تشويه (بايت واحد) | FAIL كما يجب (من الجولة السابقة، موثّق) |
| `v8_js_tests` ضمن UBuild | PASS |

**لم يُبنَ Blink — لا تتوفر موارد ولا runner؛ لا يُدَّعى أي شيء بخلاف ذلك.** نجاح Preflight ليس دليل بناء Blink.

## 4) ملفات commit المقترحة (309 ملف · ≈17.6 MB) — ولا يُنفَّذ شيء قبل مراجعتك

**الاستبعادات (متعمدة، عبر .gitignore — تُبقى الملفات على القرص، لا تُحذف):**
`build/` · `out/` · `sdk-dist/` (45 MB مولّد) · `v8_ultra/core/build/` (*.a) · `*.o` · `*.stamp` · `.ccache*/` · `.cache/` · `/ultra-frame.ppm` (capture 640×360) · `/ultra-report.json` · `/ultra-ucl-report.json` · `/ultra-app-demo-ucl.json` · `.env*` · `*.pem/*.key/*.p12` · `.netrc` · `secrets/` · `my-web-renderer/`

**التوزيع حسب النوع:** third_party 67 · docs 66 · core 24 · tools 21 · apps 19 · ucl 16 · net 12 · gfxvulkan 12 · upal 9 · tests 8 · js 8 · webrt 7 · sdk 6 · gfx 6 · v8_ultra 5 · blink_ultra 5 · registry 2 (حُسم (2026-11-29): **`registry/blobs/` مستبعدة من git** (binary قابل لإعادة التوليد: `tools/sdk/pack_sdk.py` + `registry.py add`) — تُبقى محليًا فقط، انظر `registry/README.md`.

**التقسيم المقترح (commitان) — أو commit واحد إن أردت:**
- Commit 1 «import: قاعدة أولية» — كل شيء ما عدا قائمة "تجهيز المحرك" أدناه.
- Commit 2 «engine: تجهيز GitHub Actions + Blink pipeline + Engine SDK» —
  `.github/workflows/ultra-engine.yml` · `.github/workflows/github-actions-ucl.yml` · `.gitignore` ·
  `tools/engine/preflight.sh` · `tools/engine/build_l1_audit.sh` · `tools/engine/engine-lock.json` ·
  `tools/sdk/pack_engine_sdk.py` · `tools/sdk/verify_sdk_artifact.py` ·
  `v8_ultra/core/ultra_v8_core.cpp` · `tools/engine/l1_audit.cpp` ·
  `docs/ENGINE-BUILD-RUNBOOK.md` · `docs/ENGINE-CI-PREP-2026-11-29.md` · `docs/ENGINE-MANIFEST.md` ·
  `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` · `docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md` ·
  `docs/SDK-ARCHITECTURE.md` · `docs/blockers.md` · `docs/blockers/blockers-2026-11-27.md` ·
  `docs/THIRD-PARTY-NOTICES-ENGINE.md` · `docs/testing/web-smoke-test-status.md` · `docs/platforms/PLATFORM-STATUS.md` ·
  `README.md` · `REQUIREMENTS.md` · `blink_ultra/README.md` · `sbom.cdx.json`

الأوامر الجاهزة (لا تُنفذ قبل موافقتك الصريحة):
```bash
cd /home/user/ultra-framework
git status                          # راجع القائمة كاملة أولًا
git add .
git status                          # تأكد أن registry/blobs غير مضافة (مستبعدة عبر .gitignore)
git commit -m "import: Ultra Framework — قاعدة المصدر الأولى (2026-11-29)"
# أو التقسيم:
git add .
git reset -- .github .gitignore tools/engine tools/sdk v8_ultra sbom.cdx.json \
  docs README.md REQUIREMENTS.md blink_ultra/README.md
git commit -m "import: Ultra Framework — قاعدة المصدر الأولى (2026-11-29)"
git add .github .gitignore tools/engine tools/sdk v8_ultra sbom.cdx.json \
  docs README.md REQUIREMENTS.md blink_ultra/README.md
git commit -m "engine: تجهيز GitHub Actions + خط Blink على CI + Ultra Web Engine SDK"
```
ثم (بعد إنشاء المستودع على GitHub وضبط remote):
```bash
git remote add origin <git-url-الجديد>
git push -u origin main
```

## 5) ما يمنع GitHub Actions من العمل (خارجي — قرارك)
1. رفع هذه الشجرة إلى مستودع GitHub (لا push نُفّذ من هنا؛ ولا gh CLI؛ ولا مفتاح يُستخدم).
2. الـ runners: `ultra-engine.yml` يستخدم `ubuntu-24.04` (V8/تدقيق) و**`[self-hosted, engine-linux-x64]`** لبناء Blink (غير موجود هنا — لا يمكن التحقق من تسجيله) — يجب تسجيل runner ≥8 vCPU/≥30 GB RAM/≥110 GB قرص، أو Larger Runner مدفوع (يتطلب إذنًا صريحًا منك — لا تُفعَّل هنا).
3. تفعيل `build-blink` يتطلب `workflow_dispatch` بـ`build_blink=true` بعد خضرة سلسلة V8/L1.
4. مفتاح PAT المُسرَّب: **إلغاء فوري** (انظر RUNBOOK ملحق الجولة السابعة).
