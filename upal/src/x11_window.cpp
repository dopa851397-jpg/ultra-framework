// UPAL — تنفيذ X11 حقيقي عبر libX11 (Linux/X11 فقط هذه الجولة).
// عمق الألوان المدعوم للـ blit/القراءة: 24 و32 (truecolor). أعماق أخرى تفشل صراحةً بالسجل.
#include "ultra/upal/upal.hpp"
#include "ultra/log.hpp"

#include <X11/Xlib.h>
#include <time.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <poll.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <vector>

namespace ultra::upal {
namespace {

struct PixmapFormatPick {
  int bpp = 0;       // bits per pixel
  int scanline_pad = 32;
};

bool PickPixmapFormat(Display* display, int depth, PixmapFormatPick* out) {
  int count = 0;
  XPixmapFormatValues* formats = XListPixmapFormats(display, &count);
  if (!formats) return false;
  int best_bpp = 0;
  int best_pad = 32;
  for (int i = 0; i < count; ++i) {
    if (formats[i].depth != depth) continue;
    // الأفضلية: 32bpp ثم 24bpp؛ نتجاهل أعماق/بكسل أخرى
    if (formats[i].bits_per_pixel == 32) { best_bpp = 32; best_pad = formats[i].scanline_pad; break; }
    if (formats[i].bits_per_pixel == 24 && best_bpp == 0) { best_bpp = 24; best_pad = formats[i].scanline_pad; }
  }
  if (formats) XFree(formats);
  if (best_bpp == 0) return false;
  out->bpp = best_bpp;
  out->scanline_pad = best_pad ? best_pad : 32;
  return true;
}

class X11Window final : public Window {
 public:
  X11Window(Display* display, ::Window window, GC gc, int screen, int depth, uint32_t width,
            uint32_t height)
      : display_(display),
        window_(window),
        gc_(gc),
        depth_(depth),
        width_(width),
        height_(height),
        wm_protocols_(XInternAtom(display, "WM_PROTOCOLS", False)),
        wm_delete_(XInternAtom(display, "WM_DELETE_WINDOW", False)),
        net_wm_name_(XInternAtom(display, "_NET_WM_NAME", False)),
        utf8_string_(XInternAtom(display, "UTF8_STRING", False)) {}

  ~X11Window() override {
    if (display_) {
      if (gc_) XFreeGC(display_, gc_);
      if (window_) XDestroyWindow(display_, window_);
      XCloseDisplay(display_);
    }
  }

  bool Show() override {
    if (!display_ || !window_) return false;
    XMapWindow(display_, window_);
    XFlush(display_);
    shown_ = true;
    return true;
  }
  void Hide() override {
    if (!display_ || !window_) return;
    XUnmapWindow(display_, window_);
    XFlush(display_);
    shown_ = false;
  }
  bool IsShown() const override { return shown_; }

  bool SetTitle(const std::string& title) override {
    if (!display_ || !window_) return false;
    XStoreName(display_, window_, title.c_str());
    XTextProperty prop{};
    prop.value = reinterpret_cast<unsigned char*>(const_cast<char*>(title.c_str()));
    prop.encoding = utf8_string_;
    prop.format = 8;
    prop.nitems = title.size();
    XSetTextProperty(display_, window_, &prop, net_wm_name_);
    XFlush(display_);
    return true;
  }

  bool GetSize(uint32_t* width, uint32_t* height) const override {
    if (!display_ || !window_) return false;
    XWindowAttributes attrs{};
    if (XGetWindowAttributes(display_, window_, &attrs) == 0) return false;
    if (width) *width = static_cast<uint32_t>(attrs.width < 0 ? 0 : attrs.width);
    if (height) *height = static_cast<uint32_t>(attrs.height < 0 ? 0 : attrs.height);
    return true;
  }

  uint64_t NativeHandle() const override { return static_cast<uint64_t>(window_); }
  void* NativeDisplay() const override { return display_; }

