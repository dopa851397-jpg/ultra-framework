// اختبارات gfxvulkan — تُنفَّذ ضد Vulkan حقيقي (lavapipe/lvp هنا). لا Vulkan → SKIP صريح.
#include "../../core/include/ultra/log.hpp"
#include "ultra/gfxvulkan/vulkan_device.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>

using namespace ultra::gfxvulkan;

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond, name)                                                              \
  do {                                                                               \
    ++g_checks;                                                                      \
    if (!(cond)) { ++g_failures; std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, name); } \
  } while (0)

// بكسلات المثلث المتوقعة: بحجم 64x64 والمركز (32,32) المثلث يمتد على جزء من السطح
static size_t CountTrianglePixels(const std::vector<uint8_t>& rgba, size_t w, size_t h) {
  size_t n = 0;
  for (size_t i = 0; i < w * h; ++i) {
    const uint8_t r = rgba[i * 4 + 0], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2];
    // clear color ≈ (14, 20, 43)؛ أي بكسل "ملون" بفارق واضح هو من المثلث
    const int dr = std::abs(int(r) - 14), dg = std::abs(int(g) - 20), db = std::abs(int(b) - 43);
    if (dr + dg + db > 60) ++n;
  }
  return n;
}

int main() {
  auto device = VulkanDevice::Create(/*require_surface_extensions=*/false, /*prefer_lavapipe=*/true);
  if (!device) {
    std::fprintf(stderr, "SKIP: no usable Vulkan device (lavapipe/ICD) — nothing verified\n");
    return 0;
  }
  const auto& info = device->Info();
  std::fprintf(stderr,
               "[t] device='%s' api=%u.%u.%u type=%d lavapipe=%s qfamily=%u\n",
               info.device_name.c_str(), VK_API_VERSION_MAJOR(info.api_version),
               VK_API_VERSION_MINOR(info.api_version), VK_API_VERSION_PATCH(info.api_version),
               static_cast<int>(info.type), info.lavapipe ? "yes" : "no",
               info.graphics_queue_family);
  CHECK(!info.device_name.empty(), "device name reported");
  CHECK(info.graphics_queue_family != UINT32_MAX, "graphics queue family selected");

  constexpr uint32_t W = 64, H = 64;
  auto renderer = VulkanOffscreenRenderer::Create(device.get(), W, H);
  CHECK(renderer != nullptr, "offscreen renderer created (image+pipeline+cmdbuf+readback)");
  if (!renderer) {
    std::fprintf(stderr, "%d check(s), %d failure(s)\n", g_checks, g_failures);
    return 1;
  }

  CHECK(renderer->RenderFrame(0.35f), "frame 1 rendered (vkQueueSubmit + fence)");
  std::vector<uint8_t> px1;
  CHECK(renderer->ReadbackRGBA8(&px1), "readback 1 (vkMapMemory after fence)");
  CHECK(px1.size() == static_cast<size_t>(W) * H * 4, "readback size = W*H*4");
  if (px1.size() == static_cast<size_t>(W) * H * 4) {
    const size_t tri = CountTrianglePixels(px1, W, H);
    std::fprintf(stderr, "[t] triangle pixels (angle=0.35): %zu\n", tri);
    CHECK(tri > 40, "triangle actually drew (non-clear pixels > 40)");
    CHECK(tri < static_cast<size_t>(W) * H, "clear color still visible somewhere");
  }

  CHECK(renderer->RenderFrame(2.5f), "frame 2 rendered at different angle");
  std::vector<uint8_t> px2;
  CHECK(renderer->ReadbackRGBA8(&px2), "readback 2");
  if (px2.size() == px1.size()) {
    size_t diff = 0;
    for (size_t i = 0; i < px1.size(); ++i) if (px1[i] != px2[i]) ++diff;
    std::fprintf(stderr, "[t] differing bytes between angles: %zu\n", diff);
    CHECK(diff > 100, "rotation changes the image (angle push-constant effective)");
  }

  // التحقق من أن الخلفية لم تُمسَح بلون خاطئ: زاوية صفر = مثلث قائم للأعلى
  CHECK(renderer->RenderFrame(0.0f), "frame 3 at angle 0");
  std::vector<uint8_t> px0;
  CHECK(renderer->ReadbackRGBA8(&px0), "readback 3");
  if (px0.size() == static_cast<size_t>(W) * H * 4) {
    // قمة المثلث عند الأعلى (gl_Position y=-0.65) — الصف الأول يجب أن يبقى clear
    const uint8_t r = px0[0], g = px0[1], b = px0[2];
    CHECK(std::abs(int(r) - 14) + std::abs(int(g) - 20) + std::abs(int(b) - 43) <= 60,
          "top-left corner is clear color (not triangle spill)");
  }

  std::fprintf(stderr, "%d check(s), %d failure(s)\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
