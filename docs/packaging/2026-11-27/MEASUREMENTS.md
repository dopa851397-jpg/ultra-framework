# Ultra Native Packaging — سجل القياسات (2026-11-28)

البيئة (كل الأرقام أدناه): Debian 13 (trixie)، x86-64، Xeon 2.60GHz ×2، **1982MB RAM**،
لا GPU (Vulkan عبر lavapipe البرمجي)، `Xvfb :99`، لا أحمال خلفية أثناء القياس النهائي.

## المخرجات الموزونة
| المخرَج | الحجم | ملاحظة |
|---|---|---|
| build/hello_ultra/hello_ultra | 4,753,024 B | البناء العادي (بدون موارد مضمّنة) |
| single-exe | 15,579,456 B | = العادي + blob (10,826,142 B) + wrapper |
| single-exe (strip) | 14,692,776 B | `strip` كامل |
| portable tar.gz | 6,319,253 B | `bin/` + README + THIRD-PARTY-NOTICES |
| .deb | 4,747,492 B | Depends محسوبة من `ldd` الحقيقي: `libc6, libgcc-s1, libstdc++6` |
| libultra_runtime.so | 9,188,432 B | Library Mode — 492 كائنًا -fPIC |
| Electron dist (للمقارنة) | ≈297 MB | `du -sh node_modules/electron/dist` v-حديث عبر npm |

## قياسات التشغيل (12 تشغيلة، خادم X افتراضي، env فارغة)
| المقاس | Ultra single-exe | Electron (نفس العمل: Arabic + sum(1..10)=55) |
|---|---|---|
| exit code | 0 ×12 | 0 ×12 |
| wall min | 0.051s | 0.498s |
| wall median | **0.055s** | **0.542s** |
| wall max | 0.126s | 0.620s |
| RSS شجرة العمليات (median) | **≈80 MB** | **≈663 MB** |
| RSS شجرة العمليات (max) | 84,844 kB | 675,500 kB |
| تحميل ICU | **من داخل الملف التنفيذي (embedded blob) — بلا أي ملف خارجي** | icudtl.dat ضمن dist الخاص بـ Electron |

القياس في `measurements.json` (نفس الأداة لكلا الطرفين، poll كل 5ms على /proc).

## Tauri — BLOCKED (لا أرقام زائفة)
- جرت محاولة بناء حقيقية لتطبيق Tauri v2 (`/tmp/tauri-hello`، نفس العمل: HTML + Arabic + sum).
- cargo fetch مكتمل؛ rustup stable 1.100.1؛ 176 حزمة apt (libwebkit2gtk-4.1-dev 2.54.3 وغيرها).
- الترجمة فشلت: **SIGKILL على crate `gio`** (lib) عند opt-level=3 على مضيف 2GB، وثم
  تجاوز 1700s/مهلة دون إكمال عند opt-level=1 (خرج `gio` بعد ~75 دقيقة تراكمية).
- السبب: **ذاكرة المضيف (1982MB)** لا تسع سلسلة WebKit/GLib/Rust — لا عيب في Tauri نفسه.
- النتيجة: **لا قياس رسمي لـ Tauri** (لا حجم ثنائي، لا زمن إقلاع، لا ذاكرة) ⟹
  **لا ادعاء تفوق أو تكافؤ مع Tauri من هذا العمل**. أي مقارنة قادمة تحتاج عتاد ≥8GB RAM.
- المثبت والمقاس: الاعتماد الخارجي الأساسي لـ Tauri على هذا النوع من الأنظمة هو
  WebKitGTK (`libwebkit2gtk-4.1-dev` + تبعياته — 176 حزمة مثبتة لهذه المحاولة)، مع
  Tauri كـ shell صغير — لكن **هذا استنتاج هندسي موثق وليس قياسًا للثنائيات**.

## شذوذات مرصودة (بأمانة)
- تشغيلتان شاذتان للـ single-exe من أصل ~85 تشغيلة نظيفة: واحدة 61s (dawn/vulkan انتهاء
  مهلة أثناء ترجمة cargo ثقيلة بالخلفية) وواحدة 225ms (فشل غير معلومي) — لم تتكرر أي
  واحدة في 70+ تشغيلة نظيفة لاحقة (60/60 PASS ببيئة نظيفة، 12/12 في القياس النهائي).
  لا دليل على خلل حتمي؛ تُسجَّل كاتجاه يستحق مراقبة (software Vulkan قد يكون العامل).

## ملاحظة منهجية
- "clean machine" هنا = بيئة عملية فارغة (`env -i`) + HOME مؤقت + cwd مؤقت + مسار
  renderer غير موجود — وليس جهازًا ماديًا جديدًا بقرص مثبَّت حديثًا (غير متاح).
- `.deb` جُرّب كاملًا: `dpkg -i` → التشغيل نظيف البيئة (RESULT: PASS) → `dpkg -r`.
- لا أرقام "مبيعات/حجم تنزيل" لـ Electron — فقط ما قيست فعليًا (dist ≈297MB).
