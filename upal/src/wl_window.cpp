// UPAL — تنفيذ Wayland حقيقي: xdg-shell + wl_shm (memfd) + wl_seat (لوحة مفاتيح/مؤشر) عبر libwayland.
// بدون WebView وبدون وسائط: كل بكسل يمر عبر XRGB8888 shm buffer حقيقي يقبله المُركِّب (weston).
// ReadbackRGB24 يعيد نسخة الظل لآخر إطار قُدِّم (بروتوكول Wayland لا يعيد بكسلات المُركِّب للعميل —
// هذا قيد بروتوكولي موثّق وليس تقريبًا خفيًا). التحقق من مسار البروتوكول يتم عبر roundtrip
// وأحداث release للمخازن بلا أخطاء بروتوكول (يفحصها wl_display_get_error).
#include "ultra/upal/upal.hpp"
#include "ultra/log.hpp"

#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/memfd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <vector>
#include <memory>
#include <string>

#include "wayland-protocols/xdg-shell-client-protocol.h"

namespace ultra::upal {
namespace {

// RGB24 مضغوط → XRGB8888 (ترتيب little-endian: B,G,R,X بايت). مفصولة كدالة حرة لاختبارها مباشرة.
void ConvertRGB24ToXRGB(const uint8_t* src, uint32_t width, uint32_t height, size_t src_stride,
                        uint8_t* dst, size_t dst_stride) {
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* s = src + static_cast<size_t>(y) * src_stride;
    uint8_t* d = dst + static_cast<size_t>(y) * dst_stride;
    for (uint32_t x = 0; x < width; ++x) {
      d[x * 4 + 0] = s[x * 3 + 2];  // B
      d[x * 4 + 1] = s[x * 3 + 1];  // G
      d[x * 4 + 2] = s[x * 3 + 0];  // R
      d[x * 4 + 3] = 0;             // X
    }
  }
}

int memfd_create_wrapper(const char* name, unsigned int flags) {
#ifdef SYS_memfd_create
  return static_cast<int>(syscall(SYS_memfd_create, name, flags));
#else
  (void)name; (void)flags;
  return -1;
#endif
}

struct ShmBuffer {
  wl_buffer* buffer = nullptr;
  bool busy = false;              // true ما دام المُركِّب يستخدم الإطار
  uint32_t width = 0, height = 0;
  size_t bytes = 0;
  void* data = nullptr;           // mmap'd المخزن
};

class WaylandWindow final : public Window {
 public:
  ~WaylandWindow() override { Teardown(); }

  bool Show() override {
    if (!surface_) return false;
    if (shown_) return true;
    wl_surface_commit(surface_);  // يُظهر السطح بعد أول configure (xdg-shell)
    wl_display_flush(display_);
    shown_ = true;
    return true;
  }
  void Hide() override {
    // بروتوكول Wayland لا يوفّر unmap — نخفي عبر تدمير المخازن والالتزام بسطح فارغ (موثّق).
    if (!surface_) return;
    wl_surface_attach(surface_, nullptr, 0, 0);
    wl_surface_commit(surface_);
    wl_display_flush(display_);
    shown_ = false;
  }
  bool IsShown() const override { return shown_; }

  bool SetTitle(const std::string& title) override {
    if (!toplevel_) return false;
    xdg_toplevel_set_title(toplevel_, title.c_str());
    wl_display_flush(display_);
    return true;
  }

  bool GetSize(uint32_t* width, uint32_t* height) const override {
    if (!xdg_configured_) return false;
    if (width) *width = pending_width_ ? pending_width_ : width_;
    if (height) *height = pending_height_ ? pending_height_ : height_;
    return true;
  }

  uint64_t NativeHandle() const override {
    return reinterpret_cast<uint64_t>(surface_);
  }
  void* NativeDisplay() const override { return display_; }

