# ADR 003 MACOS LEGACY — macOS 12/11/10.15 — فرع Legacy؟ (دراسة جدوى Metal)

**الحالة:** Proposed · **التاريخ:** 2026-11-27

## السياق
- Chrome الحالي يتطلب macOS 13+؛ Electron كذلك (Ventura+). macOS 12 Monterey آخر تحديث أمني له انتهى 2024/2025؛ 11 Big Sur انتهى 2023.
- Metal 3 يتطلب عائلة Apple7 (A14/M1+) وعلى macOS 13 لأجهزة M-series؛ Metal 2 يعمل من macOS 10.13+.
- أجهزة Intel القديمة (Skylake وما قبل) بلا Apple-silicon families ⇒ أقصى مسار Metal 2/Mac2 (عبر MTLGPUFamilyMac2)، وبعضها بلا Metal أصلًا.
- NVIDIA Kepler على macOS: بلا دعم Metal 2 كامل، وانتهى عند macOS 11.

## الخيارات
A. MSV = macOS 13 (المقترح) — يتماشى مع upstream، تغطية Metal 2+3، Universal 2.
B. فرع legacy على Chromium M120-era لـ macOS 12: كلفة صيانة C++20 + فروع Skia/Dawn قديمة، عائد قليل (أجهزة Apple 2015-era).
C. مسار «Skia CPU فقط» على macOS 11/12 بدون WebGL: لا قيمة عملية لتطبيقات الويب الحديثة.

## القرار المقترح
A. macOS 12+ يُدرس مجددًا فقط إذا: (1) طلبته شريحة عملاء مؤسسية قابلة للقياس، (2) قبلت بها Apple SDK الحالي كهدف نشر، (3) وافقت على EOL معلن. وإلا: 10.15 وما دون = مرفوض تمامًا (لا Metal 3، لا أمان، لا upstream).

## النتائج
- جدول Metal الإلزامي: MSV يتطلب Metal 2؛ Metal 3/4 ميزات Apple7+ خلف feature gates؛ MetalFX pareil.
