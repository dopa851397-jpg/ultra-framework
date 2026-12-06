# تقرير هندسي: محرك HTML في Ultra (المرحلة E7 — المستوى L2)

**التاريخ (UTC):** 2026-12-03  
**المستودع:** `/home/user/ultra-framework`  
**الفرع:** `arena/82488859-ultra-framework`  
**نقطة الأساس (Base):** `f2f74094837211149931f61bc8b71f36f5645842` (الفرع الرئيسي `main` عند `447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6` لم يُعدَّل)  
**الأدلة الخام:** [`docs/testing/evidence/2026-12-03/`](testing/evidence/2026-12-03/)

> **ملاحظة:** الأقسام 1–8 تصف حالة المرحلة 3 كما كانت وقت كتابتها. القسم 9 يحدّث الحالة بعد المرحلة 4 (template، المحتوى الأجنبي، تحليل الأجزاء، `noscript`).

---

## 1. ملخص تنفيذي وتصنيف الحالة

| المكوّن / المتطلب | التصنيف | الدليل المرجعي |
|---|---|---|
| مُجزّئ HTML (WHATWG §13.2.5) | `IMPLEMENTED` | `engine/src/html/tokenizer.cpp`؛ حالات data / RCDATA / RAWTEXT / script data / PLAINTEXT، المراجع الاسمية والرقمية، الجدول المولَّد (2231 كيانًا) |
| بناء الشجرة (WHATWG §13.2.6) | `IMPLEMENTED` ضمن النطاق أدناه | `engine/src/html/parser.cpp`؛ أوضاع المستند كلها، أوضاع الجداول السبعة، أوضاع frameset، خوارزمية adoption agency، foster parenting، مؤشر عنصر form، وضع quirks |
| DOM مصغّر + تسلسل HTML | `IMPLEMENTED` ضمن النطاق | `engine/src/html/dom.cpp`؛ `Node/Text/Comment/DocumentType/Element/DocumentFragment/Document`، `AppendChild/InsertBefore/RemoveChild/Detach/GetElementById/GetElementsByTagName/TextContent/CloneNode`، `SerializeHtml` |
| الاختبارات الذاتية | `IMPLEMENTED` | `engine_html_tests`: **275 فحصًا، 0 إخفاق** عبر UBuild (`html-engine-uboot-test.log`) |
| الاختبار التفاضلي مقابل مرجع خارجي | `IMPLEMENTED` (أداة تطوير فقط) | 414 عيّنة ثابتة + 160,000 عيّنة عشوائية (8 بذور): **156,228 عيّنة مقارنة، 0 اختلاف، 0 انهيار** (`html-engine-difftest.log`) |
| المنقّحات (ASan + UBSan + LSan) | `IMPLEMENTED` | الاختبارات الذاتية + المفكّك على 40,000 عيّنة عشوائية والعيّنة الثابتة: نظيفة (`html-engine-unit-tests-asan-ubsan.log`، `html-engine-difftest-asan-ubsan.log`) |
| محتوى template ووضع "in template" | `MISSING` | فجوة معروفة؛ وسم `<template>` يُدرج كعنصر عادي ولا تُنشأ محتوياته |
| المحتوى الأجنبي (SVG / MathML) | `MISSING` | فجوة معروفة؛ العناصر تُدرج في فضاء أسماء HTML |
| تحليل الأجزاء (fragment parsing / innerHTML) | `MISSING` | الواجهة العامة `ParseDocument` فقط |
| `<noscript>` مع تعطيل السكربت | `MISSING` | المحلل يفترض تفعيل السكربت دائمًا (RAWTEXT) |
| عرض hello-html (L3/L4) | `NOT TESTED` / خارج النطاق | لا CSS ولا layout ولا عرض؛ القبول في `apps/hello-html/HELLO-HTML-ACCEPTANCE.md` غير محقق |

لا دفع إلى GitHub ولا تشغيل CI لهذه الجولة.

---

## 2. النطاق والبنية

الملفات الجديدة كلها تحت `engine/` (وحدة UBuild مستقلة) مع أدوات تطوير تحت `tools/engine/`:

| الملف | الأسطر | الدور |
|---|---:|---|
| `engine/src/html/tokenizer.cpp` | 1735 | آلة حالات المُجزّئ، المراجع، تطبيع المدخلات، `TokenSink` |
| `engine/src/html/parser.cpp` | 2070 | بناء الشجرة، الأوضاع، adoption agency، foster parenting |
| `engine/src/html/dom.cpp` | 265 | شجرة DOM والبحث والتسلسل |
| `engine/src/html/entity_table.inc` | 2244 | جدول الكيانات المولَّد (2231 مدخلًا، بحث ثنائي) |
| `engine/include/ultra/engine/html/*.hpp` | 402 | الواجهات العامة: `dom.hpp`، `tokenizer.hpp`، `parser.hpp` |
| `engine/tests/html_tests.cpp` | 789 | 275 فحصًا، بلا إطار اختبار خارجي |
| `engine/tools/html_dump.cpp` | 123 | مفكّك شجرة للاختبار التفاضلي (`--batch`) |
| `tools/engine/gen_html_entities.py` | 80 | المصدر الوحيد لجدول الكيانات (من `html.entities.html5` مع `--check`) |
| `tools/engine/difftest_html.py` + `.js` | 638 | الاختبار التفاضلي (أداة تطوير) |

المانيفستات: `engine/ultra.ub.json` (`ultra_engine` مكتبة ثابتة)، `engine/tests/ultra.ub.json` (`engine_html_tests`)، `engine/tools/ultra.ub.json` (`engine_html_dump`). لا يعتمد المحرك على Blink أو V8 أو أي مكتبة خارجية؛ `core` لا يستوردها.

**حدّ أمان موثّق خارج المواصفة:** `ParseOptions::max_depth = 512` — وسوم البداية بعد هذا العمق لا تُدرج (parse error) ويستمر التحليل، حمايةً من استنزاف الذاكرة والمكدس.

---

## 3. المطابقة للمواصفة الحالية

المرجع هو نص WHATWG الحالي (جُلب من `whatwg/html`، blob `d29774159a79dd896118379b3b6ec0d20f9b2a34`) وقواعد `blink/renderer/core/html/parser/html_tree_builder.cc` من مرجع Chromium للقراءة فقط. سلوك المحرك في الحالات التي تختلف فيها المراجع القديمة:

- **select:** لا يوجد وضعا "in select" و"in select in table" في المواصفة الحالية؛ يعالج المحرك select داخل "in body" (select متداخل يغلق الأول، `input` يغلق select، `hr` يولّد end tags ضمنية، `option`/`optgroup`، `</select>` ضمن قائمة end tags العامة).
- **plaintext:** المحلل يبقى في وضعه الحالي بعد `<plaintext>` (لا ينتقل إلى "text")، فتُعاد بناء عناصر التنسيق أثناء معالجة المحارف التالية — كما تفعل المواصفة الحالية وChromium.
- **end tags الأقسام داخل الصف:** `</tbody>` / `</tfoot>` / `</thead>` في وضع "in row" تتطلب عنصرًا **بنفس اسم الوسم** في table scope؛ وإلا تُتجاهل.
- **NUL:** حالة data تُصدر U+0000 كما هو، وبناء الشجرة يتجاهله في "in body" و"in table text"؛ حالات النص تحوّله إلى U+FFFD.
- **وضع المستند (quirks):** يُضبط من DOCTYPE (قوائم المواصفة كاملة، مقارنة ASCII غير حساسة لحالة الأحرف) أو من غيابه؛ ويؤثر في قاعدة `<table>` مع `<p>`.
- **frameset-ok:** يُضبط "ok" عند إدراج body ضمنيًا فقط، ويُضبط "not ok" في الحالات التي تسردها المواصفة (النص غير المسافة، body، pre/listing، li، dd/dt، button، applet/marquee/object، table، area/br/embed/img/keygen/wbr، input غير hidden، hr، textarea، xmp، iframe، select، template في head، math، svg).

---

## 4. العيوب المكتشفة والإصلاحات