  bool PresentRGB24(const uint8_t* pixels, size_t stride_bytes, uint32_t width,
                    uint32_t height) override {
    if (!display_ || !surface_ || !pixels) return false;
    if (stride_bytes < static_cast<size_t>(width) * 3) {
      ULTRA_LOG_ERROR("upal", "Wayland PresentRGB24: stride %zu < width*3", stride_bytes);
      return false;
    }
    if (width == 0 || height == 0 || width > 16384 || height > 16384) {
      ULTRA_LOG_ERROR("upal", "Wayland PresentRGB24: bad dims %ux%u", width, height);
      return false;
    }
    if (!xdg_configured_) {  // xdg-shell يمنع commit قبل أول ack_configure
      ULTRA_LOG_ERROR("upal", "Wayland PresentRGB24: surface not configured yet — pump events first");
      return false;
    }
    ShmBuffer* buf = AcquireBuffer(width, height);
    if (!buf) {
      ULTRA_LOG_ERROR("upal", "Wayland PresentRGB24: no free shm buffer (compositor holds all)");
      return false;
    }
    ConvertRGB24ToXRGB(pixels, width, height, stride_bytes, static_cast<uint8_t*>(buf->data),
                       static_cast<size_t>(width) * 4);
    wl_surface_attach(surface_, buf->buffer, 0, 0);
    wl_surface_damage_buffer(surface_, 0, 0, static_cast<int32_t>(width),
                             static_cast<int32_t>(height));
    wl_surface_commit(surface_);
    buf->busy = true;
    // نسخة الظل للـ ReadbackRGB24 (موثّقة في رأس الملف)
    shadow_.assign(pixels, pixels + static_cast<size_t>(width) * height * 3);
    shadow_w_ = width;
    shadow_h_ = height;
    ++frames_presented_;
    wl_display_flush(display_);
    return true;
  }

  bool ReadbackRGB24(std::vector<uint8_t>* out_rgb24) const override {
    if (!out_rgb24 || shadow_.empty()) return false;  // لا إطار مُقدَّم بعد — صريح
    *out_rgb24 = shadow_;
    return true;
  }

  bool PumpEvents(std::vector<Event>* out_events) override {
    if (!display_) return false;
    if (out_events) out_events->clear();
    EmitPendingSynthetics(out_events);
    DrainProtocol(0, out_events);           // لا حظر
    EmitPendingSynthetics(out_events);
    return wl_display_get_error(display_) == 0;
  }

  bool WaitEvent(uint32_t timeout_ms, Event* out_event) override {
    if (!display_) return false;
    if (out_event) out_event->type = EventType::kNone;
    // أحداث اصطناعية جاهزة تُسلَّم فورًا
    if (!synthetic_.empty()) {
      if (out_event) *out_event = synthetic_.front(), synthetic_.erase(synthetic_.begin());
      return true;
    }
    const bool ok = DrainProtocol(timeout_ms, nullptr, out_event);
    if (!ok) return false;
    if (out_event && out_event->type == EventType::kNone && !synthetic_.empty()) {
      *out_event = synthetic_.front();
      synthetic_.erase(synthetic_.begin());
    }
    return true;
  }

  uint64_t FramesPresented() const { return frames_presented_; }

 private:
  friend std::unique_ptr<Window> Window::CreateWayland(const WindowConfig&);

  bool InitRegistry() {
    registry_ = wl_display_get_registry(display_);
    if (!registry_) return false;
    wl_registry_add_listener(registry_, &kRegistryListener, this);
    wl_display_roundtrip(display_);  // يدفع الـ globals
    if (!compositor_ || !shm_ || !xdg_wm_base_) {
      ULTRA_LOG_ERROR("upal", "Wayland: missing globals (compositor=%d shm=%d xdg_wm_base=%d)",
                      compositor_ != nullptr, shm_ != nullptr, xdg_wm_base_ != nullptr);
      return false;
    }
    xdg_wm_base_add_listener(xdg_wm_base_, &kWmBaseListener, this);
    return true;
  }

