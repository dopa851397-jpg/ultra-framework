# hello-html — قائمة قبول L2/L3 (تُنفَّذ بمجرد توفر Blink)

كل بند = فحص حي بنتيجة موثقة في التقرير. لا بند بلا مخرجات.

## L2 — العرض
- [ ] النافذة Native تنفتح عبر UPAL (X11/Wayland) بالعنوان "hello-html".
- [ ] النصوص العربية تظهر مُشكَّلة بشكل صحيح (HarfBuzz) — تحقق بصري من كلمة «ملاحظات».
- [ ] Flexbox topbar يحافظ على توزيعه عند تصغير النافذة إلى 480px.
- [ ] CSS Grid للبطاقات: 3 أعمدة ← 2 ← 1 حسب العرض.
- [ ] الشعار والـ hero SVG يظهران (ليست روابط مكسورة).
- [ ] لقطة ReadbackRGB24 تُؤرشف مع sha256 (docs/assets/hello-html-l2.png).
- [ ] التمرير داخل .scroll-box يعمل بعجلة الفأرة (يتطلب kWheel في UPAL).

## L3 — JavaScript + DOM
- [ ] عدّاد +/−/تصفير/dblclick-10 يحدّث #count.
- [ ] تبديل الثيم يضيف/يزيل data-theme ويُحفَظ في localStorage.
- [ ] نموذج الملاحظات: إضافة عنصر <li class=note-item> فعلي إلى DOM وحذفه بـ ✕.
- [ ] عدّاد الأحرف (140) يتناقص أثناء الكتابة.
- [ ] زر fetch يحمّل assets/data.json ويعرض JSON في #meta-out.
- [ ] rAF: الكرة في #orbit تتحرك فعليًا (مقارنة الإطارات)، وليست رسمة ثابتة.
- [ ] الساعة تتغير كل ثانية.
- [ ] resize يحدّث #viewport-size مباشرة.
- [ ] console errors = 0 في سجل Ultra.
- [ ] إغلاق النافذة: Page/Isolate يُدمَّران؛ MemoryLedger لا يتسرب؛ ASan نظيف (إن فُعّل).

## L4 — (لاحقًا) الشبكة والتخزين
- [ ] assets/data.json يُطلب من http://localhost:PORT/ بنفس المسارات؛ CORS preflight لـ المتصفح الحقيقي (OPTIONS) يمر.
- [ ] https:// محلي بشهادة مرفوضة → fetch يفشل بأمان ويُسجَّل.
- [ ] localStorage quota 2 MiB يحترم الحد ويرمي QuotaExceededError.