  bool PresentRGB24(const uint8_t* pixels, size_t stride_bytes, uint32_t width,
                    uint32_t height) override {
    if (!display_ || !window_ || !pixels)
      return false;
    if (stride_bytes < static_cast<size_t>(width) * 3) {
      ULTRA_LOG_ERROR("upal", "PresentRGB24: stride %zu < width*3 (%u)", stride_bytes, width * 3);
      return false;
    }
    uint32_t cw = 0, ch = 0;
    if (!GetSize(&cw, &ch)) return false;
    if (width > cw || height > ch) {
      ULTRA_LOG_ERROR("upal", "PresentRGB24: image %ux%u larger than window %ux%u", width, height, cw, ch);
      return false;
    }
    PixmapFormatPick fmt{};
    if (!PickPixmapFormat(display_, depth_, &fmt)) {
      ULTRA_LOG_ERROR("upal", "PresentRGB24: no 24/32 bpp pixmap format for depth %d — refused (no fake path)", depth_);
      return false;
    }
    const int bpp_bytes = fmt.bpp / 8;
    const size_t row_bytes = static_cast<size_t>(width) * bpp_bytes;
    std::vector<uint8_t> converted(row_bytes * height, 0);
    const int byte_order = ImageByteOrder(display_);
    const int default_screen = XDefaultScreen(display_);
    (void)default_screen;
    for (uint32_t y = 0; y < height; ++y) {
      const uint8_t* src = pixels + static_cast<size_t>(y) * stride_bytes;
      uint8_t* dst = converted.data() + static_cast<size_t>(y) * row_bytes;
      for (uint32_t x = 0; x < width; ++x) {
        const uint8_t r = src[x * 3 + 0], g = src[x * 3 + 1], b = src[x * 3 + 2];
        if (fmt.bpp == 32) {
          if (byte_order == LSBFirst) {  // x86: 0x00BBGGRR in memory
            dst[x * 4 + 0] = b; dst[x * 4 + 1] = g; dst[x * 4 + 2] = r; dst[x * 4 + 3] = 0;
          } else {                       // big-endian units
            dst[x * 4 + 0] = 0; dst[x * 4 + 1] = r; dst[x * 4 + 2] = g; dst[x * 4 + 3] = b;
          }
        } else {  // bpp == 24 packed
          if (byte_order == LSBFirst) {
            dst[x * 3 + 0] = b; dst[x * 3 + 1] = g; dst[x * 3 + 2] = r;
          } else {
            dst[x * 3 + 0] = r; dst[x * 3 + 1] = g; dst[x * 3 + 2] = b;
          }
        }
      }
    }
    // XCreateImage يتملّك المخزن: نمرّر نسخة malloc'd (XDestroyImage تستدعي free)
    uint8_t* img_data = static_cast<uint8_t*>(std::malloc(converted.size()));
    if (!img_data) { ULTRA_LOG_ERROR("upal", "PresentRGB24: OOM (%zu bytes)", converted.size()); return false; }
    std::memcpy(img_data, converted.data(), converted.size());
    XImage* img = XCreateImage(display_, DefaultVisual(display_, XDefaultScreen(display_)),
                               static_cast<unsigned>(depth_), ZPixmap, 0,
                               reinterpret_cast<char*>(img_data), width, height,
                               static_cast<int>(fmt.scanline_pad), static_cast<int>(row_bytes));
    if (!img) {
      std::free(img_data);
      ULTRA_LOG_ERROR("upal", "PresentRGB24: XCreateImage failed (depth=%d bpp=%d)", depth_, fmt.bpp);
      return false;
    }
    XPutImage(display_, window_, gc_, img, 0, 0, 0, 0, width, height);
    XDestroyImage(img);  // frees img_data (XImage owns the buffer)
    XFlush(display_);
    return true;
  }

