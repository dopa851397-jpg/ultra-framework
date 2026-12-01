# تقرير المرحلة الثانية: Ultra Runtime Foundation — Phase 2

**التاريخ (UTC):** 2026-12-01  
**المستودع:** `/home/user/ultra-framework`  
**الفرع:** `engineering/2026-12-01-runtime-phase-2`  
**نقطة الأساس (HEAD/Base):** `044315c63e0f92473c07159ebf5a3072c7b66cd2` (الفرع الرئيسي `main` عند `447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6` محفوظ دون تعديل)

---

## 1. ملخص تنفيذي وتصنيف الحالة

| المكوّن / المتطلب | التصنيف | الدليل المرجعي |
|---|---|---|
| دورة الحياة الموحّدة (`Application`, `EventLoop`, `ThreadPool`, `ResourceManager`) | `IMPLEMENTED` | `runtime_tests` (1969+ فحص، 500 دورة إعادة تشغيل، 20000 مهمة متزامنة)، `runtime_regression_tests` (5/5 PASS) |
| نظام الصلاحيات والهوية و`FileService` | `IMPLEMENTED` | 21 صلاحية (8 مدعومة على Linux والباقي مرفوض صراحة)، سجل تدقيق 256، `core_tests` + `runtime_security_tests` |
| الشبكة وCORS وTLS وWebSocket الحقيقي | `IMPLEMENTED` | `net_tests` (68/68)، `runtime_security_tests` (567+ فحص)، خوادم HTTP/HTTPS/WS/WSS محلية حقيقية |
| محرك JS (QuickJS) و`WebRuntime` | `IMPLEMENTED` | `js_tests`، `webrt_tests`، 100 دورة حياة سياق، إصلاحات UBSan وOOM بدون قمع |
| واجهة C ABI (`0x00010000` / `1.0`) والحفاظ على `native-static-v0` | `IMPLEMENTED` | `docs/runtime/ABI.md`، `tests/runtime/abi_c_test.c`، `tests/compiler` (23/23 PASS بما في ذلك `--wrap=ultra_runtime_check_abi`) |
| فحوصات الذاكرة والخيوط (ASan+UBSan+LSan وTSan) | `IMPLEMENTED` | 9/9 مجموعات C++ PASS تحت ASan+UBSan+LSan؛ 4/4 مجموعات متزامنة PASS تحت TSan |
| الاختبار العشوائي الحتمي (Deterministic Fuzzing) | `PARTIAL` | 100,000 حالة لـ `runtime_fuzz_tests` + 10,000 مسار عدائي لـ SDK (`0x504832`) — حتمي وليس coverage-guided |
| حزمة SDK وتدفق البناء الثابت والمشترك | `IMPLEMENTED` | `tests/sdk` (20/20 PASS)، `tests/sdk/sdk_flow_test.sh` (32/32 PASS) |
| `hello-ultra` مع ICU 78.2.0 وQuickJS وDawn-Vulkan | `IMPLEMENTED` | تشغيل فعلي ناجح (`live=0 B allocs=1733 frees=1733`) |
| قياسات الأداء قبل/بعد | `IMPLEMENTED` | `/home/user/phase2-evidence/baseline/` و`/home/user/phase2-evidence/after/` |
| محرك Blink / الويب الكامل وV8 | `BLOCKED` / `NOT TESTED` | خارج نطاق المرحلة 2؛ يتطلب ≥ 8 CPU / 30 GiB RAM / 110 GiB قرص |
| الدفع إلى GitHub (`git push`) / CI جديد | `BLOCKED` | لا توجد صلاحيات مصادقة/كتابة على المستودع البعيد |

---

## 2. العيوب المكتشفة والقرارات الهندسية

1. **حلقة لا نهائية عند نفاد الذاكرة في QuickJS (`third_party/quickjs/quickjs.c`):**
   - **السبب:** عند فشل تخصيص كائن الخطأ في `JS_ThrowError2` يتم تعيين `obj = JS_NULL`، لكن `build_backtrace` كانت تُستدعى على `JS_NULL` فتستدعي `JS_ThrowTypeErrorNotAnObject` بشكل متكرر حتى `stack-overflow`.
   - **الإصلاح:** حراسة `if (add_backtrace && !JS_IsNull(obj))` قبل `build_backtrace` (بالإضافة إلى إصلاحات `memcpy` الصفرية وإزاحة `M4` غير الموقّعة).
