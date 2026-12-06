#include "ultra/application.hpp"
#include "ultra/runtime_abi.h"
#include "ultra/log.hpp"
#include "ultra/js/engine.hpp"
#include "ultra/js/bindings.hpp"
#include "ultra/version.hpp"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>
#include <memory>
#include <mutex>

// البايتات المولّدة من main.js وقت البناء — الملف مُضمَّن داخل الثنائي النهائي،
// لا يقرأ من القرص عند التشغيل، ولا يحتاج Node/Bun/المتصفح.
extern const unsigned char kEmbeddedMainJs[];
extern const unsigned long kEmbeddedMainJsLen;

namespace {
const char kAppId[] = "@APP_ID@";
const char kAppVersion[] = "@VERSION@";
struct RunState {
  std::mutex mu;
  bool js_ok = false;
  std::string marker, error, engine;
};
}  // namespace

int main(int argc, char** argv) {
  if (ultra_runtime_check_abi(ULTRA_RUNTIME_ABI_VERSION) != ULTRA_OK) return 78;
  std::string out_dir = ".";
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--out-dir") && i + 1 < argc) out_dir = argv[++i];
    else if (!std::strcmp(argv[i], "--window")) {
      std::fprintf(stderr,
          "[ultra] window mode is BLOCKED in this SDK build — rendering lands with L1/L2 "
          "(Blink integration). Use headless (default).\n");
      return 64;
    }
  }

  ultra::Application app;
  ultra::ApplicationOptions opts;
  opts.app_id = kAppId;
  opts.headless = true;
  // بلا ICU ولا شبكة ولا نوافذ — هذا القالب لا يستدعي أيًا منهم؛ وبهذا يعمل
  // الثنائي على جهاز نظيف دون my-web-renderer أو icudtl.dat.
  opts.report_out = out_dir + "/ultra-report.json";
  opts.ucl_report_out = out_dir + "/ultra-ucl-report.json";
  opts.frame_out = out_dir + "/ultra-frame.ppm";

  if (!app.Initialize(opts)) {
    std::fprintf(stderr, "FATAL: Ultra initialization failed\n");
    return 1;
  }
  auto& ctx = app.Context();
  auto state = std::make_shared<RunState>();

  int rc = 0;
  ctx.loop.Post([&rc, state, ledger = app.Ledger()] {
    ultra::js::EngineOptions jsopts; jsopts.ledger = ledger;
    auto engine = ultra::js::Engine::Create(ultra::js::EngineKind::kQuickJS, jsopts);
    if (!engine) {
      std::fprintf(stderr, "FATAL: JS engine unavailable\n");
      rc = 1;
      return;
    }
    const auto caps = engine->Capabilities();
    const auto jsctx = engine->NewContext();
    if (!jsctx) { rc = 1; return; }
    ultra::js::InstallConsole(*jsctx);
    std::string src(reinterpret_cast<const char*>(kEmbeddedMainJs), kEmbeddedMainJsLen);
    std::string out, err;
    std::lock_guard<std::mutex> lock(state->mu);
    state->engine = caps.engine_name + " " + caps.engine_version;
    if (!jsctx->EvalScript(src, &out, &err)) {
      // خطأ JS حقيقي (مثل استثناء) — لا يُخفى، ولا تُخترع نتيجة
      std::fprintf(stderr, "[ultra] JS exception: %s\n", err.c_str());
      state->error = err;
      rc = 1;
      return;
    }
    state->js_ok = true;
    state->marker = out;
    std::fprintf(stderr, "[ultra] %s %s — eval ok\n", caps.engine_name.c_str(), caps.engine_version.c_str());
    std::printf("%s\n", out.c_str());
  });
  ctx.loop.Post([&ctx] { ctx.loop.Quit(); });

  const int loop_rc = app.Run();

  {
    std::lock_guard<std::mutex> lock(state->mu);
    std::ofstream f(opts.report_out, std::ios::binary | std::ios::trunc);
    f << "{\n  \"app_id\": \"" << kAppId << "\",\n  \"version\": \"" << kAppVersion << "\",\n"
      << "  \"ultra_version\": \"" << ultra::VersionString() << "\",\n"
      << "  \"engine\": \"" << state->engine << "\",\n"
      << "  \"js_ok\": " << (state->js_ok ? "true" : "false") << ",\n"
      << "  \"marker\": \"" << state->marker << "\",\n"
      << "  \"error\": \"" << state->error << "\",\n"
      << "  \"result\": \"" << ((state->js_ok && loop_rc == 0) ? "PASS" : "FAIL") << "\"\n}\n";
  }
  if (rc != 0) return rc;
  return loop_rc;
}