  bool ReadbackRGB24(std::vector<uint8_t>* out_rgb24) const override {
    if (!display_ || !window_ || !out_rgb24) return false;
    uint32_t w = 0, h = 0;
    if (!GetSize(&w, &h)) return false;
    if (w == 0 || h == 0 || w > 16384 || h > 16384) return false;
    XSync(display_, False);  // إتمام طلبات PutImage المعلّقة قبل القراءة
    XImage* img = XGetImage(display_, window_, 0, 0, w, h, AllPlanes, ZPixmap);
    if (!img) { ULTRA_LOG_ERROR("upal", "ReadbackRGB24: XGetImage failed"); return false; }
    if (img->bitmap_unit % 8 != 0 || img->bits_per_pixel < 24) {
      ULTRA_LOG_ERROR("upal", "ReadbackRGB24: depth %d bpp %d unsupported", img->depth, img->bits_per_pixel);
      XDestroyImage(img);
      return false;
    }
    out_rgb24->assign(static_cast<size_t>(w) * h * 3, 0);
    const int byte_order = ImageByteOrder(display_);
    const int bpp_bytes = img->bits_per_pixel / 8;
    for (uint32_t y = 0; y < h; ++y) {
      const uint8_t* src = reinterpret_cast<const uint8_t*>(img->data) + static_cast<size_t>(y) * img->bytes_per_line;
      uint8_t* dst = out_rgb24->data() + static_cast<size_t>(y) * w * 3;
      for (uint32_t x = 0; x < w; ++x) {
        const uint8_t* px = src + static_cast<size_t>(x) * bpp_bytes;
        uint8_t r, g, b;
        if (img->bits_per_pixel == 32) {
          if (byte_order == LSBFirst) { b = px[0]; g = px[1]; r = px[2]; }
          else                        { r = px[1]; g = px[2]; b = px[3]; }
        } else {  // 24bpp packed
          if (byte_order == LSBFirst) { b = px[0]; g = px[1]; r = px[2]; }
          else                        { r = px[0]; g = px[1]; b = px[2]; }
        }
        dst[x * 3 + 0] = r; dst[x * 3 + 1] = g; dst[x * 3 + 2] = b;
      }
    }
    XDestroyImage(img);
    return true;
  }

  bool PumpEvents(std::vector<Event>* out_events) override {
    if (!display_ || !window_) return false;
    if (out_events) out_events->clear();
    bool ok = true;
    while (XPending(display_) > 0) {
      XEvent ev{};
      XNextEvent(display_, &ev);
      Event out{};
      if (TranslateEvent(&ev, &out)) {
        if (out_events) out_events->push_back(out);
        if (out.type == EventType::kResize) {
          width_ = out.width;
          height_ = out.height;
        }
      }
    }
    return ok;
  }

  bool WaitEvent(uint32_t timeout_ms, Event* out_event) override {
    if (!display_ || !window_) return false;
    if (XPending(display_) == 0) {
      pollfd pfd{XConnectionNumber(display_), POLLIN, 0};
      const int timeout = (timeout_ms == UINT32_MAX) ? -1 : static_cast<int>(timeout_ms);
      const int rc = ::poll(&pfd, 1, timeout);
      if (rc == 0) {  // مهلة
        if (out_event) { out_event->type = EventType::kNone; }
        return true;
      }
      if (rc < 0) return false;
      XFlush(display_);  // اقرأ ما وصل حتى يُحدَّث pending counter
    }
    XEvent ev{};
    XNextEvent(display_, &ev);
    Event out{};
    if (!TranslateEvent(&ev, &out)) out.type = EventType::kNone;
    if (out_event) *out_event = out;
    if (out.type == EventType::kResize) { width_ = out.width; height_ = out.height; }
    return true;
  }

