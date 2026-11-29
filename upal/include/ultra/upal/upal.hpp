// Ultra Platform Abstraction Layer (UPAL) — نافذة أصلية حقيقية عبر libX11 (Linux/X11)
// أو عبر Wayland (xdg-shell + wl_shm، Linux/Wayland) — backendان حقيقيان يبنيان ويعملان معًا.
// لا WebView ولا اعتماد على حُزم JavaScript/Node. كل ما هو معلن هنا يُبنى ويُربط ويُختبر.
// Windows/macOS/Android/iOS ليست مُنفَّذة — انظر docs/blockers.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ultra::upal {

struct WindowConfig {
  std::string title = "Ultra";
  uint32_t width = 800;
  uint32_t height = 600;
  uint32_t min_width = 160;
  uint32_t min_height = 120;
  bool resizable = true;
};

enum class EventType {
  kNone = 0,
  kClose,          // المستخدم طلب إغلاق النافذة (WM_DELETE_WINDOW أو تدمير)
  kResize,         // تغيَّر حجم النافذة — width/height = الحجم الجديد
  kExpose,         // جزء من النافذة يحتاج إعادة رسم
  kKeyPress,
  kKeyRelease,
  kMousePress,
  kMouseRelease,
  kMouseMove,
};

struct KeyEvent {
  uint32_t keysym = 0;    // X11 KeySym كما هي (0 إن غير معروفة)
  uint32_t keycode = 0;   // X11 keycode الفيزيائي
  bool ctrl = false, shift = false, alt = false, meta = false;
  char utf8[8] = {};      // النص المطبوع إن وُجد (NUL-منتهٍ)، وإلا فارغ
};

struct MouseEvent {
  int32_t x = 0, y = 0;
  uint32_t button = 0;    // 1=يسار 2=وسط 3=يمين
};

struct Event {
  EventType type = EventType::kNone;
  uint32_t width = 0, height = 0;  // kResize فقط
  KeyEvent key;                    // kKeyPress / kKeyRelease
  MouseEvent mouse;                // kMouse*
};

// نافذة أصلية واحدة. ليست thread-safe: كل النداءات على نفس الخيط المالك.
class Window {
 public:
  virtual ~Window() = default;

  virtual bool Show() = 0;
  virtual void Hide() = 0;
  virtual bool IsShown() const = 0;
  virtual bool SetTitle(const std::string& title) = 0;
  virtual bool GetSize(uint32_t* width, uint32_t* height) const = 0;
  virtual uint64_t NativeHandle() const = 0;  // XID للنافذة (للتشخيص والاختبارات)
  // المقبض المُعتِم للاتصال الأصلي (Display* في X11) — للتكامل مع Vulkan surface (VK_KHR_xcb_surface
  // عبر XGetXCBConnection). الملكية تبقى للنافذة؛ لا تُغلقه أبدًا من الخارج.
  virtual void* NativeDisplay() const = 0;

  // نسخ بكسلات RGB24 (3 بايت لكل بكسل، صفوف مضغوطة) إلى النافذة — blit حقيقي عبر XPutImage.
  // stride_bytes = bytes per row (>= width*3). يجب أن يطابق حجم النافذة أو يكون أصغر منه.
  virtual bool PresentRGB24(const uint8_t* pixels, size_t stride_bytes, uint32_t width,
                            uint32_t height) = 0;

  // قراءة ما هو معروض فعليًا في النافذة عبر XGetImage (للتحقق والتقطعات).
  // الناتج بصيغة RGB24 مضغوطة بنفس الأبعاد المطلوبة من النظام (الحجم الحالي للنافذة).
  virtual bool ReadbackRGB24(std::vector<uint8_t>* out_rgb24) const = 0;

  // تفريغ كل الأحداث المعلّقة دون حظر. false = خطأ فادح (اتصال X ضاع).
  virtual bool PumpEvents(std::vector<Event>* out_events) = 0;
  // انتظار حادثة واحدة حتى timeout_ms (0 = بلا حظر، ~1-4ms؛ UINT32_MAX = بلا مهلة).
  // مبنية على poll() على مقبس اتصال X — لا حلقة spin.
  virtual bool WaitEvent(uint32_t timeout_ms, Event* out_event) = 0;

  // هل توجد جلسة X قابلة للاتصال الآن (DISPLAY مضبوط والاتصال ينجح)؟
  static bool X11Available();
  // FACTORY — nullptr + سجل خطأ صريح عند الفشل (لا استثناءات، لا stubs).
  static std::unique_ptr<Window> CreateX11(const WindowConfig& config);

  // Wayland (xdg-shell): هل يوجد مقبس Wayland قابل للاتصال؟ (WAYLAND_DISPLAY أو wayland-0)
  static bool WaylandAvailable();
  // FACTORY — nullptr + سجل خطأ صريح عند الفشل.
  static std::unique_ptr<Window> CreateWayland(const WindowConfig& config);
};

// المنشئ العام. kAuto: إن وُجد WAYLAND_DISPLAY صراحةً يُختار Wayland، وإلا X11
// (يبقى توافق CI/Xvfb؛ التبديل صريح عبر kWayland/kX11). التوثيق الكامل في docs/upal.md.
enum class WindowBackend { kAuto = 0, kX11 = 1, kWayland = 2 };
std::unique_ptr<Window> CreateWindow(const WindowConfig& config,
                                     WindowBackend backend = WindowBackend::kAuto);

}  // namespace ultra::upal
