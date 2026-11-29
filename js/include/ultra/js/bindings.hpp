// Ultra JS — طبقة ربط اختيارية (لا تشكّل جزءًا من النواة).
// تطبيقات Ultra تستدعي هذه لتركيب bindings قياسية؛ النواة لا تفرضها.
#pragma once
#include <string>
#include "ultra/js/engine.hpp"
namespace ultra::js {
// console.log/info/warn/error → stderr مع بادئة [js] (stdout يبقى نظيفًا لمخرجات machine)
// + console.time/timeEnd (monotonic) و console.count — كلها حقيقية، لا شكلية.
void InstallConsole(Context& ctx);
// globalThis.gc() — دالة رسمية للتشخيص (تتطلب supports_gc_api)
void InstallGcFunction(Context& ctx);
}  // namespace ultra::js