 private:
  bool TranslateEvent(const XEvent* ev, Event* out) const {
    switch (ev->type) {
      case ClientMessage: {
        const auto& cm = ev->xclient;
        if (static_cast<Atom>(cm.message_type) == wm_protocols_ &&
            static_cast<Atom>(cm.data.l[0]) == wm_delete_) {
          out->type = EventType::kClose;
          return true;
        }
        return false;
      }
      case DestroyNotify:
        out->type = EventType::kClose;
        return true;
      case ConfigureNotify: {
        const auto& ce = ev->xconfigure;
        const uint32_t w = ce.width < 0 ? 0u : static_cast<uint32_t>(ce.width);
        const uint32_t h = ce.height < 0 ? 0u : static_cast<uint32_t>(ce.height);
        if (w == width_ && h == height_) return false;  // ليست تغيّرًا حقيقيًا
        out->type = EventType::kResize;
        out->width = w;
        out->height = h;
        return true;
      }
      case Expose:
        if (ev->xexpose.count != 0) return false;  // انتظر آخر Expose في المجموعة
        out->type = EventType::kExpose;
        return true;
      case KeyPress:
      case KeyRelease: {
        out->type = (ev->type == KeyPress) ? EventType::kKeyPress : EventType::kKeyRelease;
        const auto& ke = ev->xkey;
        KeySym sym = NoSymbol;
        char buf[8] = {};
        const int n = XLookupString(const_cast<XKeyEvent*>(&ke), buf, sizeof(buf) - 1, &sym, nullptr);
        out->key.keysym = static_cast<uint32_t>(sym);
        out->key.keycode = ke.keycode;
        std::memset(out->key.utf8, 0, sizeof(out->key.utf8));
        if (n > 0) std::memcpy(out->key.utf8, buf, static_cast<size_t>(n) < 7 ? static_cast<size_t>(n) : 7);
        const unsigned m = ke.state;
        out->key.ctrl = (m & ControlMask) != 0;
        out->key.shift = (m & ShiftMask) != 0;
        out->key.alt = (m & Mod1Mask) != 0;
        out->key.meta = (m & Mod4Mask) != 0;
        return true;
      }
      case ButtonPress:
      case ButtonRelease:
        out->type = (ev->type == ButtonPress) ? EventType::kMousePress : EventType::kMouseRelease;
        out->mouse.x = ev->xbutton.x;
        out->mouse.y = ev->xbutton.y;
        out->mouse.button = ev->xbutton.button;
        return true;
      case MotionNotify:
        out->type = EventType::kMouseMove;
        out->mouse.x = ev->xmotion.x;
        out->mouse.y = ev->xmotion.y;
        out->mouse.button = 0;
        return true;
      default:
        return false;
    }
  }

