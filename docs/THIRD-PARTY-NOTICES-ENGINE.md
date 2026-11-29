# تراخيص المحرك (مسودة — Phase 12)

> هذه القائمة **لا تغطي** بقية Ultra (لها `THIRD-PARTY-NOTICES.md` الحالية).
> تُجمَّع القائمة الكاملة عند التغليف النهائي؛ الحالية للتوثيق أثناء تكامل المحرك.

| الحزمة | المصدر | الرخصة |
|---|---|---|
| V8 16.0.137 | chromium.googlesource.com/v8/v8 @3cf8db6cd03fa5bc0333ce701c2c23cd86efb09c (نفس بين Chromium @44de5024) | BSD-3-Clause (مع مكتبات مذكورة في LICENSE المصدر) |
| Chromium/Blink | chromium.googlesource.com/chromium/src @44de5024 | BSD-3-Clause + لكل حزمة third_party |
| ICU (dep) | chromium.googlesource.com/chromium/deps/icu.git @d3c612f4 | Unicode License v3 |
| libc++ / libc++abi | third_party/libc++/src @3630ae89 | Apache-2.0 WITH LLVM-exception |
| libunwind | third_party/libunwind/src @9e44ea2f | Apache-2.0 WITH LLVM-exception |
| llvm-libc | third_party/llvm-libc/src @150dd464 | Apache-2.0 WITH LLVM-exception |
| abseil-cpp | third_party/abseil-cpp @0ae72b8d | Apache-2.0 |
| Highway | third_party/highway @2607d3b5 | Apache-2.0 (DSP-Zero? — يُتحقق من LICENSE المصدر عند التغليف) |
| partition_alloc | third_party/partition_alloc @d74c139ba315 (بين V8 DEPS عند 3cf8db6c؛ داخل chromium in-tree عند بناء Blink) | BSD-3-Clause (Partizip — يُتحقق) |
| perfetto | third_party/perfetto @76ca491635d2 (بين V8 DEPS عند 3cf8db6c) | Apache-2.0 |
| zlib | third_party/zlib @02826dbe | zlib License |
| simdutf | third_party/simdutf @f7356eed | Apache-2.0 |
| fast_float | third_party/fast_float @517e6b8e | Apache-2.0/Boost (يُتحقق) |
| dragonbox | third_party/dragonbox/src @beeeef91c | MIT |
| fp16 | third_party/fp16/src @782eea12 | MIT |
| fadec | third_party/fadec/src @c9f78f53 | BSD-3 |
| disarm | third_party/disarm/src @8770f6d6 | BSD |
| googletest | third_party/googletest/src @a46a6012 | BSD-3-Clause |
| GN (بناء فقط) | gn.googlesource.com/gn @e533b592 | BSD-3-Clause |

**ملاحظات إلزامية عند التغليف:**
1. التحقق من LICENSE/NOTICE داخل كل حزمة قبل النشر (الموضع والصيغة الدقيقة — لا يكفي عمود "الرخصة" أعلاه).
2. إلحاق نصوص التراخيص كاملة بكل توزيعة SDK تحتوي V8 (duty of notice).
3. Chromium/Blink: للتوزيعة النهائية يجب تضمين `THIRD-PARTY-NOTICES` الخاص بـ Chromium نفسه (ضخم — يُجمَّع آليًا).
4. QuickJS (المسار الافتراضي الحالي) يبقى MIT ولا يتغير.
5. هذا الملف مسودة **ولا يُستخدم وحده** للتغليف — يلزم مراجعته وتثبيته في `packaging/` مع التحديثات من المصدر.

**تحديث 2026-11-29 (الجولة السادسة):** حزمة **Ultra Web Engine SDK** الحقيقية تُرفق داخلها `LICENSES/` (V8=`V8-LICENSE`، ICU=`ICU-LICENSE`، libc++=`LIBCXX-LICENSE`، إشعار المحرك=`THIRD-PARTY-NOTICES-ENGINE.md`). نصوصها مصدرها الشجرة نفسها وقت الحزم (لا نسخ يدوية). ما زال البند (3) مطبقًا: توزيع Blink/Chromium النهائي يستلزم `THIRD-PARTY-NOTICES` الخاص بـ Chromium — غير داخل في الحزمة الحالية لأن `blink.status=NOT_BUILT` حتى الآن.
