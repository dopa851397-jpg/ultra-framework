// اختبارات UPAL — تعمل مقابل خادم X حقيقي (Xvfb في CI). بدون X تُطبع SKIP وَتُعتبر ناجحة شكليًا فقط.
#include "../include/ultra/upal/upal.hpp"
#include "../../core/include/ultra/log.hpp"

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include "../../core/include/ultra/time.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/stat.h>

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond, name)                                  \
  do {                                                     \
    ++g_checks;                                            \
    if (!(cond)) { ++g_failures; std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, name); } \
  } while (0)

using ultra::upal::CreateWindow;
using ultra::upal::Event;
using ultra::upal::EventType;
using ultra::upal::Window;
using ultra::upal::WindowConfig;

// صورة RGB24 معروفة: 4 أرباع بألوان نقية + شريط أبيض — تتحقق بدقة من مسار XPutImage/XGetImage
static std::vector<uint8_t> MakeTestImage(uint32_t w, uint32_t h) {
  std::vector<uint8_t> px(static_cast<size_t>(w) * h * 3, 0);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      uint8_t r = 0, g = 0, b = 0;
      if (x < w / 2 && y < h / 2) { r = 255; }                // أحمر
      else if (x >= w / 2 && y < h / 2) { g = 255; }          // أخضر
      else if (x < w / 2) { b = 255; }                        // أزرق
      else { r = 255; g = 255; b = 255; }                     // أبيض
      const size_t i = (static_cast<size_t>(y) * w + x) * 3;
      px[i] = r; px[i + 1] = g; px[i + 2] = b;
    }
  }
  return px;
}

static pid_t g_xvfb_pid = 0;
static void CleanupXvfb() {
  if (g_xvfb_pid > 0) { kill(g_xvfb_pid, SIGTERM); waitpid(g_xvfb_pid, nullptr, 0); }
}

// بدون جلسة X: نحاول تشغيل Xvfb خاص بنا ثم نعيد تنفيذ أنفسنا مع DISPLAY مضبوطة —
// بهذا تُتحقق الاختبارات فعليًا بدل أن تتخطى صامتة. إن تعذر Xvfb: SKIP صريح (لا PASS وهمي).
static bool ReexecUnderXvfb(const char* argv0) {
  if (std::getenv("ULTRA_UPAL_XVFB")) return false;  // نحن بالفعل داخل إعادة التنفيذ
  for (int disp = 90; disp < 110; ++disp) {
    const std::string d = ":" + std::to_string(disp);
    const std::string lock = "/tmp/.X11-unix/X" + std::to_string(disp);
    if (access(lock.c_str(), F_OK) == 0) continue;
    const pid_t pid = fork();
    if (pid == 0) {
      execlp("Xvfb", "Xvfb", d.c_str(), "-screen", "0", "1280x800x24", static_cast<char*>(nullptr));
      _exit(127);
    }
    if (pid < 0) continue;
    bool ready = false;
    for (int i = 0; i < 100; ++i) {
      if (access(lock.c_str(), F_OK) == 0) { ready = true; break; }
      struct timespec ts{0, 20'000'000};
      nanosleep(&ts, nullptr);
    }
    if (!ready) { kill(pid, SIGTERM); waitpid(pid, nullptr, 0); continue; }
    setenv("DISPLAY", d.c_str(), 1);
    setenv("ULTRA_UPAL_XVFB", std::to_string(pid).c_str(), 1);
    execlp(argv0, argv0, static_cast<char*>(nullptr));
    _exit(126);  // execlp فشل
  }
  return false;
}

