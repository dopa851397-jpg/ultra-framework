# ADR 005 LINUX GLIBC228 — Linux flavor اختياري legacy-glibc228 (RHEL 8)

**الحالة:** Proposed (اختياري للمؤسسات) · **التاريخ:** 2026-11-27

## السياق
- Chrome الرسمي: Ubuntu 18.04+ (glibc 2.27!) وDebian 10+ (2.28) — لكن بناءات Chromium الحديثة تُبنى على Ubuntu 22.04 وتسحب GLIBC_2.35 فعليًا (شوهد في RPM Chromium 124: GLIBC_2.35).
- RHEL 8 = glibc 2.28 (Rocky/Alma)، RHEL 9 = 2.34. عملاء مؤسسيون كثيرون على RHEL 8 حتى 2029 (انتهاء كامل).
- Ultra stable مبني على sysroot Ubuntu 20.04 ⇒ glibc 2.31 ⇒ يكسر RHEL 8.

## الخيارات
A. لا legacy: RHEL 8 غير مدعوم؛ يُنصح بـ RHEL 9 / Rocky 9 (2.34) أو Debian 12.
B. flavor `legacy-glibc228` مبني على sysroot Rocky 8/Alpine? لا: CentOS 7 (2.17) مرفوض؛ Rocky 8 مقبول:
   - بناء V8/Skia بـ GCC 11 (متوفر بـ devtoolset-11) أو clang ثابت.
   - CI إضافي كامل لهذا الـ flavor؛ لا ميزات جديدة؛ قناة منفصلة («Ultra for RHEL 8»).
C. static musl build لـ Linux عام (portable واحد): V8 يتطلب glibc فعليًا في معظم المسارات؛ محاولات musl هشة — مرفوض.

## القرار المقترح
B كخيار مؤسسة اختياري بعد T4، بشرط: جهاز اختبار Rocky 8 فعلي في المختبر، بوابة objdump صارمة ≤ GLIBC_2.28، وEOL مرتبط بنهاية RHEL 8 (مايو 2029). A هو الافتراضي للجميع.

## النتائج
- تغطية مؤسسية حقيقية بلا إفساد القناة الرئيسية؛ الكلفة = flavor بناء + مختبر إضافي.
