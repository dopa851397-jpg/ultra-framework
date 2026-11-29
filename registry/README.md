# registry/ — سجل Ultra SDK المحلي (content-addressed)

`index.json` يشير إلى blobs غير موجودة في git عمدًا (ثنائيّات ضخمة — لا تُرفع).

لإعادة توليدها محليًا:
1. `ULTRA_RENDERER_ROOT=... python3 tools/sdk/pack_sdk.py --out-dir sdk-dist`
2. `python3 tools/registry/registry.py add --registry . --file sdk-dist/ultra-sdk-*.tar.gz` (أو الأمر المعتمد في `docs/SDK-ARCHITECTURE.md`)
3. `index.json` يتحدّث بالبصمة تلقائيًا؛ اختبار `tests/sdk/sdk_flow_test.sh` يستهلك `registry/`.

لا تُسجَّل ملفات الـ blobs في git — المصدر هو `sdk-dist/` (غير متتبعة أيضًا) وأدوات الحزم.
