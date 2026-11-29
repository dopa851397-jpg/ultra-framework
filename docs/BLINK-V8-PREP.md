# Ultra — تحضير بناء Blink/V8 (Isolated Prep Stage)

**الحالة: BLOCKED على هذا المضيف (لا بناء ولا أرقام). كل ما دون ذلك توثيق وترتيب، لا ادعاءات.**
التاريخ: 2026-11-27/28. البيئة: Debian 13 (trixie) x86-64 — Xeon 2.60GHz ×2، **1982MB RAM**،
**20GB قرص متاح**، python3.13.18، gcc/g++ 14، java 11، pkg-config 1.8.1، **لا gn، لا ninja، لا depot_tools**.

## 1) القواعد الحاكمة (لا تتغير)
1. Blink/V8 **ليسا جزءًا من نظام البناء النهائي** — UBuild (`tools/uboot/uboot.py`) هو نظام البناء الوحيد لـ Ultra.
2. **GN/Ninja أدوات مرحلة التحضير المعزولة فقط** — تُنتج (codegen) مخرجات تُلتزم (commit)
   أو تُدار صراحة؛ البناء النهائي لـ Ultra يقرأ هذه المخرجات كملفات عادية عبر UBuild.
3. لا Torque/mksnapshot/أي codegen يوميًا في بناء Ultra — فقط في مرحلة التحضير المعزولة.
4. لا ادعاء أن Ultra يشغّل React/Vue/تطبيقات ويب حديثة **قبل** اختبار إطار حديث حقيقي يمر.
5. لا ادعاء Blink أو V8 "مدمجين" قبل build+link+run حقيقيين على عتاد كافٍ مع js_tests خضراء.

## 2) ما هو موجود فعلًا (قِيست في هذه الجلسة)
| العنصر | الحالة |
|---|---|
| `/home/user/my-web-renderer` | Chromium 158 **sparse، يحتوي `icu/` فقط** — HEAD `28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48` — 42MB |
| الغرض منه | **ICU data فقط** (icudtl.dat 10,824,576 B، sha256 `e1ed8f67…`) — لا كود Blink/V8 فيه |
| gn / ninja / gclient / depot_tools | **غير موجودة على المضيف** |
| clang (المترجم الوحيد المدعوم رسميًا لـ Chromium) | **غير موجود** (gcc/g++ موجود) |
| العتاد | **1982MB RAM** مقابل ≥8GB (ويفضل ≥16GB) مطلوبة رسميًا لـ Chromium؛ ≥100GB قرص مقابل 20GB متاحة هنا |

متطلبات Chromium الرسمية على Linux (وثيقة `docs/linux/build_instructions.md` الرسمية):
"x86-64 مع **8GB RAM كحد أدنى (16+ موصى به)**، **≥100GB قرص حر** (50-80GB للبناء على HDD)،
Git + Python 3.9+، **clang هو المترجم الوحيد المدعوم رسميًا**، depot_tools وتوفل معه Python
مناسب". V8 (وثيقة v8.dev/docs/build): يتطلب `gclient sync` + `./build/install-build-deps.sh`
+ `tools/dev/gm.py x64.release` — أي نفس سلسلة depot_tools + gn + ninja + clang.

**الاستنتاج القطعي (كما كُتب في الجولة المبكرة، أُحدِّث أدناه): هذا المضيف لا يستطيع بناء V8، فضلًا عن Blink (Chromium) — لا جزئيًا ولا كاملًا.**

> **تحديث 2026-11-28 (نهاية اليوم) — الاستنتاج أعلاه ثَبَت خطؤه عمليًا لـ V8 (لصالح حقيقة أفضل):** V8 16.0.0 @554b79fc **بُني فعلًا وبالكامل** على هذا المضيف (~4.5 ساعات، 2 CPU / 2 GB RAM / 8 GB swap يدوي): `libv8_monolith.a` + `d8` (`V8 version 16.0.0 (candidate)`) + `icudtl.dat`، ثم رُبط خلف واجهة js::Engine واختُبر: **`v8_js_tests` PASS وUBuild 9/9 PASS** (التفاصيل والأرقام: `docs/ENGINE-MANIFEST.md` و`docs/REPORT-ULTRA-WEB-ENGINE-INTEGRATION.md`). **Blink ما زال BLOCKED (الموارد) — الاستنتاج عن Blink صحيح بلا تغيير.** الدرس: التقديرات تُصحَّح بالمحاولة الموثقة، لا بالتسريح — لكن QuickJS ما زال المحرك الافتراضي.
لم تُبذل محاولة بناء (ستموت عند الربط/الذاكرة بلا فائدة)؛ لا أرقام أداء تُنشر لأن لا شيء بُني.

## تحديث 2026-11-28 (الجولة الهندسية الحالية) — تحضير إضافي + أدلة حاسمة
**البيئة الآن**: clang 19.1.7 وninja 1.12.1 أُضيفا عبر apt (pin: Debian trixie)؛ gn ما زالت **مفقودة**؛ RAM 1982MB؛ القرص 18GB متاح.