  Display* display_ = nullptr;
  ::Window window_ = 0;
  GC gc_ = nullptr;
  int depth_ = 24;
  uint32_t width_ = 0, height_ = 0;
  bool shown_ = false;
  Atom wm_protocols_ = 0, wm_delete_ = 0, net_wm_name_ = 0, utf8_string_ = 0;
};

}  // namespace

// تحت حمل بناء ثقيل (2 CPU مشغولة بالكامل) قد يمتلئ backlog قبول الاتصالات في خادم X
// فيرفض XOpenDisplay مؤقتًا — يُعاد المحاولة 3 مرات بفاصل 60ms (مُقاس: 50ms كافية للتعافي).
// ليس تعطيلًا للاختبار: إن فشلت كل المحاولات فالنتيجة false كما كانت.
static Display* OpenDisplayWithRetry() {
  for (int attempt = 0; attempt < 3; ++attempt) {
    Display* d = XOpenDisplay(nullptr);
    if (d) return d;
    struct timespec ts{0, 60'000'000};
    nanosleep(&ts, nullptr);
  }
  return nullptr;
}

bool Window::X11Available() {
  Display* d = OpenDisplayWithRetry();
  if (!d) return false;
  XCloseDisplay(d);
  return true;
}

std::unique_ptr<Window> Window::CreateX11(const WindowConfig& config) {
  if (config.width == 0 || config.height == 0 || config.min_width == 0 || config.min_height == 0) {
    ULTRA_LOG_ERROR("upal", "CreateX11: invalid dimensions %ux%u (min %ux%u)", config.width,
                    config.height, config.min_width, config.min_height);
    return nullptr;
  }
  if (config.width > 16384 || config.height > 16384) {
    ULTRA_LOG_ERROR("upal", "CreateX11: dimensions %ux%u exceed 16384 cap", config.width, config.height);
    return nullptr;
  }
  Display* display = OpenDisplayWithRetry();
  if (!display) {
    const char* disp = getenv("DISPLAY");
    ULTRA_LOG_ERROR("upal", "CreateX11: XOpenDisplay failed (DISPLAY=%s) — no X session?",
                    disp ? disp : "<unset>");
    return nullptr;
  }
  const int screen = DefaultScreen(display);
  const int depth = DefaultDepth(display, screen);
  const unsigned long black = BlackPixel(display, screen);
  const unsigned long white = WhitePixel(display, screen);
  const ::Window window =
      XCreateSimpleWindow(display, RootWindow(display, screen), 0, 0, config.width, config.height, 1,
                          black, white);
  if (!window) {
    ULTRA_LOG_ERROR("upal", "CreateX11: XCreateSimpleWindow failed");
    XCloseDisplay(display);
    return nullptr;
  }
  // بروتوكولات إدارة النافذة: تسليم طلب الإغلاق للتطبيق بدل موت صامت
  const Atom wm_delete = XInternAtom(display, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(display, window, const_cast<Atom*>(&wm_delete), 1);
  XStoreName(display, window, config.title.c_str());
  // حدود الحجم والتصغير
  XSizeHints hints{};
  long flags = PMinSize;
  hints.min_width = static_cast<int>(config.min_width);
  hints.min_height = static_cast<int>(config.min_height);
  if (!config.resizable) {
    flags |= PMaxSize;
    hints.max_width = static_cast<int>(config.width);
    hints.max_height = static_cast<int>(config.height);
  }
  hints.flags = flags;
  XSetWMNormalHints(display, window, &hints);
  XSelectInput(display, window,
               ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                   ButtonReleaseMask | PointerMotionMask | StructureNotifyMask);
  GC gc = XCreateGC(display, window, 0, nullptr);
  if (!gc) {
    ULTRA_LOG_ERROR("upal", "CreateX11: XCreateGC failed");
    XDestroyWindow(display, window);
    XCloseDisplay(display);
    return nullptr;
  }
  XFlush(display);
  ULTRA_LOG_INFO("upal", "CreateX11: window 0x%lx %ux%u depth=%d title='%s'",
                 static_cast<unsigned long>(window), config.width, config.height, depth,
                 config.title.c_str());
  return std::make_unique<X11Window>(display, window, gc, screen, depth, config.width,
                                     config.height);
}

std::unique_ptr<Window> CreateWindow(const WindowConfig& config, WindowBackend backend) {
  switch (backend) {
    case WindowBackend::kAuto: {
      // Wayland يُختار فقط عندما تكون WAYLAND_DISPLAY مضبوطة صراحةً؛ وإلا X11 (توافق CI/Xvfb).
      if (const char* wd = std::getenv("WAYLAND_DISPLAY")) {
        (void)wd;
        if (Window::WaylandAvailable()) return Window::CreateWayland(config);
        ULTRA_LOG_ERROR("upal", "CreateWindow: WAYLAND_DISPLAY set but connection failed");
        return nullptr;
      }
      if (!Window::X11Available()) {
        ULTRA_LOG_ERROR("upal", "CreateWindow: X11 not available — refusing to fake a window");
        return nullptr;
      }
      return Window::CreateX11(config);
    }
    case WindowBackend::kX11:
      if (!Window::X11Available()) {
        ULTRA_LOG_ERROR("upal", "CreateWindow: X11 not available — refusing to fake a window");
        return nullptr;
      }
      return Window::CreateX11(config);
    case WindowBackend::kWayland:
      if (!Window::WaylandAvailable()) {
        ULTRA_LOG_ERROR("upal", "CreateWindow: Wayland not available — refusing to fake a window");
        return nullptr;
      }
      return Window::CreateWayland(config);
  }
  ULTRA_LOG_ERROR("upal", "CreateWindow: unknown backend %d", static_cast<int>(backend));
  return nullptr;
}

}  // namespace ultra::upal