1. **انهيار SIGSEGV (use-after-free) في adoption agency** على `<a><b><i><u><s><p>x</a>y</b>z</i>w</u>v</s>u`: العنصر المستنسخ لم يكن مملوكًا للشجرة عند استدعاء `last_node->Detach()`. الإصلاح: إدراج الاستنساخ في موضعه تحت السلف المشترك أولًا ثم نقل `last_node` إليه. أبلغ ASan عن القراءة بعد التحرير في `Node::Detach`؛ بعد الإصلاح يطابق المحرك المرجع.
2. **noframes** لم يكن يُعامل كعنصر نص خام في head/body/frameset؛ صار يمر عبر قواعد "in head" في الأوضاع الخمسة (in head، in body، in frameset، after frameset، after after frameset).
3. **أوضاع frameset:** `</html>` بعد frameset كان ينتقل إلى "after after body"؛ أُضيف وضع "after after frameset". و`<frameset>` داخل body صار يزيل عنصر body من الشجرة (لا من المكدس فقط)، وعُدّل علم frameset-ok في "after head".
4. **NUL في حالة data** كان يتحول إلى U+FFFD في المُجزّئ؛ صار يُصدر كما هو وتتجاهله الشجرة.
5. **select:** أُزيل وضعا "in select" و"in select in table" (legacy) وطُبّقت قواعد المواصفة الحالية.
6. **template في head:** كان يسقط إلى "anything else" فيغلق head؛ صار يُدرج كعنصر عادي (فجوة معروفة).
7. **الوضع الأصلي لعناصر النص:** كان يُثبَّت على "in body" حتى عند تطبيق قواعده من وضع جدول؛صار الوضع الأصلي هو الوضع الحالي، فلم يعد النص داخل `<noembed>`/`<textarea>`/`<plaintext>` fostered يبقى داخل الجدول.
8. **after head:** عنصر head يُزال من المكدس حتى لو انتقلت القواعد إلى وضع "text"؛ و`</body>`/`</html>`/`</br>` تُعامل كـ"anything else".
9. **مقارنة ASCII غير حساسة لحالة الأحرف** كانت تخفض طرفًا واحدًا فقط، فلم تكن أي من بادئات quirks المكتوبة بأحرف كبيرة تُطابق؛ أُصلحت بمقارنة الطرفين بعد الخفض (اختبار: HTML 4.01 Transitional بلا system id يعطي quirks).
10. **مؤشر عنصر form** ومؤشر head في "after head" وفق المواصفة.
11. **end tags الجدول:** `</td>` و`</th>` و`</tr>` و`</tbody>`… الشاردة في "in table" و"in row" و"in cell" و"in caption" تُتجاهل؛ وفي "in column group" لا يُمرَّر `</html>` إلى "in body" بل يُغادر العمود ثم يُعاد في "in table".
12. **الأوضاع المبكرة:** `</head>`/`</body>`/`</html>`/`</br>` في before html وbefore head وin head تُعامل كـ"anything else"؛ ووسم `<head>` ثانٍ داخل head يُتجاهل.

---

## 5. التحقق

| البند | النتيجة |
|---|---|
| `python3 tools/uboot/uboot.py --jobs 2 test engine_html_tests` | `PASS` — `checks=275 failed=0` |
| الاختبار التفاضلي — العيّنة الثابتة | 414 عيّنة: 359 مقارنة، 0 اختلاف؛ 54 مُستبعدة (select/plaintext)؛ 7 مُستبعدة كفجوات معروفة (6 عيّنات فجوة + عيّنة ثابتة فيها `<template>`) |
| الاختبار التفاضلي — 8 بذور × 20,000 | 156,228 مقارنة، **0 اختلاف**، 0 انهيار، 2 انحراف منسوب إلى المرجع |
| ASan + UBSan + LSan على الاختبارات الذاتية | خروج 0، `checks=275 failed=0` |
| ASan + UBSan + LSan على المفكّك (بذرتان × 20,000 + الثابتة) | 0 انهيار، 0 تسريب، 0 سلوك غير معرّف |

**البيئة:** Debian 12 (glibc 2.36)، Linux 6.1.158+ x86_64، g++ 12.2.0، Python 3.11.2، Node v22.22.3، parse5 8.1.1؛ معالجان افتراضيان، 3.85 GiB RAM (`environment.json`).

**عن المرجع:** parse5 حزمة npm للتطوير فقط، living في `/tmp/oracle8` خارج المستودع، ولا تُربط في المنتج. المواصفة نص WHATWG الحالي. Blink للقراءة فقط (لم يُبنَ؛ `docs/blockers.md`).

---

## 6. الانحرافات المرجعية (لا تُعدّ أخطاء في المحرك)

parse5@8.1.1 ما زال يطبّق سلوكًا أقدم في ثلاث نقاط، وهو يختلف فيها عن المواصفة الحالية وعن Chromium:

