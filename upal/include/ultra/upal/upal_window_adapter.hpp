// UpalWindowAdapter — يغلّف upal::Window كـ ultra::IAppWindow (للحقن في Application windowed).
#pragma once
#include "ultra/app_window.hpp"
#include "ultra/upal/upal.hpp"
#include <memory>
#include <vector>

namespace ultra::upal {

class UpalWindowAdapter final : public ::ultra::IAppWindow {
 public:
  explicit UpalWindowAdapter(std::unique_ptr<Window> inner) : inner_(std::move(inner)) {}
  bool Show() override { return inner_ ? inner_->Show() : false; }
  void Hide() override { if (inner_) inner_->Hide(); }
  bool SetTitle(const std::string& title) override { return inner_ ? inner_->SetTitle(title) : false; }
  bool GetSize(uint32_t* width, uint32_t* height) const override {
    return inner_ ? inner_->GetSize(width, height) : false;
  }
  uint64_t NativeHandle() const override { return inner_ ? inner_->NativeHandle() : 0; }
  bool PresentRGB24(const uint8_t* pixels, size_t stride_bytes, uint32_t width,
                    uint32_t height) override {
    return inner_ && inner_->PresentRGB24(pixels, stride_bytes, width, height);
  }
  bool PumpEvents(std::vector<::ultra::AppEvent>* out_events) override {
    if (!inner_) return false;
    std::vector<Event> events;
    if (!inner_->PumpEvents(&events)) return false;
    if (out_events) {
      out_events->clear();
      for (const auto& e : events) out_events->push_back(Translate(e));
    }
    return true;
  }
  Window* Inner() const { return inner_.get(); }  // للوصول إلى X11 الأصلي عند الحاجة

 private:
  static ::ultra::AppEvent Translate(const Event& e) {
    ::ultra::AppEvent out{};
    switch (e.type) {
      case EventType::kClose: out.type = ::ultra::AppEventType::kClose; break;
      case EventType::kResize: out.type = ::ultra::AppEventType::kResize; out.width = e.width; out.height = e.height; break;
      case EventType::kExpose: out.type = ::ultra::AppEventType::kExpose; break;
      case EventType::kKeyPress: out.type = ::ultra::AppEventType::kKeyPress; out.keysym = e.key.keysym; break;
      case EventType::kKeyRelease: out.type = ::ultra::AppEventType::kKeyRelease; out.keysym = e.key.keysym; break;
      case EventType::kMousePress: out.type = ::ultra::AppEventType::kMousePress; out.x = e.mouse.x; out.y = e.mouse.y; out.button = e.mouse.button; break;
      case EventType::kMouseRelease: out.type = ::ultra::AppEventType::kMouseRelease; out.x = e.mouse.x; out.y = e.mouse.y; out.button = e.mouse.button; break;
      case EventType::kMouseMove: out.type = ::ultra::AppEventType::kMouseMove; out.x = e.mouse.x; out.y = e.mouse.y; break;
      case EventType::kNone: out.type = ::ultra::AppEventType::kClose; break;  // لا يُولَّد أبدًا من PumpEvents
    }
    return out;
  }
  std::unique_ptr<Window> inner_;
};

}  // namespace ultra::upal
