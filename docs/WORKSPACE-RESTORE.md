# استعادة مساحة العمل (WORKSPACE-RESTORE) — بعد فقدان الملفات الكبيرة 2026-11-27

> **ما حدث**: لقطة مساحة العمل (cap ≈128 MB) أسقطت الملفات الكبيرة بصمت:
> `third_party/quickjs/` بالكامل (ما عدا `examples/`) و `my-web-renderer/` كاملًا
> (بما فيه `.git` و`icu/` و`icudtl.dat` 10.8 MB ومصادر `icu/source/data` 102 MB وV8/Blink).
> مصادر Ultra الصغيرة (`*.cpp/hpp/json ≤ ~2 MB`) نجت كاملة (138 ملف).
> هذه الصفحة هي وصفة الاستعادة الدقيقة — نفّذها أي جولة مستقبلية وجدت الوحدة مفقودة.

## 1. QuickJS (أساسي للبناء)

```bash
cd /home/user/ultra-framework
rm -rf third_party/quickjs
curl -fsSL -o /tmp/quickjs-2024-01-13.tar.xz https://bellard.org/quickjs/quickjs-2024-01-13.tar.xz
tar -xf /tmp/quickjs-2024-01-13.tar.xz -C /tmp
mv /tmp/quickjs-2024-01-13 third_party/quickjs
cat > third_party/quickjs/ultra.ub.json <<'JSON'
{ "name": "quickjs", "kind": "static_lib", "std": "c11",
  "sources": ["quickjs.c", "libregexp.c", "libunicode.c", "libbf.c", "cutils.c"],
  "include_dirs": ["."],
  "defines": ["_GNU_SOURCE", "CONFIG_VERSION=\"2024-01-13\"", "CONFIG_BIGNUM"],
  "cflags": ["-O2", "-fPIC", "-Wno-unused-parameter"],
  "deps": [],
  "link": ["m", "pthread", "dl"] }
JSON
```
**ملاحظتان**: `cutils.c` إلزامي (dbuf_* ـو `js_dbuf_*`) — نسيانه يسبب undefined references.
`defines` تُمرر حرفيًا للمترجم (لا shell) — الاقتباس الداخلي كما أعلاه صحيح (`\"` في JSON).

## 2. my-web-renderer (أساسي للـ ICU فقط — V8/Blink ليسا منتجات)

```bash
cd /home/user
rm -rf my-web-renderer
git clone --depth 1 --filter=blob:none --sparse https://github.com/dopa851397-jpg/my-web-renderer my-web-renderer
cd my-web-renderer
git sparse-checkout set icu
rm -rf icu/source/data          # 102 MB — icudtl.dat جاهز في icu/common/
git rev-parse HEAD              # يجب 28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48
```
النتيجة ~90 MB (42 MB `icu/` + 48 MB `.git`). **لا تُنزل V8/Blink** — لا منتج يحتاجهما؛
إعادة بنائهما محظورة هنا (B1/B2) والتحميل الكامل يُسقطه cap اللقطة مرة أخرى.
المستندات الوصفية من المستودع مؤرشفة في `docs/archive/my-web-renderer-upstream-docs/`
(المذكرات الكبيرة `REMOVED.txt`/`UNREACHABLE.txt`/`REACHABLE.txt` حُذفت عن عمد — تعاد بالاستنساخ).

## 3. حزم النظام (لا تبقى عبر الجلسات — تعاد دائمًا)

```bash
sudo apt-get install -y libvulkan-dev mesa-vulkan-drivers xvfb x11-utils x11-apps xauth \
     libx11-xcb-dev libxcb1-dev libwayland-dev wayland-protocols weston libxkbcommon-dev \
     libssl-dev libx11-dev libxkbcommon0 libx11-xcb1 libxcb1

# للمقارنة الإلكترونية (اختياري — يتطلب sudo والشبكة؛ ~300MB npm + حزم X/GTK):
# npm install electron    # /tmp/cmp
# sudo apt-get install -y libnspr4 libnss3 libasound2t64 libatk1.0-0t64 libatk-bridge2.0-0t64 \
#   libcups2t64 libdrm2 libxcomposite1 libxdamage1 libxrandr2 libgbm1 libxkbcommon0 \
#   libpango-1.0-0 libcairo2 libxfixes3 libgtk-3-0t64 xvfb
```
ملاحظة مثبتة 2026-11-28: بعد إعادة ضبط البيئة كانت الحزم الضرورية للبناء **غير** موجودة
(libvulkan-dev مفقود → فشل gfxvulkan_ultra) — ثبّت القائمة كاملة أعلاه دائمًا.

## 4. التحقق بعد الاستعادة

```bash
cd /home/user/ultra-framework
python3 tools/uboot/uboot.py build    # 23 module
python3 tools/uboot/uboot.py test     # 8/8 PASS
timeout 30 ./build/hello_ultra/hello_ultra   # RESULT: PASS + ١٬٢٣٤٫٥
```

**قاعدة دائمة**: لا تُضف أي ملف > ~50 MB لشجرة العمل (المخرَجات الثقيلة تذهب خارج `/home/user/ultra-framework`
أو تُطبع كأدوات pack خارجية). `build/` مستثناة من اللقطات أصلًا.

## 5. ملاحظة اللقطة (مهم): `build/` لا يُحفظ
- كل مخرجات التغليف (`build/pkg/...`: single-exe، .deb، libultra_runtime.so، reports)
  تُفقد مع اللقطة. الأدلة النصية محفوظة داخل المستودع في `docs/packaging/2026-11-27/`
  (sizes.txt، measurements.json، verify-report.json، library-mode.json، ...).
- أعد التوليد: `python3 tools/ultrapack/ultrapack.py analyze|single-exe|bundle|library|verify ...`
  (requires `ULTRA_RENDERER_ROOT=/home/user/my-web-renderer`).
