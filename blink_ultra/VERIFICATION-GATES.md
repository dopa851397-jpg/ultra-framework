# بوابات التحقق — من L0 إلى L7 (ما يُحتسب نجاحًا فعلاً)

| البوابة | المعيار القابل للقياس | الحالة 2026-11-28 |
|---|---|---|
| **L0** — بيئة البناء مثبتة | gn+ninja+clang من المصدر، DEPS محلولة ومُثبتة sha256 | ✅ V8 side BUILT؛ Blink: PREPARED (لا موارد) |
| **L1** — V8 يعمل ويجتاز الاختبارات | v8_js_tests PASS + l1_audit بلا FAIL | ✅ (أُعيد التحقق؛ انظر التقرير) |
| **L2** — صفحة HTML حقيقية في نافذة Ultra | نافذة Native (UPAL) + نصوص/ألوان/flexbox/grid/DOM + لقطة ReadbackRGB24 + نتيجة `[L2 PASS]` | ⬜ BLOCKED (يحتاج بناء Blink) |
| **L3** — DOM bindings + أحداث + rAF | js_tests موسَّع على Blink path: createElement/querySelector/addEventListener/setTimeout/rAF تعمل، وسجلات أحداث فعلية | ⬜ BLOCKED |
| **L4** — شبكة وتخزين وأمان | net_ultra bridge: صفحة من http://localhost:PORT/ تجلب fetch بنجاح وتفشل ضد host خارجي بـ CORS؛ cookies HttpOnly/Secure؛ localStorage quota | ⬜ BLOCKED |
| **L5** — UltraPack مع المحرك الحقيقي | `ultra pack` لتطبيق HTML ينتج حزمة تعمل **بلا Node/بلا أدوات Chromium على هدف التشغيل** | ⬜ BLOCKED |
| **L6** — React Production | تطبيق React (build production) يُحمل داخل نافذة Ultra ويتفاعل (أحداث state updates) | ⬜ BLOCKED |
| **L7** — Vue Production | نفس المعيار لـ Vue 3 production | ⬜ BLOCKED |

قواعد الاختيار الصارمة لكل البوابات:
1. لا headless-only كدليل — L2 يتطلب **نافذة مرئية** (Xvfb مقبول كبديل اتصالي على CI، مع توثيق أن العرض المرئي تحققه ReadbackRGB24).
2. لا لقطات Mock؛ الصورة تُلتقط من `Window::ReadbackRGB24` وتُؤرشف sha256.
3. كل بوابة تُسجّل في `docs/REPORT-ULTRA-BLINK-NATIVE-INTEGRATION.md` مع المخرجات الحرفية.
4. لا بوابة بلا ميزانية زمن/موارد موثقة وإنذار مبكر (فشل = BLOCKED معلن، ليس اختلاق PASS).

معايير قياس الأداء (عند L2+): startup، page load، RSS بعد التحميل وأثناء React/Vue، حجم الحزمة، زمن البناء الأول والمتكرر — كلها تقاس على نفس الجهاز ونفس السيناريو للمحركات الثلاثة (QuickJS/V8/Blink path للصفحة).
