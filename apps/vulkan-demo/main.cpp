// vulkan_demo — مثلث Vulkan حقيقي يقدَّم داخل نافذة X11 أصلية عبر swapchain + VK_KHR_xcb_surface.
// يعمل على lavapipe (lvp) أو أي GPU Vulkan حقيقي. بدون X/Vulkan: رفض صريح (لا محاكاة).
#include "ultra/gfxvulkan/vulkan_device.hpp"
#include "ultra/log.hpp"
#include "ultra/time.hpp"
#include "ultra/upal/upal.hpp"

#include <X11/Xlib.h>
#include <X11/Xlib-xcb.h>
#include <xcb/xcb.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <unistd.h>

using ultra::LogLevel;
using ultra::SetLogLevel;

int main() {
  SetLogLevel(LogLevel::Info);
  const char* frames_env = std::getenv("ULTRA_VULKAN_FRAMES");
  const uint32_t max_frames = frames_env ? static_cast<uint32_t>(std::atoi(frames_env)) : 90;

  ultra::upal::WindowConfig cfg;
  cfg.title = "Ultra — Vulkan swapchain (lavapipe)";
  cfg.width = 480;
  cfg.height = 320;
  cfg.resizable = true;

  auto window = ultra::upal::CreateWindow(cfg);
  if (!window) {
    std::fprintf(stderr, "vulkan-demo: no X11 session — refusing to fake a window (exit 3)\n");
    return 3;
  }
  window->Show();

  // surface على نفس اتصال X المستخدم للنافذة (Xlib↔xcb bridge) — لا اتصال ثانٍ
  Display* display = static_cast<Display*>(window->NativeDisplay());
  xcb_connection_t* xcb = display ? XGetXCBConnection(display) : nullptr;
  if (!xcb) {
    std::fprintf(stderr, "vulkan-demo: XGetXCBConnection failed (exit 4)\n");
    return 4;
  }

  auto device = ultra::gfxvulkan::VulkanDevice::Create(/*require_surface_extensions=*/true);
  if (!device) {
    std::fprintf(stderr, "vulkan-demo: no usable Vulkan device with swapchain support (exit 5)\n");
    return 5;
  }

  auto renderer = ultra::gfxvulkan::VulkanSwapchainRenderer::Create(
      device.get(), xcb, static_cast<uint32_t>(window->NativeHandle()), cfg.width, cfg.height);
  if (!renderer) {
    std::fprintf(stderr, "vulkan-demo: swapchain renderer creation failed (exit 6)\n");
    return 6;
  }

  uint32_t presented = 0;
  bool user_closed = false;
  const uint64_t t0 = ultra::MonotonicMs();
  const float dt = 2.0f * 3.14159265f / 60.0f;
  float angle = 0.0f;
  for (uint32_t frame = 0; frame < max_frames && !user_closed; ++frame) {
    if (!renderer->RenderFrame(angle)) {
      std::fprintf(stderr, "vulkan-demo: RenderFrame failed at frame %u\n", frame);
      return 7;
    }
    ++presented;
    angle += dt;
    std::vector<ultra::upal::Event> events;
    window->PumpEvents(&events);
    for (const auto& e : events)
      if (e.type == ultra::upal::EventType::kClose) user_closed = true;
    usleep(16 * 1000);
  }
  const uint64_t ms = ultra::MonotonicMs() - t0;
  std::printf("[vulkan-demo] presented=%u frames in %llu ms device='%s' lavapipe=%s\n", presented,
              (unsigned long long)ms, device->Info().device_name.c_str(),
              device->Info().lavapipe ? "yes" : "no");
  window->Hide();
  window.reset();

  const bool pass = presented >= (max_frames > 30 ? 30u : max_frames);
  std::printf("[vulkan-demo] RESULT: %s\n", pass ? "PASS" : "FAIL");
  return pass ? 0 : 8;
}
