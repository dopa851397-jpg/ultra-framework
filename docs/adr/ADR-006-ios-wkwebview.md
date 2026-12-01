# ADR 006 IOS WKWEBVIEW — iOS/iPadOS — WKWebView فقط (لا Blink أصيل)

**الحالة:** تاريخي؛ متجاوز في قرار جعل WKWebView المنتج النهائي بقرار [ADR 0002](../architecture/decisions/0002-ios-no-webview-product.md) بتاريخ 2026-12-01، امتثالًا لتعليمات المالك الحالية. حل iOS البديل **OPEN / NOT TESTED**. · **التاريخ الأصلي:** 2026-11-27

## السياق
- سياسات Apple تمنع محركات طرف ثالث خارج WebKit على iOS (باستثناء DMA في الاتحاد الأوروبي منذ iOS 17.4 — نطاق محدود وغير عملي لنشر عام).
- Chrome على iOS = WKWebView + واجهة Google. Ultra يجب أن يتبنى نفس النموذج: محرك web = WKWebView؛ طبقة Ultra أصيلة (Swift/ObjC++) للكل غير الويب؛ Metal للرسوميات المخصصة؛ WKWebView لحمولة HTML/CSS/JS.
- الفرق الجوهري عن المنصات الأخرى: **تجانس HTML/CSS/JS غير مضمون** عبر إصدارات iOS (WebKit يتبع النظام). لذلك UCL على iOS يكشف قدرات WebKit الفعلية وقت التشغيل (عن طريق تقييم JS صغير عبر WKUserScript عند الإقلاع أو WKWebViewConfiguration)، لا رقم iOS.

## القرار
1. لا يُبنى/يُشحن Blink على iOS/iPadOS.
2. UCL-iOS: اكتشاف ميزات WebKit بـ feature-detect JS (`CSS.supports`, `WebGLRenderingContext`, `WebAssembly.validate`, OffscreenCanvas, …) وتمرير النتيجة للنظام كـ capabilities.
3. Metal للكل رسوميات/وسائط خارج WebView؛ التنسيق عبر CAMetalLayer.
4. MSV مقترح iOS 16 (يتحقق من SDK الحالي)؛ 15 وأدناه مرفوض (لا يمكن بناؤه بأدوات Xcode الحديثة + ثغرات WebKit غير مصححة).

## النتائج
- التوافق على iOS = «التوافق مع WebKit المشحون مع النظام» — نرث حدوده ونوائمه، ولا نضيف مخاطر.
- اختبار iOS يشمل iOS 16 (MSV), 17, 26 — داخل Matrix CSV (I01–I05).
