// Ultra JS — طبقة ربط اختيارية (لا تشكّل جزءًا من النواة).
// تطبيقات Ultra تستدعي هذه لتركيب bindings قياسية؛ النواة لا تفرضها.
#include "ultra/js/bindings.hpp"
#include "ultra/log.hpp"
#include <cstdio>
#include <vector>
namespace ultra::js {
void InstallConsole(Context& ctx) {
  const auto printer = [](const char* level) {
    return [level](const std::vector<Value>& args) -> Value {
      std::fprintf(stderr, "[js·%s]", level);
      for (const auto& a : args) std::fprintf(stderr, " %s", a.AsString().c_str());
      std::fprintf(stderr, "\n");
      return Value{};
    };
  };
  ctx.DefineNativeFunction("__ultra_console_log",   printer("log"),   0);
  ctx.DefineNativeFunction("__ultra_console_info",  printer("info"),  0);
  ctx.DefineNativeFunction("__ultra_console_warn",  printer("warn"),  0);
  ctx.DefineNativeFunction("__ultra_console_error", printer("error"), 0);
  std::string err;
  if (!ctx.EvalScript(R"JS(
    globalThis.console = {
      log:   (...a) => __ultra_console_log(...a),
      info:  (...a) => __ultra_console_info(...a),
      warn:  (...a) => __ultra_console_warn(...a),
      error: (...a) => __ultra_console_error(...a),
    };
  )JS", nullptr, &err))
    ULTRA_LOG_ERROR("js", "failed to install console: %s", err.c_str());
}
void InstallGcFunction(Context& ctx) {
  Engine& engine = ctx.Owner();     // REAL GC: يجبر المحرك على جمع القمامة الكامل
  ctx.DefineNativeFunction("gc", [&engine](const std::vector<Value>&) -> Value {
    engine.CollectGarbage();
    return Value{};
  }, 0);
}
}  // namespace ultra::js