1. **depot_tools لا تُقلع على هذا المنصة** (دليل `fetch --no-history v8`):
   `./cipd: line 146: ./depot_tools/cipd_client_version.digests: No such file or directory`
   ثم `Platform linux-amd64 is not supported by the CIPD client bootstrap: there's no pinned SHA256 hash for it in the *.digests file.` ثم
   `bootstrap_python3: ... no such file or directory` ⇒ `fetch exit=1` — قُتلت المحاولة بهذه الرسالة الدقيقة؛ لن تُكرر عشوائيًا.
2. **V8 أُحضر مباشرة من المنبع** (بدون gclient): `git clone --depth 1 https://chromium.googlesource.com/v8/v8` ⇒
   **V8 16.0.0** على فرع `main` — commit `554b79fced5abf54f8b41c9fd6f569edc0692f2d` — 269MB.
   (V8_MAJOR/MINOR/BUILD/PATCH = 16/0/0/0 من `include/v8-version.h`).
3. **مصدر Blink (الفحص فقط، لا بناء) أُحضر sparse** من `chromium.googlesource.com/chromium/src` @
   commit `44de502460558dfb607c2a8054500cdc0e4607ad` (2026-11-28 upstream):
   path `third_party/blink/renderer` — **195MB، 7,189 ملف .cc** + التوزيعة التنظيمية الكاملة
   (core/{dom,css,layout,paint,fetch,html,events,...}، bindings/، platform/{graphics,scheduler,...}، modules/).
   ملاحظة هندسية مهمة: مسار `third_party/blink/source` في DEPS يشير إلى نسخة لا تزال في الشجرة الرئيسية —
   Blink ليس مستودعًا منفصلًا: `third_party/blink/renderer` داخل `chromium/src` هو المصدر الفعلي.
   (محاولة `third_party/blink/source` أعادت 13 ملفًا فقط — أُعيد ضبط الـ sparse-checkout على `renderer` وحصلنا على المصدر كاملًا.)
4. **لا بناء ولا أرقام**: الذاكرة/الأقراص/gn المتبقية تمنع أي compile لـ V8/Blink؛ ادعاء "V8/Blink مدمجان" باطل حتى
   بناء+ربط+js_tests خضراء على عتاد كافٍ (انظر PREP-MANIFEST المقترح في §4).
5. أدوات توليد upstream الموجودة فعليًا (لا تُحذف ولا تُستبدل — القواعد 10/11 في الجولة):
   `third_party/blink/renderer/bindings/scripts/` (generate_bindings، build_web_idl_database، validate_web_idl — `.pydeps`)،
   `third_party/blink/renderer/build/scripts/` (blinkbuild/، templates/، core/).
6. **مكونات Ultra 2026-11-28**: webrt يملك الآن CORS (preflight+response)، Cookies، localStorage، CORS-policy
   بوابة `kCookies`/`kLocalStorage` — لا تلمس Blink (انظر `docs/WEBRT-CORS-COOKIES-LOCALSTORAGE-2026-11-28.md`).
   أي Fetch مربوط بـ Blink مستقبلًا يجب أن يُبقي هذه البوابات بنفس الدلالات (لا ترخية).

## 3) ما يمكن إنجازه الآن (ومُنجز)
- ICU يستهلك عبر UBuild كـ module `icu_ultra` من مصدر Chromium 158 الملتزَم — حقيقي ويعمل
  (hello-ultra: `ICU 78.2.0 … ar(1234.5) => '١٬٢٣٤٫٥' => OK`).
- icudtl.dat تُضمَّن الآن داخل Single Executable عبر Ultra Native Packaging System
  (`packaging/analysis.json` + `icu/icudtl.dat` داخل blob — لا ملفات خارجية).
- **هذا هو كل ما تتضمنه ادعاءات "دمج Chromium" لدينا حتى الآن — لا أكثر.**

## 4) إجراء مرحلة التحضير المعزولة (لمضيف كافٍ مستقبلًا — موثّق لا مُنفَّذ)
**المضيف المطلوب (بأرقام رسمية):** x86-64، ≥16GB RAM (≥32GB موصى به لـ Blink)، ≥120GB قرص،
clang (يُجلَب عبر hooks)، Git، Python 3.11 (تحمله depot_tools)، شبكة.

1. تثبيت depot_tools عند **مراجعة مثبّتة** (pin commit في سمة `PREP-MANIFEST`):
   `git clone https://chromium.googlesource.com/chromium/tools/depot_tools.git` وإضافة
   المسار المطلق لـ PATH (لا `~`).
2. لنسخة V8 معزولة: `fetch --no-history v8` داخل `~/ultra-prep/v8/` ‏(أو Chromium لكنفيل Blink:
   `fetch --no-history chromium` داخل `~/ultra-prep/chromium/` — Blink **لا يُبنى منفصلًا**؛
   أي "Blink prep" يعني Chromium بخيارات target تخص Blink).
   ثبّت الـ tag (مثال `13.5.x` لـ V8 المطلوب لتطابق ABI مع ما ننوي) — سجّل الـ rev في `PREP-MANIFEST`.
