// ultra_bench — قياس أداء حقيقي على هذه الآلة (لا أرقام مُختلقة).
// يطبع JSON lines: {"metric": ..., "value": ..., "unit": ...} + ترويسة البيئة للتوثيق الصادق.
#include "ultra/gfx/framebuffer.hpp"
#include "ultra/gfxvulkan/vulkan_device.hpp"
#include "ultra/js/engine.hpp"
#include "ultra/js/bindings.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"

#include <unicode/unum.h>
#include <unicode/udata.h>
#include <unicode/utypes.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace ultra;

static void PrintEnv() {
  std::ifstream cpuinfo("/proc/cpuinfo");
  std::string line, model = "unknown";
  while (std::getline(cpuinfo, line))
    if (line.rfind("model name", 0) == 0) { model = line.substr(line.find(':') + 2); break; }
  std::ifstream meminfo("/proc/meminfo");
  uint64_t mem_kb = 0;
  std::getline(meminfo, line);
  if (line.rfind("MemTotal:", 0) == 0) mem_kb = std::stoull(line.substr(9));
  std::printf("{\"env\": {\"cpu\": \"%s\", \"cores\": %u, \"mem_mb\": %llu, \"os\": \"linux\"}}\n",
              model.c_str(), std::thread::hardware_concurrency(),
              (unsigned long long)(mem_kb / 1024));
}

static void Emit(const char* metric, double value, const char* unit) {
  std::printf("{\"metric\": \"%s\", \"value\": %.3f, \"unit\": \"%s\"}\n", metric, value, unit);
}

int main() {
  SetLogLevel(LogLevel::Error);
  PrintEnv();

  // ---- JS: fib(25) عبر QuickJS (3 جولات، أفضل قيمة) ----
  {
    auto engine = js::Engine::Create(js::EngineKind::kQuickJS);
    auto ctx = engine->NewContext();
    double best = 1e18;
    for (int i = 0; i < 3; ++i) {
      const uint64_t t0 = MonotonicMs();
      std::string out, err;
      ctx->EvalScript(
          "(function fib(n){ return n < 2 ? n : fib(n-1) + fib(n-2); })(25)", &out, &err);
      const uint64_t dt = MonotonicMs() - t0;
      if (dt < best) best = static_cast<double>(dt);
    }
    Emit("js_fib25_quickjs", best, "ms");
  }

  // ---- JS: تقييم تعبير حسابي ×10000 ----
  {
    auto engine = js::Engine::Create(js::EngineKind::kQuickJS);
    auto ctx = engine->NewContext();
    const uint64_t t0 = MonotonicMs();
    for (int i = 0; i < 10000; ++i) {
      std::string out, err;
      ctx->EvalScript("let x = 0; for (let k = 0; k < 100; k++) x += k * 1.5; x", &out, &err);
    }
    Emit("js_small_script_x10000", (double)(MonotonicMs() - t0), "ms");
  }

  // ---- ICU: تنسيق أرقام عربية (ar@numbers=arab) ×10000 ----
  // تحميل البيانات الحقيقي (icudtl.dat من my-web-renderer) — بدونها تفشل الأرقام العربية دائمًا
  std::vector<char> icu_bytes;   // يجب أن يبقى حيًا طوال عمل ICU (ICU تقرأ من ذاكرتنا مباشرة)
  {
    const char* root = std::getenv("ULTRA_RENDERER_ROOT");
    const std::string dat = std::string(root ? root : "/home/user/my-web-renderer") + "/icu/common/icudtl.dat";
    std::ifstream f(dat, std::ios::binary | std::ios::ate);
    if (f) {
      const std::streamsize size = f.tellg();
      f.seekg(0);
      icu_bytes.resize(static_cast<size_t>(size));
      if (f.read(icu_bytes.data(), size)) {
        UErrorCode status = U_ZERO_ERROR;
        udata_setCommonData(icu_bytes.data(), &status);   // ICU تتحقق من الصورة نفسها
        if (U_FAILURE(status))
          std::printf("{\"metric\": \"icu_data_load\", \"value\": null, \"unit\": \"bytes\", \"note\": \"udata_setCommonData failed: %d\"}\n", (int)status);
      }
    } else {
      std::printf("{\"metric\": \"icu_data_load\", \"value\": null, \"unit\": \"bytes\", \"note\": \"icudtl.dat not readable at %s\"}\n", dat.c_str());
    }
  }
  {
    UErrorCode status = U_ZERO_ERROR;
    UNumberFormat* fmt = unum_open(UNUM_DECIMAL, nullptr, -1, "ar@numbers=arab", nullptr, &status);
    if (fmt && U_SUCCESS(status)) {
      UChar buf[64];
      const uint64_t t0 = MonotonicMs();
      for (int i = 0; i < 10000; ++i) {
        status = U_ZERO_ERROR;
        unum_formatDouble(fmt, 1234567.891, buf, 64, nullptr, &status);
      }
      Emit("icu_format_ar_x10000", (double)(MonotonicMs() - t0), "ms");
      unum_close(fmt);
    } else {
      std::printf("{\"metric\": \"icu_format_ar_x10000\", \"value\": null, \"unit\": \"ms\", \"note\": \"unum_open failed\"}\n");
    }
  }

  // ---- UltraGFX: 800×600 clear + gradient + نص ×60 إطار ----
  {
    gfx::Framebuffer fb(800, 600);
    const uint64_t t0 = MonotonicMs();
    for (int f = 0; f < 60; ++f) {
      fb.LinearGradientV(0, 0, 800, 600, gfx::ARGB(255, 16, 24, 48), gfx::ARGB(255, 8, 64, 96));
      fb.FillCircle(100 + f * 10, 300, 40, gfx::ARGB(255, 0, 220, 180));
      fb.DrawText5x7(24, 32, "ULTRA BENCH FRAME", 3, gfx::ARGB(255, 255, 255, 255));
    }
    const double total_ms = (double)(MonotonicMs() - t0);
    Emit("gfx_frame_800x600_x60", total_ms, "ms");
    Emit("gfx_frame_800x600_avg", total_ms / 60.0, "ms/frame");
    Emit("gfx_frame_800x600_fps_equiv", total_ms > 0.0 ? (60.0 * 1000.0 / total_ms) : 0.0, "frames/s");
  }

  // ---- Vulkan (lavapipe): 120 إطار offscreen 128×128 ----
  {
    auto device = gfxvulkan::VulkanDevice::Create(false, true);
    if (device) {
      auto renderer = gfxvulkan::VulkanOffscreenRenderer::Create(device.get(), 128, 128);
      if (renderer) {
        const uint64_t t0 = MonotonicMs();
        int frames = 0;
        for (int f = 0; f < 120; ++f) if (renderer->RenderFrame(f * 0.05f)) ++frames;
        const double total_ms = (double)(MonotonicMs() - t0);
        Emit("vk_lavapipe_offscreen_128px_x120", total_ms, "ms");
        Emit("vk_lavapipe_frames_rendered", (double)frames, "frames");
        if (frames > 0) Emit("vk_lavapipe_avg_frame", total_ms / frames, "ms/frame");
      }
    } else {
      std::printf("{\"metric\": \"vk_lavapipe_offscreen_128px_x120\", \"value\": null, \"unit\": \"ms\", \"note\": \"no Vulkan device\"}\n");
    }
  }

  return 0;
}
