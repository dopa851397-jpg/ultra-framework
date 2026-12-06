#include "ultra/gfx/framebuffer.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <stdexcept>

namespace ultra::gfx {

const uint8_t* GlyphRows(char c);   // font5x7.cpp

namespace {
size_t PixelCount(uint32_t width, uint32_t height) {
  if (!width || !height || width > 16384 || height > 16384 || uint64_t(width) * height > 64ull * 1024 * 1024)
    throw std::length_error("framebuffer dimensions exceed bounded software surface");
  return size_t(width) * height;
}
}
Framebuffer::Framebuffer(uint32_t width, uint32_t height) : Framebuffer(width, height, {}) {}
Framebuffer::Framebuffer(uint32_t width, uint32_t height, std::shared_ptr<MemoryLedger> ledger)
    : width_(width), height_(height), pixels_(PixelCount(width, height), TrackingAllocator<uint32_t>(std::move(ledger))) {
  std::fill(pixels_.begin(), pixels_.end(), ARGB(255, 0, 0, 0));
}
Framebuffer::~Framebuffer() = default;

uint32_t Framebuffer::Pixel(int x, int y) const {
  if (x < 0 || y < 0 || static_cast<uint32_t>(x) >= width_ || static_cast<uint32_t>(y) >= height_) return 0;
  return pixels_[static_cast<size_t>(y) * width_ + x];
}
void Framebuffer::SetPixel(int x, int y, uint32_t argb) {
  if (x < 0 || y < 0 || static_cast<uint32_t>(x) >= width_ || static_cast<uint32_t>(y) >= height_) return;
  pixels_[static_cast<size_t>(y) * width_ + x] = argb;
}
void Framebuffer::BlendPixel(int x, int y, uint32_t argb) {
  if (x < 0 || y < 0 || static_cast<uint32_t>(x) >= width_ || static_cast<uint32_t>(y) >= height_) return;
  const uint8_t a = static_cast<uint8_t>((argb >> 24) & 0xFF);
  if (a == 255) { pixels_[size_t(y) * width_ + x] = argb; return; }
  if (a == 0) return;
  const uint32_t dst = pixels_[size_t(y) * width_ + x];
  const uint32_t inv = 255 - a;
  const uint8_t r = static_cast<uint8_t>((((argb >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * inv) / 255);
  const uint8_t g = static_cast<uint8_t>((((argb >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * inv) / 255);
  const uint8_t b = static_cast<uint8_t>(((argb & 0xFF) * a + (dst & 0xFF) * inv) / 255);
  pixels_[size_t(y) * width_ + x] = ARGB(255, r, g, b);
}
void Framebuffer::Clear(uint32_t argb) { std::fill(pixels_.begin(), pixels_.end(), argb); }

void Framebuffer::FillRect(int x, int y, int w, int h, uint32_t argb) {
  const int x0 = std::max(0, x), y0 = std::max(0, y);
  const int x1 = std::min(static_cast<int>(width_), x + w), y1 = std::min(static_cast<int>(height_), y + h);
  for (int j = y0; j < y1; ++j)
    for (int i = x0; i < x1; ++i) BlendPixel(i, j, argb);
}

void Framebuffer::DropShadowRect(int x, int y, int w, int h, uint32_t argb, int spread) {
  for (int i = spread; i >= 1; --i) {
    const uint8_t a = static_cast<uint8_t>((argb >> 24) / (spread + 1));
    FillRect(x - i, y - i, w + 2 * i, h + 2 * i, (uint32_t(a) << 24) | (argb & 0x00FFFFFF));
  }
  FillRect(x, y, w, h, argb);
}

void Framebuffer::FillCircle(int cx, int cy, int radius, uint32_t argb) {
  const int r2 = radius * radius;
  for (int j = cy - radius; j <= cy + radius; ++j) {
    for (int i = cx - radius; i <= cx + radius; ++i) {
      const int dx = i - cx, dy = j - cy;
      if (dx * dx + dy * dy <= r2) BlendPixel(i, j, argb);
    }
  }
}

void Framebuffer::DrawLine(int x0, int y0, int x1, int y1, uint32_t argb) {
  const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    BlendPixel(x0, y0, argb);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Framebuffer::LinearGradientV(int x, int y, int w, int h, uint32_t top, uint32_t bottom) {
  for (int j = 0; j < h; ++j) {
    const float t = h <= 1 ? 0.0f : static_cast<float>(j) / static_cast<float>(h - 1);
    const auto ch = [t](uint32_t c0, uint32_t c1, int shift) {
      const float a = float((c0 >> shift) & 0xFF), b = float((c1 >> shift) & 0xFF);
      return static_cast<uint32_t>(a + (b - a) * t + 0.5f) << shift;
    };
    const uint32_t row = ch(top, bottom, 24) | ch(top, bottom, 16) | ch(top, bottom, 8) | ch(top, bottom, 0);
    FillRect(x, y + j, w, 1, row);
  }
}

void Framebuffer::DrawText5x7(int x, int y, const std::string& text, int scale, uint32_t argb) {
  if (scale < 1) scale = 1;
  int pen_x = x;
  for (char c : text) {
    const uint8_t* rows = GlyphRows(c);
    if (!rows) { pen_x += 6 * scale; continue; }   // unknown glyph: advance
    for (int row = 0; row < 7; ++row) {
      for (int col = 0; col < 5; ++col) {
        if (rows[row] & (0x10 >> col)) {
          FillRect(pen_x + col * scale, y + row * scale, scale, scale, argb);
        }
      }
    }
    pen_x += 6 * scale;
  }
}

bool Framebuffer::SavePpm(const std::string& path) const {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  std::fprintf(f, "P6\n%u %u\n255\n", width_, height_);
  for (uint32_t p : pixels_) {
    const unsigned char rgb[3] = {
        static_cast<unsigned char>((p >> 16) & 0xFF),
        static_cast<unsigned char>((p >> 8) & 0xFF),
        static_cast<unsigned char>(p & 0xFF)};
    std::fwrite(rgb, 1, 3, f);
  }
  // Buffered writes may fail only on flush/close (e.g. a full filesystem).
  // Do not let callers publish a PASS report for a truncated frame.
  const bool written = std::ferror(f) == 0;
  const int closed = std::fclose(f);
  return written && closed == 0;
}

uint64_t Framebuffer::NonBackgroundPixels(uint32_t background) const {
  uint64_t n = 0;
  for (uint32_t p : pixels_) if (p != background) ++n;
  return n;
}

}  // namespace ultra::gfx
