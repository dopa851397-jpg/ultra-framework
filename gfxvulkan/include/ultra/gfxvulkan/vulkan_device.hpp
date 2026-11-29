// ultra::gfxvulkan — أول مسار GPU حقيقي في Ultra Framework: Vulkan مباشر على النظام.
// مُختبَر فعليًا على lavapipe (lvp — Vulkan على CPU) تحت Xvfb؛ الأجهزة الأخرى تُكتشف ولا تُدَّعى.
// SPIR-V مُضمّن (مولّد من shaders/*.vert|frag عبر glslangValidator — انظر triangle_spv.hpp).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

typedef struct xcb_connection_t xcb_connection_t;

namespace ultra::gfxvulkan {

struct VulkanDeviceInfo {
  std::string device_name;
  std::string driver_id;        // من VkPhysicalDeviceDriverProperties حين يتوفّر
  uint32_t api_version = 0;     // VK_API_VERSION_* (major<<22 | minor<<12 | patch)
  uint32_t vendor_id = 0;
  uint32_t device_id = 0;
  VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_MAX_ENUM;
  bool lavapipe = false;        // lvp/llvmpipe — Vulkan برمجي حقيقي، ليس تمثيلًا
  uint32_t graphics_queue_family = UINT32_MAX;
};

// اختيار الجهاز الحقيقي: لا Vulkan وهمي، لا طبقة توافق صامتة. الفشل صريح (nullptr + سجل).
class VulkanDevice {
 public:
  ~VulkanDevice();
  VulkanDevice(const VulkanDevice&) = delete;
  VulkanDevice& operator=(const VulkanDevice&) = delete;

  // prefer_lavapipe=true يفرض lvp عند وجوده (للحتمية في CI) — وإلا يُختار الأفضل حسب الترتيب.
  static std::unique_ptr<VulkanDevice> Create(bool require_surface_extensions,
                                              bool prefer_lavapipe = true);

  const VulkanDeviceInfo& Info() const { return info_; }
  VkInstance Instance() const { return instance_; }
  VkPhysicalDevice Physical() const { return physical_; }
  VkDevice Device() const { return device_; }
  VkQueue Queue() const { return queue_; }

 private:
  VulkanDevice() = default;
  bool Init(bool require_surface_extensions, bool prefer_lavapipe);

  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  VulkanDeviceInfo info_;
};

// رسم offscreen حقيقي: مثلث RGB يدور بزاوية معطاة إلى صورة RGBA8 ثم نسخها للذاكرة.
// لا يحتاج شاشة — مناسب لاختبارات CI. كل بكسل يُقرأ من الصورة الفعلية.
class VulkanOffscreenRenderer {
 public:
  ~VulkanOffscreenRenderer();
  static std::unique_ptr<VulkanOffscreenRenderer> Create(VulkanDevice* device, uint32_t width,
                                                         uint32_t height);
  // يرسم إطارًا بزاوية (راديان). false = فشل صريح.
  bool RenderFrame(float angle_radians);
  // ينسخ بكسلات آخر إطار مرسوم (RGBA8، صفوف مضغوطة، الأبعاد كما أُنشئت).
  bool ReadbackRGBA8(std::vector<uint8_t>* out_rgba8);

  uint32_t Width() const { return width_; }
  uint32_t Height() const { return height_; }

 private:
  VulkanOffscreenRenderer() = default;
  bool Init(VulkanDevice* device, uint32_t width, uint32_t height);
  bool CreateRenderTarget();
  bool CreatePipeline();
  bool RecordAndSubmit(float angle_radians);

  VulkanDevice* dev_ = nullptr;
  uint32_t width_ = 0, height_ = 0;
  VkImage image_ = VK_NULL_HANDLE;
  VkDeviceMemory image_memory_ = VK_NULL_HANDLE;
  VkImageView image_view_ = VK_NULL_HANDLE;
  VkRenderPass render_pass_ = VK_NULL_HANDLE;
  VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
  VkBuffer readback_buffer_ = VK_NULL_HANDLE;
  VkDeviceMemory readback_memory_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
};

// نافذة أصلية: Vulkan swapchain فوق VK_KHR_xcb_surface (من UPAL NativeDisplay() + NativeHandle()).
// يقدّم مثلثًا حقيقيًا على الشاشة؛ FIFO (vsync) إن توفّر.
class VulkanSwapchainRenderer {
 public:
  ~VulkanSwapchainRenderer();
  static std::unique_ptr<VulkanSwapchainRenderer> Create(VulkanDevice* device,
                                                         xcb_connection_t* connection,
                                                         uint32_t window_xid, uint32_t width,
                                                         uint32_t height);
  bool RenderFrame(float angle_radians);  // acquire → render → present (FIFO)
  bool Resize(uint32_t width, uint32_t height);  // يُعيد بناء swapchain/framebuffers
  uint32_t Width() const { return width_; }
  uint32_t Height() const { return height_; }

 private:
  VulkanSwapchainRenderer() = default;
  bool Init(VulkanDevice* device, xcb_connection_t* connection, uint32_t window_xid,
            uint32_t width, uint32_t height);
  bool CreateSurface(xcb_connection_t* connection, uint32_t window_xid);
  bool CreateSwapchain(uint32_t width, uint32_t height);
  void DestroySwapchain();
  bool CreateRenderPassAndPipeline();
  bool CreateFramebuffers();
  bool RenderToSwapchainImage(uint32_t image_index, float angle_radians);

  VulkanDevice* dev_ = nullptr;
  uint32_t width_ = 0, height_ = 0;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat swapchain_format_ = VK_FORMAT_B8G8R8A8_UNORM;
  VkExtent2D swapchain_extent_{};
  std::vector<VkImage> swapchain_images_;
  std::vector<VkImageView> swapchain_image_views_;
  std::vector<VkFramebuffer> swapchain_framebuffers_;
  VkRenderPass render_pass_ = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  std::vector<VkCommandBuffer> command_buffers_;
  VkSemaphore image_available_ = VK_NULL_HANDLE;
  VkSemaphore render_finished_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
};

}  // namespace ultra::gfxvulkan
