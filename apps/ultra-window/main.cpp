// ultra_window — إثبات نافذة أصلية حقيقية: X11 (libX11) + UltraGFX للرسم + UPAL للأحداث.
// تُشغَّل تحت خادم X حقيقي (أو Xvfb في البيئات عديمة الشاشة). بدون جلسة X ترفض بصراحةً.
// لا WebView، لا متصفح: بكسلات حقيقية تُرسم عبر XPutImage وتُقرأ عبر XGetImage.
#include "ultra/gfx/framebuffer.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include "ultra/upal/upal.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>

using ultra::LogLevel;
using ultra::SetLogLevel;

namespace {

// ARGB (ترتيب داخلي في Framebuffer) -> RGB24 مضغوط (ترتيب UPAL/X11)
std::vector<uint8_t> ArgbToRgb24(const ultra::gfx::Framebuffer& fb) {
  const uint32_t w = fb.Width(), h = fb.Height();
  std::vector<uint8_t> out(static_cast<size_t>(w) * h * 3);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      const uint32_t px = fb.Pixel(static_cast<int>(x), static_cast<int>(y));
      const size_t i = (static_cast<size_t>(y) * w + x) * 3;
      out[i + 0] = static_cast<uint8_t>((px >> 16) & 0xFF);  // R
      out[i + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);   // G
      out[i + 2] = static_cast<uint8_t>(px & 0xFF);          // B
    }
  }
  return out;
}

void DrawFrame(ultra::gfx::Framebuffer* fb, uint32_t frame, uint32_t w, uint32_t h) {
  fb->LinearGradientV(0, 0, static_cast<int>(w), static_cast<int>(h),
                      ultra::gfx::ARGB(255, 16, 24, 48), ultra::gfx::ARGB(255, 8, 64, 96));
  fb->FillRect(24, 24, static_cast<int>(w) - 48, 4, ultra::gfx::ARGB(255, 0, 200, 255));
  // كرة متحركة — تثبت أن الإطارات تُرسَم فعلًا وليست صورة ثابتة
  const float t = static_cast<float>(frame % 120) / 120.0f;
  const int cx = static_cast<int>(40.0f + t * static_cast<float>(w - 80));
  const int cy = static_cast<int>(static_cast<float>(h) * 0.62f);
  fb->FillCircle(cx, cy, 26, ultra::gfx::ARGB(255, 255, 170, 0));
  fb->DrawText5x7(24, 40, "ULTRA FRAMEWORK", 4, ultra::gfx::ARGB(255, 255, 255, 255));
  fb->DrawText5x7(24, 80, "Native X11 window - UltraGFX software pixels", 1,
                  ultra::gfx::ARGB(255, 170, 220, 255));
  char buf[96];
  std::snprintf(buf, sizeof(buf), "frame %u  |  libX11 + UPAL + UltraGFX", frame);
  fb->DrawText5x7(24, static_cast<int>(h) - 32, buf, 1, ultra::gfx::ARGB(255, 140, 200, 180));
}

}  // namespace

int main() {
  SetLogLevel(LogLevel::Info);
  const char* frames_env = std::getenv("ULTRA_WINDOW_FRAMES");
  const uint32_t max_frames = frames_env ? static_cast<uint32_t>(std::atoi(frames_env)) : 30;

  ultra::upal::WindowConfig cfg;
  cfg.title = "Ultra — native window (libX11 + UltraGFX)";
  cfg.width = 480;
  cfg.height = 320;
  cfg.min_width = 320;
  cfg.min_height = 240;
  cfg.resizable = true;

  auto window = ultra::upal::CreateWindow(cfg);
  if (!window) {
    std::fprintf(stderr, "ultra-window: no X11 session — refusing to fake a window (exit 3)\n");
    return 3;
  }
  window->Show();

  ultra::gfx::Framebuffer fb(cfg.width, cfg.height);
  uint32_t presented = 0;
  bool user_closed = false;
  const uint64_t t0 = ultra::MonotonicMs();
  for (uint32_t frame = 0; frame < max_frames && !user_closed; ++frame) {
    DrawFrame(&fb, frame, cfg.width, cfg.height);
    const auto rgb = ArgbToRgb24(fb);
    if (!window->PresentRGB24(rgb.data(), static_cast<size_t>(cfg.width) * 3, cfg.width, cfg.height)) {
      std::fprintf(stderr, "ultra-window: PresentRGB24 failed at frame %u\n", frame);
      return 4;
    }
    ++presented;
    std::vector<ultra::upal::Event> events;
    window->PumpEvents(&events);
    for (const auto& e : events)
      if (e.type == ultra::upal::EventType::kClose) user_closed = true;
    usleep(16 * 1000);  // ~60 إطار/ث
  }

  // تحقق حقيقي: اقرأ ما معروض فعلًا واحسب البكسلات غير الخلفية
  std::vector<uint8_t> back;
  const bool read_ok = window->ReadbackRGB24(&back);
  size_t non_bg = 0;
  if (read_ok) {
    const size_t px = back.size() / 3;
    for (size_t i = 0; i < px; ++i) {
      // الخلفية تدرّج من (16,24,48)؛ نعدّ أي بكسل مختلف بوضوح عنها
      const int r = back[i * 3], g = back[i * 3 + 1], b = back[i * 3 + 2];
      if (std::abs(r - 16) + std::abs(g - 24) + std::abs(b - 48) > 60) ++non_bg;
    }
  }
  const uint64_t dt = ultra::MonotonicMs() - t0;
  std::printf("[ultra-window] presented=%u frames in %llu ms (readback_ok=%s non_bg_pixels=%zu)\n",
              presented, (unsigned long long)dt, read_ok ? "yes" : "no", non_bg);
  window->Hide();
  window.reset();

  const bool pass = presented >= (max_frames > 10 ? 10u : max_frames) && read_ok && non_bg > 1000;
  std::printf("[ultra-window] RESULT: %s\n", pass ? "PASS" : "FAIL");
  return pass ? 0 : 5;
}