1. وضعا "in select" و"in select in table".
2. الانتقال إلى وضع "text" عند `<plaintext>` مع إعادة بناء عناصر التنسيق قبل الإدراج.
3. في وضع "in row": إخراج الصف عند `</tbody>`/`</tfoot>`/`</thead>` إذا كان **أي** صف في table scope (`hasInTableScope(tag) || hasInTableScope(TR)`).

الأداة تصنّف عيّنات select وplaintext كـ`reference-deviation` مسبقًا، وتُنسِب اختلافات end tags الأقسام إلى القاعدة (3) عندما يتفق المحللان على العيّنة نفسها بعد إزالة تلك الوسوم. هذه الحالات مغطاة باختبارات ذاتية مشتقة من المواصفة (`TestParserTablesAndSelect`، `TestParserRawText`).

---

## 7. الفجوات المعروفة والحدود

- **template:** لا محتويات template ولا وضع "in template" ولا مكدس أوضاع template.
- **المحتوى الأجنبي:** لا SVG ولا MathML ولا قواعد المحتوى الأجنبي ولا تعديل الأسماء (svg:script…).
- **تحليل الأجزاء:** لا `ParseFragment` ولا سياق جزء؛ `innerHTML` غير موجود أصلًا.
- **noscript:** يُعامل دائمًا كـRAWTEXT (السكربت مفعّل).
- **الترميز:** المدخل UTF-8 فقط؛ لا كشف ترميز ولا معالجة `<meta charset>`.
- **DOM:** بلا أحداث أو selectors أو `innerHTML`؛ شجرة بسيطة بملكية `unique_ptr`.
- **hello-html:** التحليل يعمل على الصفحة (head = 13 ابنًا، 5 أقسام، 6 مقالات) لكن لا عرض.

---

## 8. الخطوات التالية المقترحة

1. تنفيذ وضع "in template" ومحتويات template، ثم المحتوى الأجنبي (SVG/MathML) مع قواعد التكامل.
2. تحليل الأجزاء (`ParseFragment`) ليتسنى `innerHTML`/`insertAdjacentHTML` لاحقًا.
3. بوابة مطابقة مع html5lib-tests (tree-construction) بعد تحديث توقعات select/plaintext إلى المواصفة الحالية.
4. ربط المحرك بـ `apps/hello-html` (L2) ثم CSS/layout (L3/L4) — خارج هذا التقرير.
5. توسيع الاختبار العشوائي ليشمل أوضاع frameset وبعد-body بقوالب مولَّدة، وإضافة اختبار طفرات (mutation) للمحلل.

---

## 9. تحديث المرحلة 4 (2026-12-03): template، المحتوى الأجنبي، تحليل الأجزاء، `noscript`

### 9.1 ما نُفِّذ

| المكوّن | التصنيف | الدليل |
|---|---|---|
| فضاءات الأسماء والسمات المُqualified | `IMPLEMENTED` | `dom.hpp` / `dom.cpp`: `Namespace`، `AttributeNamespace`، `prefix` / `ns` / `QualifiedName()`، و`Element::CloneNode` ينسخ الفضاء ومحتويات القالب |
| محتويات template ومكدس أوضاع template | `IMPLEMENTED` | `parser.cpp` (21 وضعًا): `template_content()` / `EnsureTemplateContent()`، `DocumentFragment::host()`، إعادة توجيه الإدراج، `HasTemplateOnStack()`، `IsParsingTemplateContents()`، حدود scope مع `select` |
| المحتوى الأجنبي (SVG / MathML) | `IMPLEMENTED` | adjusted current node، نقاط تكامل MathML النصية وHTML، تعديل أسماء الوسوم والسمات، `xlink` / `xml` / `xmlns`، self-closing، breakout، قواعد end tags الأجنبية |
| تحليل الأجزاء (fragment parsing) | `IMPLEMENTED` | `ParseFragment(utf8, context, options)` → `FragmentParseResult`؛ حالة المُجزّئ حسب السياق، مؤشر form من أسلاف السياق، التبني في document السياق |
| `<noscript>` مع تعطيل السكربت | `IMPLEMENTED` | `ParseOptions.scripting` (افتراضيًا `true`)، `Document::scripting_enabled()` |
| أقسام CDATA في المُجزّئ | `IMPLEMENTED` | حالات `kCdataSection` / `kCdataSectionBracket` / `kCdataSectionEnd`، `MatchAsciiAt`، `TokenSink::IsAdjustedCurrentNodeForeign()`، `eof-in-cdata` |
| التسلسل | `IMPLEMENTED` | أسماء سمات مُqualified، void / raw text لعناصر HTML فقط، محتويات template مكان الأبناء، `noscript` حسب علم السكربت |