  bool CreateShell(uint32_t width, uint32_t height) {
    surface_ = wl_compositor_create_surface(compositor_);
    if (!surface_) return false;
    xdg_surface_ = xdg_wm_base_get_xdg_surface(xdg_wm_base_, surface_);
    if (!xdg_surface_) return false;
    xdg_surface_add_listener(xdg_surface_, &kXdgSurfaceListener, this);
    toplevel_ = xdg_surface_get_toplevel(xdg_surface_);
    if (!toplevel_) return false;
    xdg_toplevel_add_listener(toplevel_, &kTopLevelListener, this);
    xdg_toplevel_set_title(toplevel_, title_hint_.c_str());
    xdg_toplevel_set_min_size(toplevel_, static_cast<int32_t>(min_w_), static_cast<int32_t>(min_h_));
    if (!resizable_hint_) {
      // xdg-toplevel states: ضبط الأقصى = تصغير ثابت عمليًا (أقصى مرسلة للمُركِّب)
      xdg_toplevel_set_max_size(toplevel_, static_cast<int32_t>(width), static_cast<int32_t>(height));
    }
    wl_surface_commit(surface_);
    // الانتظار لأول configure (إلزامي قبل أي buffer)
    for (int i = 0; i < 100 && !xdg_configured_; ++i) {
      wl_display_roundtrip(display_);
    }
    if (!xdg_configured_) {
      ULTRA_LOG_ERROR("upal", "Wayland: no xdg configure from compositor — refusing fake window");
      return false;
    }
    width_ = width;
    height_ = height;
    return true;
  }