2. **إغلاق مقبس WebSocket في خادم الاختبار المحلي (`net/tests/fixtures/local_servers.py`):**
   - **السبب:** بقاء `rfile`/`wfile` مفتوحين في `serve_ws` بعد إغلاق `conn` تسبب في عدم وصول EOF في مسار `/bad-frame-eof`.
   - **الإصلاح:** إغلاق `rfile` و`wfile` في كتلة `finally` مع الإبقاء على مهلة حد الإطار الفارغ قابلة للاستئناف في `WebSocket::Recv`.
3. **استعادة تدقيق الذاكرة وحساب دفتر التطبيق في `TrackingAllocator` و`Application`:**
   - **السبب:** تراجع سابق في `tests/compiler` بسبب غياب حساب دفتر التطبيق في `Framebuffer`.
   - **الإصلاح:** تمرير دفتر التطبيق (`MemoryLedger`) إلى `Framebuffer` و`compiler/ultra/codegen.py` و`apps/hello-ultra/main.cpp`.

---

## 3. نتائج الاختبارات والمنقّحات (Sanitizers)

- **الاختبارات القياسية (Plain C++):** `9/9` PASS (`core_tests`, `gfx_tests`, `js_tests`, `net_tests`, `runtime_fuzz_tests`, `runtime_regression_tests`, `runtime_security_tests`, `runtime_tests`, `webrt_tests`) — السجل: `/home/user/phase2-evidence/formatted-all-second.log`.
- **ASan + UBSan + LSan:** `9/9` PASS — السجل: `/home/user/phase2-evidence/sanitizers/asan-ubsan-final.log`.
- **TSan:** `4/4` PASS (`core_tests`, `net_tests`, `runtime_tests`, `webrt_tests`) — السجل: `/home/user/phase2-evidence/sanitizers/tsan-final.log`.
- **اختبارات Python:**
  - `tests/ubuild`: 31/31 PASS (18.573s) — `ubuild-final.log`
  - `tests/compiler`: 23/23 PASS (25.323s) — `compiler-final.log`
  - `tests/sdk`: 20/20 PASS (9.359s) — `sdk-final.log`
  - `tests/sdk/sdk_flow_test.sh`: 32/32 PASS — `sdk-flow-final.log`
- **`hello-ultra`:** PASS مع ICU 78.2.0 وQuickJS وDawn-Vulkan (`allocs=1733 frees=1733 live=0 B`) — `hello-run-final.log`.

---

## 4. قياسات الأداء (قبل / بعد — GCC `-O2`، وسيط 5 عينات)

| المقياس | الأساس (Baseline) | بعد التعديل (After) | الملاحظة |
|---|---:|---:|---|
| `resources_10000_ms` | 314.498 ms | 2.557 ms | تقليص كلفة التخصيص/الحجز في المسار الساخن |
| `loop_100000_ms` | 6.857 ms | 9.272 ms | أثر طفيف من حراس الأمان/الإلغاء |
| `pool_100000_ms` | 39.297 ms | 35.704 ms | متقارب ضمن التباين الطبيعي |
| `alloc_100000_ms` | 7.600 ms | 8.752 ms | أثر تتبع الدفتر لكل تطبيق |
| `lifecycle_100_ms` | 7.182 ms | 7.006 ms | متقارب |
| `rss_bytes` | 56,217,600 B | 56,934,400 B | +0.7 MiB |
| `ubuild_matrix` (23 ملف ترجمة، `jobs=2`) | — | 13.775–13.977 s | تطابق بايتي نظيف (`clean byte identity = True`) |

---

## 5. القيود والمخاطر المعروفة

- `FileService` يوفّر وصولاً مقيداً بجذر نسبي (`openat`/`O_NOFOLLOW`) وليس عزل نظام تشغيل (OS sandbox).
- `getaddrinfo` في نظام DNS لا يزال حاجباً دون مهلة صارمة على مستوى النواة.
- `UBuild` موجّه لـ Linux/GCC/POSIX فقط.
- سجل الحزم (Registry) غير موقّع رقمياً (لا TUF/مصادقة ناشر).
- الاختبار العشوائي حتمي بالبذرة `0x504832` وليس coverage-guided fuzzing.

---

## 6. أوامر إعادة الإنتاج

```bash
python3 tools/uboot/uboot.py --jobs 2 --fail-on-skip test runtime_tests runtime_regression_tests runtime_security_tests core_tests gfx_tests js_tests net_tests webrt_tests runtime_fuzz_tests
python3 -m unittest discover -s tests/ubuild -v
python3 -m unittest discover -s tests/compiler -v
python3 -m unittest discover -s tests/sdk -v
```