إصلاحات إضافية في هذه الجولة: `<form>` في "in table" عبر `IsParsingTemplateContents()`؛ `</html>` في "after body" داخل fragment؛ `</frameset>` في "in frameset"؛ `HasUnexpectedNodeBeforeBodyEnd()` لـ`</body>` و`</html>`؛ `</br>` و`</p>` في المحتوى الأجنبي عبر `PopOutOfForeignContent()`؛ وإدراج التعليقات في أوضاع الجدول داخل template عبر `AppropriatePlace` (كان يُسقطها في #2612).

### 9.2 التحقق

| البند | النتيجة |
|---|---|
| `python3 tools/uboot/uboot.py test engine_html_tests` | `PASS` — `checks=472 failed=0` (`phase4-html-engine-uboot-test.log`) |
| الاختبار التفاضلي — العيّنة الثابتة (988 عيّنة × 46 وضعًا) | 41,400 مقارنة، **0 اختلاف**، 0 انهيار، 327 انحرافًا منسوبًا (`phase4-html-engine-difftest-corpus.log`) |
| الاختبار التفاضلي — بذرة 1 (3000 عيّنة) | 163,530 مقارنة، **0 اختلاف**، 0 انهيار، 1,289 انحرافًا منسوبًا |
| الاختبار التفاضلي — بذرة 20261203 (4000 عيّنة) | 202,860 مقارنة، **0 اختلاف**، 0 انهيار، 1,531 انحرافًا منسوبًا |
| الاختبار التفاضلي — بذرة 424242 (6000 عيّنة) | 285,255 مقارنة، **0 اختلاف**، 0 انهيار، 2,185 انحرافًا منسوبًا |
| ASan + UBSan + LSan على الاختبارات الذاتية | خروج 0، `checks=472 failed=0` (`phase4-html-engine-unit-tests-asan-ubsan.log`) |
| ASan + UBSan + LSan على المفكّك (بذرة 9001، 2500 عيّنة) | 142,875 مقارنة، **0 اختلاف**، 0 انهيار، بلا بلاغات منقّح (`phase4-html-engine-difftest-asan-ubsan.log`) |
| `bash tools/testing/run_gates.sh all` | `GATES_EXIT=0`: plain 11/11، ASan+UBSan+LSan 11/11، TSan 4/4، Python 31/23/20 (`phase4-gates-all.log`) |

الأدلة الخام في [`docs/testing/evidence/2026-12-03/`](testing/evidence/2026-12-03/) بالاسم `phase4-*`.

### 9.3 الانحرافات المرجعية (parse5@8.1.1)

إضافةً إلى ما في القسم 6، تنسب الأداة الاختلافات إلى انحرافات parse5 التالية (كل واحد منها موثّق في `tools/engine/difftest_html.py`، ومغطى باختبارات ذاتية مشتقة من المواصفة وChromium):

4. قاعدة form القديمة داخل template contents ("if there is a template element on the stack")؛ النص الحالي يقول "if the parser is not parsing template contents".
5. `<![CDATA[` في تحليل الأجزاء بسياق أجنبي: parse5 لا يتعرّفه؛ المواصفة تعتمد adjusted current node.
6. NULان متتاليان في تحليل الأجزاء بسياق أجنبي: parse5 يدمجهما في U+FFFD واحد.
7. frameset-ok: parse5 يضبطه "not ok" لوسوم البداية الكتلية (address … ul)؛ المواصفة لا تضبطه، فيبقى `<frameset>` قادرًا على استبدال body.
8. حدود table scope: parse5 تتوقف عند html وtable فقط؛ المواصفة وChromium تتوقفان أيضًا عند template (`TestParserTemplateTableScope`).

### 9.4 الفجوات المتبقية بعد المرحلة 4

- declarative shadow roots وtemplate `for` content patching.
- streaming hooks وخطافات sanitizer وتنفيذ السكربت.
- الترميز: المدخل UTF-8 فقط؛ لا كشف ترميز ولا `<meta charset>`.
- DOM: بلا أحداث أو selectors أو `innerHTML`؛ وhello-html بلا عرض (L3/L4).
