// Ultra Framework — واجهة النافذة المُعتِمة (تلغي حلقة الاعتمادية core ↔ upal).
// النواة تعرف فقط هذه الواجهة؛ أي backend نافذة (X11 اليوم) ينفذها في طبقته.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ultra {

enum class AppEventType { kClose = 0, kResize, kExpose, kKeyPress, kKeyRelease, kMousePress, kMouseRelease, kMouseMove };

struct AppEvent {
  AppEventType type = AppEventType::kClose;
  uint32_t width = 0, height = 0;   // kResize
  int32_t x = 0, y = 0;             // mouse
  uint32_t keysym = 0;              // key
  uint32_t button = 0;              // mouse press/release
};

// نافذة كما تراها النواة — لا أنواع X11 هنا.
class IAppWindow {
 public:
  virtual ~IAppWindow() = default;
  virtual bool Show() = 0;
  virtual void Hide() = 0;
  virtual bool SetTitle(const std::string& title) = 0;
  virtual bool GetSize(uint32_t* width, uint32_t* height) const = 0;
  virtual uint64_t NativeHandle() const = 0;
  // نسخ بكسلات RGB24 مضغوطة إلى النافذة (نفس دلالة UPAL PresentRGB24)
  virtual bool PresentRGB24(const uint8_t* pixels, size_t stride_bytes, uint32_t width,
                            uint32_t height) = 0;
  // تفريغ الأحداث المعلّقة (non-blocking). false = خطأ فادح.
  virtual bool PumpEvents(std::vector<AppEvent>* out_events) = 0;
};

}  // namespace ultra
