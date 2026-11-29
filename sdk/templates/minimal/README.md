# @APP_NAME@

تطبيق Ultra مُنشأ بـ `ultra create`.

## الملفات
- `main.js` — منطق التطبيق (Vanilla JS — لا DOM حتى دمج Blink في L1/L2)
- `ultra.app.json` — بيان التطبيق (app_id، version، entry)
- `native/host.cpp` — مُضيف native يولّده `ultra create`؛ لا تعدّله إلا للحاجة
- `assets/` — تُنسخ بجانب الثنائي عند البناء

## الأوامر
```bash
ultra doctor                    # فحص البيئة وSDK
ultra dev                       # بناء + تشغيل
ultra dev --watch               # إعادة البناء عند التغيير
ultra build linux --release     # بناء release مستقل (static link)
ultra build linux --shared      # ربط بـ libultra_runtime.so من SDK
ultra pack --format tar.gz      # حزمة توزيع
ultra pack --format deb         # .deb (Linux)
```

## الحدود الصادقة (2026-11-28)
- لا DOM/CSS/Layout/Fetch-from-Blink — التطبيق يُشغّل **منطق** JS فقط (QuickJS).
- أطر الويب (React/Vue/Svelte/Angular): غير قابلة للتشغيل فعليًا — تحتاج L1/L2.
- النافذة (`--window`): BLOCKED حتى L1/L2.
