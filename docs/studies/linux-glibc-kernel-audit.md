# تدقيق glibc/kernel — المنهج، والبيانات الأساسية، والأداة الإلزامية في CI

**التاريخ:** 2026-11-27

## 1. المبدأ
الحد الأدنى لـ Linux = **أكبر رمز `GLIBC_*` يستدعيه الناتج الفعلي** (وليس إصدار التوزيعة أو النواة). يُقاس بـ:
```bash
objdump -T ultra_bin | grep -oE 'GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?' | sed 's/GLIBC_//' | sort -Vu | tail -1
```
كما تُفحص `GLIBCXX_*` (libstdc++) و`CXXABI_*`: أي منهما أعلى من Ubuntu 20.04 يكسر MSV (Ubuntu 20.04 = glibc 2.31 / GLIBCXX 3.4.28 / CXXABI 1.3.12؛ Debian 11 مطابق تقريبًا).

## 2. مرجعيات التوزيعات (حقيقة)
| التوزيعة | glibc | GLIBCXX (libstdc++) | kernel | حالة Ultra stable |
|---|---|---|---|---|
| Ubuntu 18.04 | 2.27 | 3.4.25 | 4.15 | ✗ (دون MSV؛ Chromium 124 ربط 2.32/2.33/2.34) |
| Ubuntu 20.04 | **2.31** | **3.4.28** | 5.4 | ✓ MSV |
| Ubuntu 22.04 | 2.35 | **3.4.30** (libstdc++-12) | 5.15 | ✓ |
| Debian 10 | 2.28 | 3.4.25 | 4.19 | ✗ |
| Debian 11 | **2.31** | **3.4.28** | 5.10 | ✓ MSV |
| Debian 12 | 2.36 | 3.4.30 | 6.1 | ✓ |
| Debian 13 | 2.41 | **3.4.33** (libstdc++-14) | 6.12 | ✓ |
| Fedora 39/42 | 2.38/2.41 | 3.4.32 / 3.4.33 | 6.5/6.14 | ✓ |
| Rocky/RHEL 8 | 2.28 | 3.4.25 | 4.18 | ✗ stable / ✓ legacy-glibc228 (ADR-005) |
| Rocky/RHEL 9 | 2.34 | **3.4.29** (libstdc++-11) | 5.14 | ✓ |
| openSUSE 15.5/15.6 | 2.31 | 3.4.29 | 5.14 | ✓ |
| Arch | rolling | rolling | rolling | ✓ (طبقًا للمختبر) |

> ملاحظة دقيقة: GLIBCXX الدقيق يتبع libstdc++ المشحون مع كل توزيعة؛ القاعدة العملية: ابنِ Ultra على sysroot يضمن سقف GLIBCXX ≤ 3.4.28 (Ubuntu 20.04 / Debian 11) ليعمل على كل ما فوقه.

## 3. لماذا ليس glibc 2.28 أو أدنى كـ MSV رئيسي
- بناء V8/Skia الحديث (C++20) بـ libstdc++ من gcc-9 (Ubuntu 20.04) أو أعلى مريح؛ gcc-8 (Debian 10/Rocky 8) يتطلب devtoolset-11/clang-ثابت ⇒ كلفة flavor منفصل (ADR-005).
- Ubuntu 18.04 انتهى أمنيًا (2023)؛ Debian 10 انتهى (2024) ⇒ دعمها يخالف مبدأ الأمان.

## 4. النواة (الحد التشغيلي الفعلي)
- sandbox Chromium: X11/Wayland لا يهم النواة مباشرة؛ المؤشرات: unprivileged userns (4.x كافٍ؛ على RHEL 8 معطل افتراضيًا ⇒ fallback SUID sandbox أو --disable-setuid-sandbox؟ لا — يوثق ويمنع مع رسالة).
- kernel < 4.19 = NOT TESTED؛ 4.19+ (Debian 10 LTS kernel, Ubuntu 18.04 HWE) يعمل تقنيًا لكنه غير مدعوم رسميًا. MSV التشغيلي الموصى: **5.4+** (Ubuntu 20.04) — يظهر كـ NOT TESTED للنواة 4.x.

## 5. خيارات البناء لـ «مكتبات نظام أقدم»
1. **sysroot قديم** للبناء (Ubuntu 20.04 Docker/mock/PPA sysroots) — المسار الأساسي.
2. **روابط ثابتة** لكل ما ليس ABI-مستقرًا حرجًا (libc++, ICU data, harfbuzz, woff2, brotli, zlib) — مسموح؛ **لا** يُربط glibc/libstdc++/OpenSSL(NSS-داخلي) ثابتًا كاملًا على Linux (مشاكل nss/locale) — يُربط glibc ديناميكيًا بسقف 2.31.
3. تجميع رموز: `-fvisibility=hidden` + version script `ultra.map` يحدد الرموز المصدرة — يمنع التسريب العرضي لرموز libstdc++ داخلية.
4. AppImage/Flatpak يُبنى على نفس sysroot 20.04؛ deb يستهدف focal+؛ rpm يُبنى على Rocky 8 (legacy) أو Rocky 9؛ **لا PPA إلزامي** — الكود المصدري متاح للبناء على أي توزيعة glibc ≥ 2.31.

## 6. بوابة CI الإلزامية (مرفقة)
`tools/audit-glibc-symbols.sh <binary> <max-glibc e.g. 2.31>` يفشل البناء عند تجاوز السقف — يعمل على كل flavor. تُشغّل أيضًا على `.so` plugins. تفشل المهمة الليلة مع تفاصيل الرموز المخالفة وقائمة الحزم المحتملة المسببة.