  ShmBuffer* AcquireBuffer(uint32_t w, uint32_t h) {
    // اجمع أحداث release قبل الاختيار
    wl_display_dispatch_pending(display_);
    for (auto& b : buffers_) {
      if (!b.busy && b.width == w && b.height == h) return &b;
    }
    if (buffers_.size() >= 3) return nullptr;  // حد أقصى — لا ننشئ بلا نهاية
    ShmBuffer buf{};
    const size_t stride = static_cast<size_t>(w) * 4;
    buf.bytes = stride * h;
    const int fd = memfd_create_wrapper("ultra-upal-shm", MFD_CLOEXEC);
    if (fd < 0) { ULTRA_LOG_ERROR("upal", "Wayland: memfd_create: %s", std::strerror(errno)); return nullptr; }
    if (ftruncate(fd, static_cast<off_t>(buf.bytes)) != 0) {
      ULTRA_LOG_ERROR("upal", "Wayland: ftruncate: %s", std::strerror(errno));
      ::close(fd);
      return nullptr;
    }
    buf.data = mmap(nullptr, buf.bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (buf.data == MAP_FAILED) {
      ULTRA_LOG_ERROR("upal", "Wayland: mmap: %s", std::strerror(errno));
      ::close(fd);
      return nullptr;
    }
    wl_shm_pool* pool = wl_shm_create_pool(shm_, fd, static_cast<int32_t>(buf.bytes));
    ::close(fd);  // الـ pool يملك مرجعه الآن
    if (!pool) {
      munmap(buf.data, buf.bytes);
      ULTRA_LOG_ERROR("upal", "Wayland: wl_shm_create_pool failed");
      return nullptr;
    }
    buf.buffer = wl_shm_pool_create_buffer(pool, 0, static_cast<int32_t>(w),
                                           static_cast<int32_t>(h),
                                           static_cast<int32_t>(stride),
                                           WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    if (!buf.buffer) {
      munmap(buf.data, buf.bytes);
      ULTRA_LOG_ERROR("upal", "Wayland: wl_shm_pool_create_buffer failed");
      return nullptr;
    }
    buf.width = w;
    buf.height = h;
    buf.busy = false;
    wl_buffer_add_listener(buf.buffer, &kBufferListener, this);
    buffers_.push_back(std::move(buf));
    return &buffers_.back();
  }

  // يستنفد البروتوكول؛ blocking=false (استطلاع poll(0)) أو مهلة timeout_ms (~poll(timeout)).
  // fill_out=true: أول حدث يُرسل إلى out_event (لـ WaitEvent). وإلا تُدفَع الأحداث إلى out_events.
  bool DrainProtocol(uint32_t timeout_ms, std::vector<Event>* collector, Event* out_event = nullptr) {
    wl_display_flush(display_);
    if (wl_display_prepare_read(display_) != 0) {
      wl_display_dispatch_pending(display_);  // كانت هناك أحداث جاهزة
      // بعد dispatch الأحداث صارت في synthetic_ أو ذهبت لـ collector عبر PushEvent أدناه — نعيد المحاولة بلا حظر
      timeout_ms = 0;
      if (wl_display_prepare_read(display_) != 0) { wl_display_dispatch_pending(display_); return true; }
    }
    pollfd pfd{wl_display_get_fd(display_), POLLIN, 0};
    const int rc = poll(&pfd, 1, static_cast<int>(timeout_ms));
    if (rc > 0) {
      wl_display_read_events(display_);
    } else {
      wl_display_cancel_read(display_);
      if (rc < 0) return false;
    }
    wl_display_dispatch_pending(display_);
    (void)collector;
    (void)out_event;
    EmitPendingSynthetics(collector);
    if (out_event && !synthetic_.empty()) {
      *out_event = synthetic_.front();
      synthetic_.erase(synthetic_.begin());
    }
    return wl_display_get_error(display_) == 0;
  }

  void EmitPendingSynthetics(std::vector<Event>* collector) {
    if (!collector) return;
    while (!synthetic_.empty()) {
      collector->push_back(synthetic_.front());
      synthetic_.erase(synthetic_.begin());
    }
  }

  void PushSynthetic(Event&& e) { synthetic_.push_back(std::move(e)); }

  static void RegistryGlobal(void* data, wl_registry* registry, uint32_t id,
                             const char* interface, uint32_t version) {
    auto* self = static_cast<WaylandWindow*>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
      self->compositor_ = static_cast<wl_compositor*>(
          wl_registry_bind(registry, id, &wl_compositor_interface, 4 < version ? 4 : version));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
      self->shm_ = static_cast<wl_shm*>(wl_registry_bind(registry, id, &wl_shm_interface, 1));
    } else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0) {
      self->xdg_wm_base_ = static_cast<xdg_wm_base*>(
          wl_registry_bind(registry, id, &xdg_wm_base_interface, 1));
    } else if (std::strcmp(interface, wl_seat_interface.name) == 0) {
      self->seat_ = static_cast<wl_seat*>(wl_registry_bind(registry, id, &wl_seat_interface, 7));
      wl_seat_add_listener(self->seat_, &kSeatListener, self);
    }
  }
  static void RegistryGlobalRemove(void*, wl_registry*, uint32_t) {}
  static constexpr wl_registry_listener kRegistryListener = {RegistryGlobal, RegistryGlobalRemove};

  static void WmBasePing(void*, xdg_wm_base* base, uint32_t serial) {
    xdg_wm_base_pong(base, serial);  // keepalive — إلزامي وإلا قتل المُركِّب النافذة
  }
  static constexpr xdg_wm_base_listener kWmBaseListener = {WmBasePing};

  static void XdgSurfaceConfigure(void* data, xdg_surface* surface, uint32_t serial) {
    auto* self = static_cast<WaylandWindow*>(data);
    xdg_surface_ack_configure(surface, serial);
    const bool first = !self->xdg_configured_;
    self->xdg_configured_ = true;
    if (first) {
      Event e{};
      e.type = EventType::kExpose;  // أول رسم مطلوب — يعادل Expose في X11
      self->PushSynthetic(std::move(e));
    }
  }
  static constexpr xdg_surface_listener kXdgSurfaceListener = {XdgSurfaceConfigure};

