# إعداد `engine-linux-x64` — Self-hosted Runner لبناء Ultra Web Engine (Blink)

> **الحالة (2026-11-29): غير موجود.** `GET /repos/dopa851397-jpg/ultra-framework/actions/runners` → `total_count: 0`.
> لا يُفترض وجوده، ولا يجوز تشغيل Blink على GitHub-hosted runners ولا على Larger Runners مدفوعة بدون إذن صريح من المالك.

هذا المستند هو **التعليمات المعيارية** لتسجيل الـ runner الذي يحتاجه `build-blink` في `.github/workflows/ultra-engine.yml`.

## 1) المتطلبات الموثقة (Hard — fail-fast في `tools/engine/preflight.sh --blink`)

| المورد | الحد الأدنى | ملاحظة |
|---|---|---|
| vCPU | ≥ 8 | البناء الفعلي (ninja) يتسارع خطيًا تقريبًا حتى ~32 نواة |
| RAM | ≥ 30 GB | رابط `blink` يستهلك ذاكرة كبيرة؛ أقل من ذلك يُجهض OOM |
| القرص الحر | ≥ 110 GB | DEPS كامل (~435 مدخل محلول) + كاش البناء |
| نظام التشغيل | Ubuntu 22.04 أو 24.04 x86-64 | مطابقة بيئة Chromium 44de5024 |
| الوصول | مستخدم غير جذري بـ sudo passwordless **أو** بدون sudo (كل الخطوات تتم بلا root) | لا يُشغَّل الـ runner كـ root |

## 2) التسجيل (المستودع فقط — لا على مستوى الحساب)

1. أنشئ **Runner registration token** عبر API (صالح ساعة واحدة):
   ```bash
   gh api --method POST repos/dopa851397-jpg/ultra-framework/actions/runners/registration-token --jq .token
   ```
   (يُكتب توكن التسجيل مرة واحدة في إعدادات الـ runner ثم يُتجاهل؛ لا تُودعه في المستودع أو في ملفات CI.)

2. نزّل حزمة الـ runner (x64) من صفحة الإعدادات:
   `Repo → Settings → Actions → Runners → New self-hosted runner → Linux x64`
   أو عبر API: `GET /repos/dopa851397-jpg/ultra-framework/actions/runners/downloads` للحصول على الرابط الحديث (لا تُثبّت إصدارًا قديمًا مكتوبًا يدويًا).

3. في الجهاز المستهدف (Ubuntu 22.04/24.04):
   ```bash
   mkdir -p ~/actions-runner && cd ~/actions-runner
   tar xzf actions-runner-linux-x64-*.tar.gz
   ./config.sh \
     --url https://github.com/dopa851397-jpg/ultra-framework \
     --token <TOKEN-ONCE> \
     --name engine-linux-x64 \
     --labels self-hosted,linux,x64,engine-linux-x64 \
     --work _work \
     --unattended
   sudo ./svc.sh install    # أو تشغيله يدويًا عبر ./run.sh حسب تفضيل المالك
   sudo ./svc.sh start
   ```

4. تحقق:
   ```bash
   gh api repos/dopa851397-jpg/ultra-framework/actions/runners \
     --jq '.runners[] | {name, os, status, labels: [.labels[].name]}'
   ```
   يجب أن تظهر `engine-linux-x64` بحالة `online` وبالوسوم الأربعة.

## 3) ما الذي سيحدث عندها فقط (وليس قبلها)

- `build-blink` في `ultra-engine.yml` **لا يبدأ** إلا يدويًا عبر `workflow_dispatch` مع `build_blink=true`،
  ويتطلب نجاح `build-v8-linux-x64` في نفس الـ run (ترتيب fail-fast موثّق في الملف).
- بدون الـ runner: الـ Blink يبقى **BLOCKED** ولا تُكتب أي نتيجة PASS في الوثائق — حتى لو نجحت كل البوابات الأخرى.
- بعد التسجيل والتشغيل الأخضر: تُعيد البوابات L2–L7 الفحص على الـ runner نفسه، وتُحدَّث `engine-lock.json` / `sbom.cdx.json` / تقرير Blink بالتجزئات الحقيقية.

## 4) أمن الـ runner (إلزامي)

- المستودع **خاص** — لا تفتح الـ runner لمستودعات عامة ولا تحوّله إلى مستوى الحساب (repo-scoped فقط).
- لا تخزّن على الجهاز توكنات شخصية؛ الـ runner يسحب الكود عبر مفاتيحه المؤقتة.
- تعطيل الـ runner عند انتهاء الغرض: `Repo → Settings → Actions → Runners → engine-linux-x64 → Remove` (أو `./remove.sh` بالجهاز).
- لا تُفعّل `ULTRA_ENABLE_HELLO_ULTRA` أو `ULTRA_LAB_ENABLED` إلا بمراجعة المالك؛ لا تعمل هذه الوظائف بدون متغيرات/أسرار واعية.

## 5) بدائل مرفوضة (بدون إذن مكتوب)

- GitHub-hosted `ubuntu-*` للبناء الكامل: غير كافٍ (RAM/قرص/زمن) و"أكبر" بدون Blink حقيقي = انتهاك بوابة الموارد.
- Larger Runners المدفوعة: تتطلب إذنًا صريحًا وتمويلًا من المالك — لم يُمنح.
- البناء على مضيف التطوير الحالي (2 CPU / ~1.9 GB / ~6 GB): مجرَب — PREFLIGHT=FAIL، ولا يجوز افتراض غير ذلك.

## 6) ما يمنع تسجيل الـ runner (قرار المالك فقط)

- عدم توفر جهاز/VM بالمواصفات أعلاه.
- عدم الرغبة في إبقاء جهاز يعمل بانتظام.
- عندها يبقى Blink **BLOCKED — موقوف على قرار المالك وحاجته لجهاز بالمواصفات**؛ كل ما عدا ذلك (CI الأخضر، SDK=V8 فقط، L1) مثبت بالأدلة في تواريخه.
