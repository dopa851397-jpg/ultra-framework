// ultra_app_demo — التطبيق الكامل: Application windowed + UPAL (X11) + UltraGFX + حلقة حدثية.
// إثبات end-to-end: تهيئة → نافذة → رسم إطارات متحركة → ضخ أحداث → إغلاق → تدقيق تسريب.
#include "ultra/application.hpp"
#include "ultra/gfx/framebuffer.hpp"
#include "ultra/log.hpp"
#include "ultra/upal/upal_window_adapter.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

using ultra::Application;
using ultra::ApplicationOptions;
using ultra::AppEvent;
using ultra::AppEventType;
using ultra::IAppWindow;
using ultra::gfx::ARGB;
using ultra::gfx::Framebuffer;
using ultra::upal::UpalWindowAdapter;

namespace {

std::vector<uint8_t> ArgbToRgb24(const Framebuffer& fb) {
  const uint32_t w = fb.Width(), h = fb.Height();
  std::vector<uint8_t> out(static_cast<size_t>(w) * h * 3);
  for (uint32_t y = 0; y < h; ++y)
    for (uint32_t x = 0; x < w; ++x) {
      const uint32_t px = fb.Pixel(static_cast<int>(x), static_cast<int>(y));
      const size_t i = (static_cast<size_t>(y) * w + x) * 3;
      out[i + 0] = static_cast<uint8_t>((px >> 16) & 0xFF);
      out[i + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);
      out[i + 2] = static_cast<uint8_t>(px & 0xFF);
    }
  return out;
}

}  // namespace

int main() {
  ultra::SetLogLevel(ultra::LogLevel::Info);
  const char* frames_env = std::getenv("ULTRA_APP_DEMO_FRAMES");
  const uint32_t max_frames = frames_env ? static_cast<uint32_t>(std::atoi(frames_env)) : 45;

  Application app;
  ApplicationOptions options;
  options.app_id = "com.ultra.appdemo";
  options.headless = false;
  options.windowed = true;
  options.initial_grants = {ultra::Permission::kWindowCreation};
  options.handle_signals = true;
  options.window_width = 480;
  options.window_height = 320;
  options.window_title = "Ultra — Application windowed runtime";
  options.frame_interval_ms = 16;
  options.frame_out = "ultra-app-demo-frame.ppm";
  options.report_out = "ultra-app-demo-report.json";
  options.ucl_report_out = "ultra-app-demo-ucl.json";
  options.window_factory = []() -> std::unique_ptr<IAppWindow> {
    ultra::upal::WindowConfig cfg;
    cfg.title = "Ultra — Application windowed runtime";
    cfg.width = 480;
    cfg.height = 320;
    cfg.resizable = true;
    auto window = ultra::upal::CreateWindow(cfg);
    if (!window) return nullptr;
    return std::make_unique<UpalWindowAdapter>(std::move(window));
  };

  if (!app.Initialize(options)) {
    std::fprintf(stderr, "ultra-app-demo: Initialize failed — refusing to fake success (exit 3)\n");
    return 3;
  }
  IAppWindow* window = app.Window();
  if (!window) {
    std::fprintf(stderr, "ultra-app-demo: Window() null after successful Initialize — bug\n");
    app.Shutdown();
    return 4;
  }

  // unique_ptr بدل stack object: يُحرَّر داخل آخر إطار قبل Shutdown داخل Run()
  // حتى يرى تدقيق التسريبات الحالة الحقيقية (صفر) بدل إطار ما زال حيًا على مكدس main.
  auto fb = std::make_unique<Framebuffer>(options.window_width, options.window_height);
  Framebuffer* fb_raw = fb.get();
  app.SetFrameCallback([&app, &fb, fb_raw, window, max_frames](uint64_t frame, double /*delta_s*/) {
    Framebuffer& fbref = *fb_raw;
    fbref.LinearGradientV(0, 0, 480, 320, ARGB(255, 20, 30, 60), ARGB(255, 10, 70, 90));
    const int cx = static_cast<int>(60.0 + (static_cast<double>(frame) / 45.0) * 360.0);
    fbref.FillCircle(cx % 480, 200, 22, ARGB(255, 0, 220, 180));
    fbref.DrawText5x7(24, 32, "ULTRA APP RUNTIME", 3, ARGB(255, 255, 255, 255));
    fbref.DrawText5x7(24, 72, "Application + UPAL + windowed loop", 1, ARGB(255, 150, 210, 255));
    char buf[64];
    std::snprintf(buf, sizeof(buf), "frame %llu", (unsigned long long)frame);
    fbref.DrawText5x7(24, 292, buf, 1, ARGB(255, 120, 200, 170));
    const auto rgb = ArgbToRgb24(fbref);
    window->PresentRGB24(rgb.data(), 480 * 3, 480, 320);
    if (frame + 1 >= max_frames) {
      ULTRA_LOG_INFO("app-demo", "reached %u frames — quitting", max_frames);
      fb.reset();  // تحرير قبل Shutdown (تدقيق التسريبات يحدث داخل Run)
      app.Context().loop.Quit();
    }
  });

  const int rc = app.Run();
  // Run() نفسه يُجري Shutdown + تدقيق التسريبات (exit=2 إن وُجدت)
  std::printf("[ultra-app-demo] exit_code=%d\n", rc);
  std::printf("[ultra-app-demo] RESULT: %s\n", rc == 0 ? "PASS" : "FAIL");
  return rc;
}