3. `gclient sync --nohooks` ثم `./build/install-build-deps.sh` (يتطلب sudo/root — غير متاح هنا).
4. توليد المخرجات فقط (لا بناء كامل):
   - V8: `gn gen out/ultra --args='is_debug=false is_component_build=false symbol_level=0 target_cpu="x64" use_custom_libcxx=false'`
     ثم `ninja -C out/ultra v8_monolith torque` — المولّدات (.inc من Torque) و
     `snapshot_blob.bin` + `v8_context_snapshot.bin` هي ما نريده.
   - Blink (ضمن Chromium): `ninja -C out/ultra blink_core blink_bindings gen` — bindings المولدة
     (WebIDL → .cc)، جداول CSS properties، mojom — تجميعها كـ "pregenerated set".
   - ICU: icudtl.dat من `third_party/icu/common` — لدينا نسخة ملتزمة بالفعل (`e1ed8f67…`).
5. **الالتزام بالمخرجات**: نُنشئ `third_party/v8-pregenerated/` (و/أو
   `third_party/blink-pregenerated/`) بمحتواه:
   - الطاقة المولدة (`*.inc`, generated `.cc/.h`)، snapshot blobs الثنائية،
   - `PREP-MANIFEST.json`: مصدر upstream بالـ commit hash، args الـ gn، إصدار depot_tools،
     تاريخ التوليد، **sha256 لكل ملف مخرَج**، رخص المصدر (BSD/LDLET وما ينطبق).
6. **البناء النهائي**: UBuild module جديد (`v8_ultra` / `blink_ultra`) يقرأ فقط من
   `third_party/*/pregenerated/` — **لا gn ولا ninja ولا gclient في أي مرحلة من التدفق اليومي**.
   أي تحديث يتطلب إعادة مرحلة تحضير معزولة من الصفر مع تحديث الـ manifest.
7. **بوابة القبول قبل أي ادعاء "V8 مدمج"**: v8 monolith يبني ويرتبط ويمر بتشغيل تجريبي
   على Ultra؛ ثم js_tests عبر backend الـ V8 (نفس اختبارات QuickJS)؛ وبعدها فقط تُحدَّث
   حالات Ultra من "PREPARED / NOT TESTED" إلى RUNS ثم TESTED.

## 5) جرد الـ codegen المتوقع (من توثيق upstream — غير مولّد هنا)
- V8: Torque (`src/torque/*`), `mksnapshot`, `torque-generated` builtins
  (`*-tq-inl.inc`)، `v8_context_snapshot`, التعبير النظامي snapshot، `intl` generated data،
  `inspector` protocol bindings.
- Blink: WebIDL binding generator, CSS property definitions, mojom bindings،
  bindings for permission/notify/etc. — كلها عبر آليات Chromium gen نفسها.
- ICU (موجود لدينا): `icudtl.dat` ملتزم ضمن my-web-renderer — لا يعاد توليده.

## 6) ملف لا يجب فعله أبدًا
- لا نسخ لأجزاء من Blink/V8 "يدويًا" لتظاهر بالدمج.
- لا استبدال QuickJS بمكتبة "V8-like" ولا ادعاء V8 مع أي نتيجة أخرى.
- لا تعديل UBuild ليستدعي gn/ninja — مرحلة التحضير هي الوحيدة المسموحة بلها،
  ومخرجاتها ملتزمة ومراجَعة بالـ hashes.
- لا claims في README/التقارير تفوق ما هو مُقاس: الحالة اليوم هي
  **QuickJS خلفيّة حقيقية مُختبرة؛ V8 — تحديث 2026-11-28 (نهاية اليوم): مبني ومربوط ومُشغَّل فعليًا (`v8_js_tests` PASS، UBuild 9/9)؛ Blink ما زال غير مبني.**

## 7) "معيار نجاح" لإغلاق هذا الملف
معرض (معرض! ليس وعدًا): بناء V8 كامل + js_tests خضراء على backend V8 + تقرير Arabic
بقياسات startup/time مقابل QuickJS + ملاحظة الرخص. قبل ذلك: كل ما فوقه يبقى PREPARED.

> **تحديث 2026-11-28 (ليلًا) — اكتمل:** البين V8 أُعيد تثبيته على `3cf8db6c…` = **V8 16.0.137** (نفس بين DEPS الجذر لـ Chromium @`44de5024`؛ `blink-build-lock.json`، `v8-deps-report-3cf8db6c.json`)، وأُعيد بناء monolith بالكامل على هذا المضيف: `NINJA_EXIT=0`، `d8 --version` → `V8 version 16.0.137`، sha256s في `docs/ENGINE-MANIFEST.md`. التحقق: `v8_js_tests` PASS · **UBuild 9/9 PASS** · **`l1_audit` 24/24 PASS** · bench مُعاد القياس (eval_1k 2.387ms · fib24 1.303ms · loop200k 9.549ms). التفاصيل الكاملة: `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md`. **QuickJS ما زال المحرك الافتراضي. Blink ما زال BLOCKED (الموارد).** مخرجات 16.0.0 المؤرشفة في `out/Release-v8-16.0.0-554b79fc/` ولم تُحذف.
