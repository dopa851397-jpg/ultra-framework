# Ultra Remote Build — تصميم اختياري (لم يُنشر، لم يُختبر على خادم حقيقي)

> **الحالة: تصميم Phase 7/3 — كود التوزيع موجود ومُختبَر محليًا؛ النشر الفعلي (خادم CI/CD مستضاف + توقيع) لم يتم ولن يُدّعى أنه تم.**

## 1) المبدأ
بناء المحرك على مضيف قوي أو CI **مرة واحدة** لكل إصدار محرك، ثم توزيع SDK الناتج عبر registry.
التطبيقات **لا تحتاج** Remote Build إطلاقًا — التثبيت من أي registry (أو حتى مجلد محلي `--from`) يكفي.

## 2) المكونات

| المكوّن | هذا المستودع اليوم | في النشر الكامل |
|---|---|---|
| Build Host | `tools/engine/engine_build.py` على مضيف ≥16–32 GB | CI runner معزول (k8s ephemeral / bare metal) |
| Artifact Registry | `tools/registry/registry.py` + `registry/` محلي | نفس الكود على object storage (index.json + blobs/) خلف CDN، أو OCI registry |
| التوزيع | `ultra sdk install linux --from <dir\|https>` — **يعمل ويُختبر** (محلي) | نفس الأمر مع `--from https://…` |
| سلامة | sha256 لكل ملف في sdk.json + لكل blob + index.json | + توقيع cosign/gpg + SLSA provenance attestation |
| الإصدارات | اسم الحزمة يحمل `<ver>-<plat>-<arch>` | + قنوات stable/beta/edge |
| التحديثات | `ultra sdk install` يعيد التثبيت عند تغيّر الإصدار | + إشعار "SDK جديد متاح" في doctor (اختياري) |

## 3) تدفق البناء الموثوق المقترح (CI)

```yaml
# (مستند تصوري — ملف CI الحالي لم يُعدَّل)
engine-build:
  steps:
    - engine_build.py preflight          # بوابة الموارد — فشل صريح إن لم تكتمل
    - engine_build.py fetch              # pinned commits — rev-parse إلزامي
    - engine_build.py build              # gn/ninja داخل بيئة معزولة
    - engine_build.py stage              # staging فعلي — يرفض "لا شيء"
    - pack_sdk.py --out-dir sdk-dist     # نفس الأداة المختبرة محليًا
    - registry.py add registry sdk-dist/ultra-sdk-*.tar.gz
    - registry.py verify registry
    - (future) cosign sign-blob + provenance attestation  # غير موجود بعد
```

## 4) نموذج الثقة والخصوصية (غير قابل للتفاوض)

- **لا تُرسل ملفات مشاريع المستخدم ولا env ولا tokens إلى أي build host.** Remote Build يبني **المحرك** فقط — التطبيقات تُبنى محليًا.
- التثبيت يرسل GET عامًا لا يحمل هوية (لا Authorization header في الكود الحالي).
- Stub المخاطر: تسمّم registry → كل ملف sha256-مقاس عند التثبيت واستقلال `.ultra-installed.json`؛ Integrity FAIL ⇒ الحزمة تُرفض ولا تُفك.
- التحديث المدفوع من طرف مالك الحزمة يتطلب: مراجعة يدوية + `registry verify` + CI أخضر — لا تحديث تلقائي صامت.
- بيئة CI: secrets فقط لنشر الحزمة (cosign key)، لا تُشارك مع بناء التطبيقات، ولا تُستدعى إلا من فرع الإصدارات.

## 5) Offline-first
بعد `ultra sdk install` مرة واحدة يعمل كل شيء دون شبكة: create/build/dev/pack/clean/cache — لا طلب شبكة في أي منها (مقصود، ومختبر §9 من `tests/sdk/sdk_flow_test.sh`).

## 6) التكلفة المقدرة للبناء (أهداف لا وعود — تُقاس عند أول تشغيل CI)

| المهمة | RAM متوقعة | Disk | زمن متوقع |
|---|---|---|---|
| V8 (v8_monolith + torque + mksnapshot) | 8–16 GB | ~40 GB | 1–3 ساعات (2–8 vCPU) |
| Blink (blink_core + blink_bindings + gen) | 16–32+ GB | ~60+ GB | 2–6 ساعات |
| SDK pack من نواتج staged | < 2 GB | < 2 GB | ~3 دقائق (مقاس: 149.8 s لترجمة 494 كائنًا على مضيف ضعيف) |

## 7) ما قبل أي نشر فعلي (checklist ملزمة)
1. مضيف بناء بموارد كافية + `preflight` أخضر.
2. مراجعة أمنية مستقلة للبايبلاين الناشر (لا secrets في السجلات، canonical URLs فقط).
3. اختيار آلية توقيع (cosign أو gpg) موثقة في THIRD-PARTY وSBOM.
4. إعلان القنوات والأرقام (stable/beta) في `docs/platforms/PLATFORM-STATUS.md`.
5. إعادة قياس التكلفة والزمن وتوثيقهما في `docs/performance/MEASUREMENTS.md`.