  static void TopLevelConfigure(void* data, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
    auto* self = static_cast<WaylandWindow*>(data);
    if (w > 0 && h > 0) {
      self->pending_width_ = static_cast<uint32_t>(w);
      self->pending_height_ = static_cast<uint32_t>(h);
      const uint32_t old_w = self->width_, old_h = self->height_;
      if (old_w != 0 && (old_w != self->pending_width_ || old_h != self->pending_height_)) {
        Event e{};
        e.type = EventType::kResize;
        e.width = self->pending_width_;
        e.height = self->pending_height_;
        self->width_ = self->pending_width_;
        self->height_ = self->pending_height_;
        self->PushSynthetic(std::move(e));
      } else if (old_w == 0) {
        self->width_ = self->pending_width_;
        self->height_ = self->pending_height_;
      }
    }
  }
  static void TopLevelClose(void* data, xdg_toplevel*) {
    auto* self = static_cast<WaylandWindow*>(data);
    Event e{};
    e.type = EventType::kClose;  // زر الإغلاق من المُركِّب
    self->PushSynthetic(std::move(e));
  }
  static constexpr xdg_toplevel_listener kTopLevelListener = {TopLevelConfigure, TopLevelClose, nullptr};

  static void SeatCapabilities(void* data, wl_seat* seat, uint32_t caps) {
    auto* self = static_cast<WaylandWindow*>(data);
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !self->keyboard_) {
      self->keyboard_ = wl_seat_get_keyboard(seat);
      wl_keyboard_add_listener(self->keyboard_, &kKeyboardListener, self);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !self->pointer_) {
      self->pointer_ = wl_seat_get_pointer(seat);
      wl_pointer_add_listener(self->pointer_, &kPointerListener, self);
    }
  }
  static void SeatName(void*, wl_seat*, const char*) {}
  static constexpr wl_seat_listener kSeatListener = {SeatCapabilities, SeatName};

