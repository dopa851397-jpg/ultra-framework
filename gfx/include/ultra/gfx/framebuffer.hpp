// UltraGFX — software rendering core for Ultra Framework (headless-friendly,
// zero GPU dependency). Real pixels, real blending, real text via 5x7 font.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "ultra/memory.hpp"

namespace ultra::gfx {

constexpr uint32_t ARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
  return (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
}

class Framebuffer {
 public:
  Framebuffer(uint32_t width, uint32_t height);
  Framebuffer(uint32_t width, uint32_t height, std::shared_ptr<MemoryLedger> ledger);
  ~Framebuffer();

  uint32_t Width() const { return width_; }
  uint32_t Height() const { return height_; }
  uint32_t Pixel(int x, int y) const;   // 0 if out of bounds
  void SetPixel(int x, int y, uint32_t argb);   // clipped; straight copy, no blend
  void BlendPixel(int x, int y, uint32_t argb); // source-over with 8-bit alpha

  void Clear(uint32_t argb);
  void FillRect(int x, int y, int w, int h, uint32_t argb);
  void FillCircle(int cx, int cy, int radius, uint32_t argb);
  void DrawLine(int x0, int y0, int x1, int y1, uint32_t argb);
  void LinearGradientV(int x, int y, int w, int h, uint32_t top, uint32_t bottom);
  void DrawText5x7(int x, int y, const std::string& text, int scale, uint32_t argb);
  void DropShadowRect(int x, int y, int w, int h, uint32_t argb, int spread);  // soft shadow

  bool SavePpm(const std::string& path) const;
  uint64_t NonBackgroundPixels(uint32_t background) const;

 private:
  uint32_t width_, height_;
  std::vector<uint32_t, TrackingAllocator<uint32_t>> pixels_;
};

}  // namespace ultra::gfx
