#include "ultra/gfx/framebuffer.hpp"
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <stdexcept>
using namespace ultra::gfx;
static int g_fail = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, msg); ++g_fail; } } while (0)

int main() {
  {
    auto ledger=std::make_shared<ultra::MemoryLedger>();ledger->SetBudget(64);
    {Framebuffer fb(4,4,ledger);CHECK(ledger->Snapshot().allocated_bytes==64,"surface charged to app ledger");
     bool rejected=false;try{Framebuffer over(1,1,ledger);}catch(const std::bad_alloc&){rejected=true;}CHECK(rejected,"surface budget enforced");}
    CHECK(ledger->LiveAllocations()==0,"surface lease releases ledger bytes");
    bool rejected=false;try{Framebuffer overflow(UINT32_MAX,UINT32_MAX,ledger);}catch(const std::length_error&){rejected=true;}CHECK(rejected,"surface multiplication bounded before allocation");
    auto second=std::make_shared<ultra::MemoryLedger>();
    std::vector<int,ultra::TrackingAllocator<int>> a({1,2},ultra::TrackingAllocator<int>(ledger));
    std::vector<int,ultra::TrackingAllocator<int>> b({3},ultra::TrackingAllocator<int>(second));
    b=std::move(a);CHECK(second->LiveAllocations()==0&&b[1]==2,"stateful allocator move preserves owning ledger");
  }
  {  // Clear fills everything
    Framebuffer fb(64, 48);
    fb.Clear(ARGB(255, 10, 20, 30));
    bool all = true;
    for (int y = 0; y < 48 && all; ++y) for (int x = 0; x < 64; ++x) if (fb.Pixel(x, y) != ARGB(255, 10, 20, 30)) { all = false; break; }
    CHECK(all, "Clear fills entire framebuffer");
  }
  {  // FillRect exact coverage + clipping
    Framebuffer fb(32, 32);
    fb.Clear(ARGB(255, 0, 0, 0));
    fb.FillRect(-4, -4, 8, 8, ARGB(255, 255, 255, 255));   // clipped to 0..3
    CHECK(fb.Pixel(0, 0) == ARGB(255, 255, 255, 255), "clipped FillRect draws in bounds");
    CHECK(fb.Pixel(4, 4) == ARGB(255, 0, 0, 0), "clipped FillRect stops at bounds");
    fb.FillRect(100, 100, 10, 10, ARGB(255, 255, 0, 0));   // fully out of bounds: must not crash
    CHECK(true, "out-of-bounds FillRect is safe");
  }
  {  // FillCircle center/edge/outside
    Framebuffer fb(40, 40);
    fb.Clear(ARGB(255, 0, 0, 0));
    fb.FillCircle(20, 20, 10, ARGB(255, 0, 200, 0));
    CHECK(fb.Pixel(20, 20) == ARGB(255, 0, 200, 0), "circle center painted");
    CHECK(fb.Pixel(0, 0) == ARGB(255, 0, 0, 0), "circle corner untouched");
    CHECK(fb.Pixel(20 + 10, 20) != ARGB(255, 0, 0, 0), "circle edge reached");
  }
  {  // Gradient: top row == lerp(t=0)
    Framebuffer fb(4, 11);
    fb.Clear(ARGB(255, 0, 0, 0));
    fb.LinearGradientV(0, 0, 4, 11, ARGB(255, 0, 0, 0), ARGB(255, 255, 255, 255));
    const uint32_t top = fb.Pixel(2, 0), bot = fb.Pixel(2, 10);
    CHECK(top == ARGB(255, 0, 0, 0), "gradient top is exactly top color");
    CHECK(bot == ARGB(255, 255, 255, 255), "gradient bottom is exactly bottom color");
    CHECK(((top >> 16) & 0xFF) <= ((bot >> 16) & 0xFF), "gradient is monotonic");
  }
  {  // Alpha blending: 50% white over black ~128
    Framebuffer fb(4, 1);
    fb.Clear(ARGB(255, 0, 0, 0));
    fb.BlendPixel(0, 0, ARGB(128, 255, 255, 255));
    const uint8_t r = (fb.Pixel(0, 0) >> 16) & 0xFF;
    CHECK(r >= 120 && r <= 135, "50% alpha blend lands mid-range");
  }
  {  // Text draws pixels
    Framebuffer fb(200, 30);
    fb.Clear(ARGB(255, 0, 0, 0));
    fb.DrawText5x7(1, 1, "ULTRA 0.1", 2, ARGB(255, 255, 255, 255));
    CHECK(fb.NonBackgroundPixels(ARGB(255, 0, 0, 0)) > 20, "text renders visible pixels");
  }
  {  // SavePpm writes a valid P6 file
    Framebuffer fb(8, 8);
    fb.Clear(ARGB(255, 30, 30, 60));
    const char* path = "/tmp/gfx-test.ppm";
    CHECK(fb.SavePpm(path), "SavePpm returns true");
    struct stat st{};
    CHECK(stat(path, &st) == 0 && st.st_size > 20, "PPM file exists and has content");
    FILE* f = std::fopen(path, "rb");
    char magic[2] = {0};
    if (f) { if (std::fread(magic, 1, 2, f) != 2) std::fprintf(stderr, "short magic\n"); std::fclose(f); }
    CHECK(std::memcmp(magic, "P6", 2) == 0, "PPM magic is P6");
#if defined(__linux__)
    CHECK(!fb.SavePpm("/dev/full"), "SavePpm propagates buffered write/close failures");
#endif
  }
  if (g_fail == 0) { std::fprintf(stderr, "ALL GFX TESTS PASSED\n"); return 0; }
  std::fprintf(stderr, "%d GFX TEST(S) FAILED\n", g_fail);
  return 1;
}