static int RunX11Section(int argc, char** argv) {
  (void)argc;
  if (!Window::X11Available()) {
    if (ReexecUnderXvfb(argv[0])) return 126;  // لن يصل هنا إلا عند فشل re-exec
    std::fprintf(stderr, "SKIP: no X11 session and Xvfb unavailable — 0 checks run, nothing verified\n");
    return 0;
  }
  if (const char* pid_env = std::getenv("ULTRA_UPAL_XVFB")) {
    g_xvfb_pid = static_cast<pid_t>(std::atoi(pid_env));
    std::atexit(CleanupXvfb);
  }
  std::fprintf(stderr, "[t] X11 session detected — running real-window checks\n");

  WindowConfig cfg;
  cfg.title = "ultra-upal-test";
  cfg.width = 320;
  cfg.height = 240;
  cfg.min_width = 160;
  cfg.min_height = 120;
  cfg.resizable = true;

  auto win = CreateWindow(cfg, ultra::upal::WindowBackend::kX11);
  CHECK(win != nullptr, "window created on real X11");
  if (!win) { std::fprintf(stderr, "1 check(s), 1 failure(s)\n"); return 1; }

  uint32_t w = 0, h = 0;
  CHECK(win->GetSize(&w, &h) && w == 320 && h == 240, "size roundtrip 320x240");
  CHECK(win->NativeHandle() != 0, "native handle (XID) returned");
  CHECK(win->Show(), "window mapped");
  CHECK(win->IsShown(), "IsShown reflects Show()");
  CHECK(win->SetTitle("ultra-upal-renamed"), "title updated");

  // 1) Present + readback: مسار XPutImage ثم XGetImage
  const auto img = MakeTestImage(320, 240);
  CHECK(win->PresentRGB24(img.data(), 320 * 3, 320, 240), "PresentRGB24 on live window");
  std::vector<uint8_t> back;
  CHECK(win->ReadbackRGB24(&back), "ReadbackRGB24 from live window");
  if (back.size() == img.size()) {
    int mismatch = 0;
    for (size_t i = 0; i < img.size(); ++i) if (std::abs(int(img[i]) - int(back[i])) > 8) ++mismatch;
    CHECK(mismatch == 0, "readback pixels match presented image (tolerance 8)");
  } else {
    ++g_checks; ++g_failures;
    std::fprintf(stderr, "FAIL: readback size %zu != expected %zu\n", back.size(), img.size());
  }

  // 2) أحداث الإغلاق المُولَّدة عبر XSendEvent (WM_DELETE_WINDOW) — تُختبر حلقة الأحداث كاملة
  {
    Display* d = XOpenDisplay(nullptr);
    CHECK(d != nullptr, "second display connection for event injection");
    if (d) {
      XEvent ev{};
      ev.xclient.type = ClientMessage;
      ev.xclient.serial = 0;
      ev.xclient.send_event = True;
      ev.xclient.window = static_cast<::Window>(win->NativeHandle());
      ev.xclient.message_type = XInternAtom(d, "WM_PROTOCOLS", False);
      ev.xclient.format = 32;
      ev.xclient.data.l[0] = static_cast<long>(XInternAtom(d, "WM_DELETE_WINDOW", False));
      ev.xclient.data.l[1] = CurrentTime;
      XSendEvent(d, ev.xclient.window, False, NoEventMask, &ev);
      XFlush(d);
      XCloseDisplay(d);
    }
    std::vector<ultra::upal::Event> events;
    bool saw_close = false;
    for (int attempt = 0; attempt < 50 && !saw_close; ++attempt) {
      events.clear();
      CHECK(win->PumpEvents(&events), "PumpEvents survives injection round");
      for (const auto& e : events) if (e.type == EventType::kClose) saw_close = true;
      if (!saw_close) { struct timespec ts{0, 10'000'000}; nanosleep(&ts, nullptr); }
    }
    CHECK(saw_close, "WM_DELETE_WINDOW delivered as kClose");
  }

  // 3) تغيير الحجم: XResizeWindow من جهة العميل → ConfigureNotify → kResize
  {
    Display* d = XOpenDisplay(nullptr);
    CHECK(d != nullptr, "display for resize injection");
    if (d) {
      XResizeWindow(d, static_cast<::Window>(win->NativeHandle()), 400, 300);
      XFlush(d);
      XCloseDisplay(d);
    }
    std::vector<ultra::upal::Event> events;
    bool saw_resize = false;
    for (int attempt = 0; attempt < 50 && !saw_resize; ++attempt) {
      events.clear();
      win->PumpEvents(&events);
      for (const auto& e : events)
        if (e.type == EventType::kResize && e.width == 400 && e.height == 300) saw_resize = true;
      if (!saw_resize) { struct timespec ts{0, 10'000'000}; nanosleep(&ts, nullptr); }
    }
    CHECK(saw_resize, "resize to 400x300 observed as kResize");
    uint32_t nw = 0, nh = 0;
    CHECK(win->GetSize(&nw, &nh) && nw == 400 && nh == 300, "GetSize after resize = 400x300");
  }

  // 4) لوحة المفاتيح: KeyPress لسطر 'a' عبر XSendEvent — يصل كـ kKeyPress بـ keysym/utf8 صحيح
  {
    Display* d = XOpenDisplay(nullptr);
    CHECK(d != nullptr, "display for key injection");
    if (d) {
      const KeyCode kc = XKeysymToKeycode(d, XK_a);
      XEvent ev{};
      ev.xkey.type = KeyPress;
      ev.xkey.display = d;
      ev.xkey.window = static_cast<::Window>(win->NativeHandle());
      ev.xkey.root = RootWindow(d, DefaultScreen(d));
      ev.xkey.subwindow = 0;
      ev.xkey.time = CurrentTime;
      ev.xkey.x = 0; ev.xkey.y = 0; ev.xkey.x_root = 0; ev.xkey.y_root = 0;
      ev.xkey.state = 0;
      ev.xkey.keycode = kc;
      ev.xkey.same_screen = True;
      XSendEvent(d, ev.xkey.window, False, KeyPressMask, &ev);
      XFlush(d);
      XCloseDisplay(d);
    }
    std::vector<ultra::upal::Event> events;
    bool saw_key = false;
    for (int attempt = 0; attempt < 50 && !saw_key; ++attempt) {
      events.clear();
      win->PumpEvents(&events);
      for (const auto& e : events)
        if (e.type == EventType::kKeyPress && e.key.keysym == static_cast<uint32_t>(XK_a))
          saw_key = true;
      if (!saw_key) { struct timespec ts{0, 10'000'000}; nanosleep(&ts, nullptr); }
    }
    CHECK(saw_key, "KeyPress 'a' delivered with keysym");
  }

  // 5) WaitEvent: بلا حظر مع مهلة 1ms يعيد kNone عند غياب أحداث
  {
    Event e{};
    const uint64_t t0 = ultra::MonotonicMs();
    const bool ok = win->WaitEvent(1, &e);
    const uint64_t dt = ultra::MonotonicMs() - t0;
    CHECK(ok, "WaitEvent returns (no crash) with 1ms timeout");
    CHECK(dt < 2000, "WaitEvent respects ~1ms timeout (no spin, no hang)");
  }

  // 6) التحقق من رفض الصور الأكبر من النافذة (لا قصّ صامت)
  {
    const auto big = MakeTestImage(401, 301);
    CHECK(!win->PresentRGB24(big.data(), 401 * 3, 401, 301), "oversize image rejected explicitly");
  }

  win->Hide();
  win.reset();

  std::fprintf(stderr, "x11: %d check(s), %d failure(s)\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}

// Wayland: تعمل فقط عند توفر مقبس Wayland (WAYLAND_DISPLAY) — وإلا SKIP صريح (لا PASS وهمي).
static int RunWaylandSection() {
  int wl_fail = 0, wl_checks = 0;
  auto CHECKWL = [&](bool cond, const char* name) {
    ++wl_checks;
    if (!cond) { ++wl_fail; std::fprintf(stderr, "FAIL[wl]: %s\n", name); }
  };
  using ultra::upal::WindowBackend;
  if (!Window::WaylandAvailable()) {
    std::fprintf(stderr, "wayland: SKIP — no Wayland session (WAYLAND_DISPLAY unset or refused); nothing verified\n");
    return 0;
  }
  std::fprintf(stderr, "[t] Wayland session detected — running real-window checks\n");

  WindowConfig cfg;
  cfg.title = "ultra-upal-wl-test";
  cfg.width = 320;
  cfg.height = 240;
  cfg.min_width = 160;
  cfg.min_height = 120;
  cfg.resizable = true;

  auto win = CreateWindow(cfg, WindowBackend::kWayland);
  CHECKWL(win != nullptr, "window created on real Wayland (xdg-shell)");
  if (!win) { std::fprintf(stderr, "wayland: 1 check(s), 1 failure(s)\n"); return 1; }

  // xdg-shell يلزم أول ack_configure قبل commit — النافذة تنتظره داخليًا عند الإنشاء.
  uint32_t w = 0, h = 0;
  CHECKWL(win->GetSize(&w, &h) && w == 320 && h == 240, "size roundtrip 320x240 after configure");
  CHECKWL(win->NativeHandle() != 0, "native handle (wl_surface*) returned");
  CHECKWL(win->Show(), "surface committed/mapped");
  CHECKWL(win->IsShown(), "IsShown reflects Show()");
  CHECKWL(win->SetTitle("ultra-upal-wl-renamed"), "title updated via xdg_toplevel_set_title");

  // Expose اصطناعي بعد أول ack — يظهر في أول PumpEvents
  std::vector<ultra::upal::Event> events;
  bool saw_expose = false;
  for (int i = 0; i < 50 && !saw_expose; ++i) {
    events.clear();
    if (!win->PumpEvents(&events)) break;
    for (const auto& e : events) if (e.type == EventType::kExpose) saw_expose = true;
    if (!saw_expose) { struct timespec ts{0, 10'000'000}; nanosleep(&ts, nullptr); }
  }
  CHECKWL(saw_expose, "first xdg configure yields kExpose");

  // Present + Readback (نسخة الظل الموثّقة): تحقق بايتي كامل من تحويل RGB24→XRGB8888
  const auto img = MakeTestImage(320, 240);
  CHECKWL(win->PresentRGB24(img.data(), 320 * 3, 320, 240), "PresentRGB24 (wl_shm buffer commit)");
  std::vector<uint8_t> back;
  CHECKWL(win->ReadbackRGB24(&back), "ReadbackRGB24 returns last presented frame");
  CHECKWL(back == img, "readback bytes equal presented RGB24 (format conversion verified)");

  // البروتوكول حي: roundtrip عبر PumpEvents لا يفشل (لا بروتوكول خطأ من المُركِّب)
  CHECKWL(win->PumpEvents(&events), "PumpEvents survives compositor roundtrip");

  // WaitEvent قصيرة بلا حظر
  {
    ultra::upal::Event e{};
    const uint64_t t0 = ultra::MonotonicMs();
    const bool ok = win->WaitEvent(1, &e);
    const uint64_t dt = ultra::MonotonicMs() - t0;
    CHECKWL(ok, "WaitEvent returns with 1ms timeout");
    CHECKWL(dt < 2000, "WaitEvent respects timeout (no hang)");
  }

  // الوسيطات الفاسدة مرفوضة صراحة (مؤشر فارغ / أبعاد صفرية)
  CHECKWL(!win->PresentRGB24(nullptr, 0, 0, 0), "null pixels rejected explicitly");
  CHECKWL(!win->PresentRGB24(img.data(), 10, 320, 240), "stride too small rejected explicitly");
  CHECKWL(!win->PresentRGB24(img.data(), 320 * 3, 0, 240), "zero width rejected explicitly");

  win->Hide();
  win.reset();
  std::fprintf(stderr, "wayland: %d check(s), %d failure(s)\n", wl_checks, wl_fail);
  return wl_fail == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
  const bool child = std::getenv("ULTRA_UPAL_X11_CHILD") != nullptr;
  if (child) return RunX11Section(argc, argv);  // فرع Xvfb المعاد تنفيذه
  const int wl_rc = RunWaylandSection();
  // X11: إما الجلسة الأصلية أو Xvfb خاص عبر إعادة تنفيذ في فرع
  if (Window::X11Available()) {
    const int x11_rc = RunX11Section(argc, argv);
    std::fprintf(stderr, "upal: x11=%d wayland=%d\n", x11_rc, wl_rc);
    return (x11_rc == 0 && wl_rc == 0) ? 0 : 1;
  }
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("ULTRA_UPAL_X11_CHILD", "1", 1);
    execlp(argv[0], argv[0], static_cast<char*>(nullptr));
    _exit(126);
  }
  int status = 0;
  if (pid > 0) waitpid(pid, &status, 0);
  const int x11_rc = (pid > 0 && WIFEXITED(status)) ? WEXITSTATUS(status) : 126;
  std::fprintf(stderr, "upal: x11(xvfb child)=%d wayland=%d\n", x11_rc, wl_rc);
  return (x11_rc == 0 && wl_rc == 0) ? 0 : 1;
}