  static void KbKeymap(void* data, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    auto* self = static_cast<WaylandWindow*>(data);
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { ::close(fd); return; }
    void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map == MAP_FAILED) { ::close(fd); return; }
    self->xkb_keymap_ = xkb_keymap_new_from_string(self->xkb_context_,
                                                   static_cast<const char*>(map),
                                                   XKB_KEYMAP_FORMAT_TEXT_V1,
                                                   XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, size);
    ::close(fd);
    if (self->xkb_keymap_) self->xkb_state_ = xkb_state_new(self->xkb_keymap_);
  }
  static void KbEnter(void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {}
  static void KbLeave(void*, wl_keyboard*, uint32_t, wl_surface*) {}
  static void KbKey(void* data, wl_keyboard*, uint32_t, uint32_t, uint32_t key, uint32_t state) {
    auto* self = static_cast<WaylandWindow*>(data);
    Event e{};
    e.type = (state == WL_KEYBOARD_KEY_STATE_PRESSED) ? EventType::kKeyPress : EventType::kKeyRelease;
    if (!self->xkb_state_) return;
    const xkb_keycode_t kc = key + 8;  // evdev → xkb
    e.key.keysym = static_cast<uint32_t>(xkb_state_key_get_one_sym(self->xkb_state_, kc));  // = X11 KeySym
    e.key.keycode = key;
    char utf8[8] = {};
    const int n = xkb_state_key_get_utf8(self->xkb_state_, kc, utf8, sizeof(utf8));
    if (n > 0) std::memcpy(e.key.utf8, utf8, sizeof(utf8));
    e.key.ctrl  = xkb_state_mod_name_is_active(self->xkb_state_, "Control", XKB_STATE_MODS_EFFECTIVE) > 0;
    e.key.shift = xkb_state_mod_name_is_active(self->xkb_state_, "Shift",   XKB_STATE_MODS_EFFECTIVE) > 0;
    e.key.alt   = xkb_state_mod_name_is_active(self->xkb_state_, "Mod1",    XKB_STATE_MODS_EFFECTIVE) > 0;
    e.key.meta  = xkb_state_mod_name_is_active(self->xkb_state_, "Mod4",    XKB_STATE_MODS_EFFECTIVE) > 0;
    self->PushSynthetic(std::move(e));
  }
  static void KbModifiers(void* data, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched,
                          uint32_t locked, uint32_t group) {
    auto* self = static_cast<WaylandWindow*>(data);
    if (self->xkb_state_)
      xkb_state_update_mask(self->xkb_state_, depressed, latched, locked, 0, 0, group);
  }
  static void KbRepeatInfo(void*, wl_keyboard*, int32_t, int32_t) {}
  static constexpr wl_keyboard_listener kKeyboardListener = {
      KbKeymap, KbEnter, KbLeave, KbKey, KbModifiers, KbRepeatInfo};

  static void PointerEnter(void* data, wl_pointer*, uint32_t, wl_surface*, wl_fixed_t sx,
                           wl_fixed_t sy) {
    auto* self = static_cast<WaylandWindow*>(data);
    self->pointer_x_ = wl_fixed_to_double(sx);
    self->pointer_y_ = wl_fixed_to_double(sy);
  }
  static void PointerLeave(void*, wl_pointer*, uint32_t, wl_surface*) {}
  static void PointerMotion(void* data, wl_pointer*, uint32_t, wl_fixed_t sx, wl_fixed_t sy) {
    auto* self = static_cast<WaylandWindow*>(data);
    self->pointer_x_ = wl_fixed_to_double(sx);
    self->pointer_y_ = wl_fixed_to_double(sy);
    Event e{};
    e.type = EventType::kMouseMove;
    e.mouse.x = static_cast<int32_t>(self->pointer_x_);
    e.mouse.y = static_cast<int32_t>(self->pointer_y_);
    self->PushSynthetic(std::move(e));
  }
  static void PointerButton(void* data, wl_pointer*, uint32_t, uint32_t, uint32_t button,
                            uint32_t state) {
    auto* self = static_cast<WaylandWindow*>(data);
    Event e{};
    e.type = (state == WL_POINTER_BUTTON_STATE_PRESSED) ? EventType::kMousePress
                                                        : EventType::kMouseRelease;
    switch (button) {  // evdev
      case 0x110: e.mouse.button = 1; break;  // BTN_LEFT
      case 0x111: e.mouse.button = 3; break;  // BTN_RIGHT
      case 0x112: e.mouse.button = 2; break;  // BTN_MIDDLE
      default: e.mouse.button = 0; break;
    }
    e.mouse.x = static_cast<int32_t>(self->pointer_x_);
    e.mouse.y = static_cast<int32_t>(self->pointer_y_);
    self->PushSynthetic(std::move(e));
  }
  static void PointerAxis(void*, wl_pointer*, uint32_t, uint32_t, wl_fixed_t) {}
  static void PointerFrame(void*, wl_pointer*) {}
  static void PointerAxisSource(void*, wl_pointer*, uint32_t) {}
  static void PointerAxisStop(void*, wl_pointer*, uint32_t, uint32_t) {}
  static void PointerAxisDiscrete(void*, wl_pointer*, uint32_t, int32_t) {}
  static constexpr wl_pointer_listener kPointerListener = {
      PointerEnter, PointerLeave, PointerMotion, PointerButton,
      PointerAxis,  PointerFrame, PointerAxisSource, PointerAxisStop, PointerAxisDiscrete,
      nullptr, nullptr};

  static void BufferRelease(void* data, wl_buffer* buffer) {
    auto* self = static_cast<WaylandWindow*>(data);
    for (auto& b : self->buffers_) {
      if (b.buffer == buffer) { b.busy = false; return; }
    }
  }
  static constexpr wl_buffer_listener kBufferListener = {BufferRelease};

  void Teardown() {
    for (auto& b : buffers_) {
      if (b.buffer) wl_buffer_destroy(b.buffer);
      if (b.data && b.data != MAP_FAILED) munmap(b.data, b.bytes);
    }
    buffers_.clear();
    if (xkb_state_) xkb_state_unref(xkb_state_);
    if (xkb_keymap_) xkb_keymap_unref(xkb_keymap_);
    if (xkb_context_) xkb_context_unref(xkb_context_);
    if (keyboard_) wl_keyboard_destroy(keyboard_);
    if (pointer_) wl_pointer_destroy(pointer_);
    if (seat_) wl_seat_destroy(seat_);
    if (toplevel_) xdg_toplevel_destroy(toplevel_);
    if (xdg_surface_) xdg_surface_destroy(xdg_surface_);
    if (surface_) wl_surface_destroy(surface_);
    if (xdg_wm_base_) xdg_wm_base_destroy(xdg_wm_base_);
    if (shm_) wl_shm_destroy(shm_);
    if (compositor_) wl_compositor_destroy(compositor_);
    if (registry_) wl_registry_destroy(registry_);
    if (display_) {
      wl_display_roundtrip(display_);  // ادفع التدمير قبل قطع الاتصال
      wl_display_disconnect(display_);
    }
    display_ = nullptr;
  }

  wl_display* display_ = nullptr;
  wl_registry* registry_ = nullptr;
  wl_compositor* compositor_ = nullptr;
  wl_shm* shm_ = nullptr;
  xdg_wm_base* xdg_wm_base_ = nullptr;
  wl_seat* seat_ = nullptr;
  wl_keyboard* keyboard_ = nullptr;
  wl_pointer* pointer_ = nullptr;
  wl_surface* surface_ = nullptr;
  xdg_surface* xdg_surface_ = nullptr;
  xdg_toplevel* toplevel_ = nullptr;

  uint32_t width_ = 0, height_ = 0, pending_width_ = 0, pending_height_ = 0;
  uint32_t min_w_ = 160, min_h_ = 120;
  bool resizable_hint_ = true;
  std::string title_hint_ = "Ultra";
  bool shown_ = false;
  bool xdg_configured_ = false;

  xkb_context* xkb_context_ = nullptr;
  xkb_keymap* xkb_keymap_ = nullptr;
  xkb_state* xkb_state_ = nullptr;
  double pointer_x_ = 0, pointer_y_ = 0;

  std::vector<ShmBuffer> buffers_;
  std::vector<uint8_t> shadow_;
  uint32_t shadow_w_ = 0, shadow_h_ = 0;
  uint64_t frames_presented_ = 0;
  std::vector<Event> synthetic_;
};

}  // namespace

bool Window::WaylandAvailable() {
  wl_display* d = wl_display_connect(nullptr);
  if (!d) return false;
  wl_display_disconnect(d);
  return true;
}

std::unique_ptr<Window> Window::CreateWayland(const WindowConfig& config) {
  if (config.width == 0 || config.height == 0 || config.min_width == 0 || config.min_height == 0) {
    ULTRA_LOG_ERROR("upal", "CreateWayland: invalid dimensions %ux%u (min %ux%u)", config.width,
                    config.height, config.min_width, config.min_height);
    return nullptr;
  }
  if (config.width > 16384 || config.height > 16384) {
    ULTRA_LOG_ERROR("upal", "CreateWayland: dimensions %ux%u exceed 16384 cap", config.width, config.height);
    return nullptr;
  }
  auto* win = new WaylandWindow();
  win->title_hint_ = config.title;
  win->min_w_ = config.min_width;
  win->min_h_ = config.min_height;
  win->resizable_hint_ = config.resizable;
  win->width_ = config.width;
  win->height_ = config.height;
  win->xkb_context_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

  win->display_ = wl_display_connect(nullptr);
  if (!win->display_) {
    const char* wd = getenv("WAYLAND_DISPLAY");
    ULTRA_LOG_ERROR("upal", "CreateWayland: wl_display_connect failed (WAYLAND_DISPLAY=%s) — no Wayland session?",
                    wd ? wd : "<unset>");
    delete win;
    return nullptr;
  }
  if (!win->InitRegistry() || !win->CreateShell(config.width, config.height)) {
    delete win;  // Teardown في ~WaylandWindow يهدم ما أُنشئ
    return nullptr;
  }
  ULTRA_LOG_INFO("upal", "CreateWayland: %ux%u title='%s'", config.width, config.height,
                 config.title.c_str());
  return std::unique_ptr<Window>(win);
}

}  // namespace ultra::upal
