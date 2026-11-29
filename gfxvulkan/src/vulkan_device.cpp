// ultra::gfxvulkan — التطبيق: VkInstance → جهاز حقيقي (lavapipe عند عدم وجود GPU) → مثلث → عرض.
// كل عملية فاشلة تُسجَّل وتعيد false/nullptr. لا stub، لا محاكمة، لا Vulkan عبر ANGLE.
#include "ultra/gfxvulkan/vulkan_device.hpp"
#include "ultra/gfxvulkan/triangle_spv.hpp"
#include "ultra/log.hpp"

#define VK_USE_PLATFORM_XCB_KHR
#include <xcb/xcb.h>
#include <vulkan/vulkan_xcb.h>

#include <cstring>
#include <vector>
#include <algorithm>

namespace ultra::gfxvulkan {

static bool HasInstanceExtension(const char* name) {
  uint32_t count = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> props(count);
  if (count && vkEnumerateInstanceExtensionProperties(nullptr, &count, props.data()) != VK_SUCCESS)
    return false;
  for (const auto& p : props)
    if (std::strcmp(p.extensionName, name) == 0) return true;
  return false;
}

static bool HasDeviceExtension(VkPhysicalDevice phys, const char* name) {
  uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> props(count);
  if (count &&
      vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, props.data()) != VK_SUCCESS)
    return false;
  for (const auto& p : props)
    if (std::strcmp(p.extensionName, name) == 0) return true;
  return false;
}

// ---------------------------------------------------------------- VulkanDevice

VulkanDevice::~VulkanDevice() {
  if (device_) vkDestroyDevice(device_, nullptr);
  if (instance_) vkDestroyInstance(instance_, nullptr);
}

std::unique_ptr<VulkanDevice> VulkanDevice::Create(bool require_surface_extensions,
                                                   bool prefer_lavapipe) {
  auto dev = std::unique_ptr<VulkanDevice>(new VulkanDevice());
  if (!dev->Init(require_surface_extensions, prefer_lavapipe)) return nullptr;
  return dev;
}

static uint32_t QueueFamilyFor(VkPhysicalDevice phys, uint32_t* family) {
  uint32_t count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, nullptr);
  std::vector<VkQueueFamilyProperties> props(count);
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, props.data());
  for (uint32_t i = 0; i < count; ++i)
    if (props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
      if (family) *family = i;
      return i;
    }
  return UINT32_MAX;
}

bool VulkanDevice::Init(bool require_surface_extensions, bool prefer_lavapipe) {
  std::vector<const char*> extensions;
  if (require_surface_extensions) {
    if (!HasInstanceExtension(VK_KHR_SURFACE_EXTENSION_NAME) ||
        !HasInstanceExtension(VK_KHR_XCB_SURFACE_EXTENSION_NAME)) {
      ULTRA_LOG_ERROR("gfxvulkan", "required surface extensions missing (VK_KHR_surface / VK_KHR_xcb_surface)");
      return false;
    }
    extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
    extensions.push_back(VK_KHR_XCB_SURFACE_EXTENSION_NAME);
  }
  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "Ultra Framework";
  app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
  app.pEngineName = "UltraGFX-VK";
  app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
  app.apiVersion = VK_API_VERSION_1_1;

  VkInstanceCreateInfo inst_info{};
  inst_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  inst_info.pApplicationInfo = &app;
  inst_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
  inst_info.ppEnabledExtensionNames = extensions.data();
  VkResult rc = vkCreateInstance(&inst_info, nullptr, &instance_);
  if (rc != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkCreateInstance failed: %d", static_cast<int>(rc));
    instance_ = VK_NULL_HANDLE;
    return false;
  }

  uint32_t phys_count = 0;
  vkEnumeratePhysicalDevices(instance_, &phys_count, nullptr);
  if (phys_count == 0) {
    ULTRA_LOG_ERROR("gfxvulkan", "no Vulkan physical devices — is an ICD installed (e.g. lavapipe)?");
    return false;
  }
  std::vector<VkPhysicalDevice> physicals(phys_count);
  vkEnumeratePhysicalDevices(instance_, &phys_count, physicals.data());

  // احسب أفضلية: جهاز منفصل > مدمج > برمجي (lvp) — مع تفضيل lvp للحتمية عند الطلب
  int best_score = -1;
  VkPhysicalDevice best = VK_NULL_HANDLE;
  for (VkPhysicalDevice p : physicals) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(p, &props);
    uint32_t qf = UINT32_MAX;
    if (QueueFamilyFor(p, &qf) == UINT32_MAX) continue;             // لا طابور رسوميات → تخطّى
    if (require_surface_extensions && !HasDeviceExtension(p, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
      continue;
    const bool is_lvp = std::strstr(props.deviceName, "llvmpipe") || std::strstr(props.deviceName, "lvp");
    int score = 10;
    switch (props.deviceType) {
      case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: score = 100; break;
      case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: score = 50; break;
      case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: score = 40; break;
      case VK_PHYSICAL_DEVICE_TYPE_CPU: score = 25; break;
      default: score = 10; break;
    }
    if (is_lvp) {
      info_.lavapipe = true;
      if (prefer_lavapipe) score += 1000;
    }
    if (score > best_score) { best_score = score; best = p; }
  }
  if (best == VK_NULL_HANDLE) {
    ULTRA_LOG_ERROR("gfxvulkan", "no usable Vulkan device (graphics queue + swapchain ext required)");
    return false;
  }
  physical_ = best;
  VkPhysicalDeviceProperties props{};
  vkGetPhysicalDeviceProperties(physical_, &props);
  info_.device_name = props.deviceName;
  info_.api_version = props.apiVersion;
  info_.vendor_id = props.vendorID;
  info_.device_id = props.deviceID;
  info_.type = props.deviceType;
  uint32_t qf = UINT32_MAX;
  QueueFamilyFor(physical_, &qf);
  info_.graphics_queue_family = qf;
  const bool is_lvp = std::strstr(props.deviceName, "llvmpipe") || std::strstr(props.deviceName, "lvp");
  info_.lavapipe = is_lvp;

  float priority = 1.0f;
  VkDeviceQueueCreateInfo qci{};
  qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  qci.queueFamilyIndex = qf;
  qci.queueCount = 1;
  qci.pQueuePriorities = &priority;

  std::vector<const char*> dev_exts;
  if (require_surface_extensions) dev_exts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

  VkDeviceCreateInfo dci{};
  dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = static_cast<uint32_t>(dev_exts.size());
  dci.ppEnabledExtensionNames = dev_exts.data();
  rc = vkCreateDevice(physical_, &dci, nullptr, &device_);
  if (rc != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkCreateDevice failed: %d", static_cast<int>(rc));
    device_ = VK_NULL_HANDLE;
    return false;
  }
  vkGetDeviceQueue(device_, qf, 0, &queue_);
  ULTRA_LOG_INFO("gfxvulkan",
                 "device: '%s' api=%u.%u.%u vendor=0x%04x type=%d lavapipe=%s queue_family=%u",
                 info_.device_name.c_str(), VK_API_VERSION_MAJOR(info_.api_version),
                 VK_API_VERSION_MINOR(info_.api_version), VK_API_VERSION_PATCH(info_.api_version),
                 info_.vendor_id, static_cast<int>(info_.type), info_.lavapipe ? "yes" : "no", qf);
  return true;
}

// ---------------------------------------------------------------- pipeline مشتركة

static VkRenderPass CreateTriangleRenderPass(VkDevice device, VkFormat color_format,
                                             VkImageLayout final_layout) {
  VkAttachmentDescription color{};
  color.format = color_format;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = final_layout;

  VkAttachmentReference ref{};
  ref.attachment = 0;
  ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &ref;

  VkSubpassDependency dep{};
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.srcAccessMask = 0;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

  VkRenderPassCreateInfo rpi{};
  rpi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  rpi.attachmentCount = 1;
  rpi.pAttachments = &color;
  rpi.subpassCount = 1;
  rpi.pSubpasses = &subpass;
  rpi.dependencyCount = 1;
  rpi.pDependencies = &dep;

  VkRenderPass render_pass = VK_NULL_HANDLE;
  if (vkCreateRenderPass(device, &rpi, nullptr, &render_pass) != VK_SUCCESS) return VK_NULL_HANDLE;
  return render_pass;
}

static VkPipeline CreateTrianglePipeline(VkDevice device, VkRenderPass render_pass,
                                         VkPipelineLayout* out_layout) {
  VkShaderModuleCreateInfo smci{};
  smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  smci.codeSize = kTriangleVertSpvSize;
  smci.pCode = kTriangleVertSpv;
  VkShaderModule vert = VK_NULL_HANDLE;
  if (vkCreateShaderModule(device, &smci, nullptr, &vert) != VK_SUCCESS) return VK_NULL_HANDLE;
  smci.codeSize = kTriangleFragSpvSize;
  smci.pCode = kTriangleFragSpv;
  VkShaderModule frag = VK_NULL_HANDLE;
  if (vkCreateShaderModule(device, &smci, nullptr, &frag) != VK_SUCCESS) {
    vkDestroyShaderModule(device, vert, nullptr);
    return VK_NULL_HANDLE;
  }

  VkPushConstantRange range{};
  range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  range.offset = 0;
  range.size = sizeof(float);

  VkPipelineLayoutCreateInfo plci{};
  plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  plci.pushConstantRangeCount = 1;
  plci.pPushConstantRanges = &range;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  if (vkCreatePipelineLayout(device, &plci, nullptr, &layout) != VK_SUCCESS) {
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    return VK_NULL_HANDLE;
  }

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vert;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = frag;
  stages[1].pName = "main";

  VkPipelineVertexInputStateCreateInfo vi{};
  vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  VkPipelineInputAssemblyStateCreateInfo ia{};
  ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo vp{};
  vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  vp.viewportCount = 1;
  vp.scissorCount = 1;  // state ديناميكي

  VkPipelineRasterizationStateCreateInfo rs{};
  rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo ms{};
  ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineColorBlendAttachmentState blend_att{};
  blend_att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                             VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo cb{};
  cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  cb.attachmentCount = 1;
  cb.pAttachments = &blend_att;

  VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dyn_ci{};
  dyn_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dyn_ci.dynamicStateCount = 2;
  dyn_ci.pDynamicStates = dyn;

  VkGraphicsPipelineCreateInfo gpci{};
  gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  gpci.stageCount = 2;
  gpci.pStages = stages;
  gpci.pVertexInputState = &vi;
  gpci.pInputAssemblyState = &ia;
  gpci.pViewportState = &vp;
  gpci.pRasterizationState = &rs;
  gpci.pMultisampleState = &ms;
  gpci.pColorBlendState = &cb;
  gpci.pDynamicState = &dyn_ci;
  gpci.layout = layout;
  gpci.renderPass = render_pass;
  gpci.subpass = 0;

  VkPipeline pipeline = VK_NULL_HANDLE;
  const VkResult rc = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &pipeline);
  vkDestroyShaderModule(device, vert, nullptr);
  vkDestroyShaderModule(device, frag, nullptr);
  if (rc != VK_SUCCESS) {
    vkDestroyPipelineLayout(device, layout, nullptr);
    return VK_NULL_HANDLE;
  }
  if (out_layout) *out_layout = layout;
  return pipeline;
}

static uint32_t FindMemoryType(VkPhysicalDevice phys, uint32_t type_bits, VkMemoryPropertyFlags want) {
  VkPhysicalDeviceMemoryProperties mem{};
  vkGetPhysicalDeviceMemoryProperties(phys, &mem);
  for (uint32_t i = 0; i < mem.memoryTypeCount; ++i)
    if ((type_bits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
  return UINT32_MAX;
}

static void RecordTriangleCommands(VkCommandBuffer cmd, VkRenderPass render_pass,
                                   VkFramebuffer framebuffer, VkPipelineLayout layout,
                                   VkPipeline pipeline, uint32_t width, uint32_t height,
                                   float angle) {
  VkCommandBufferBeginInfo bi{};
  bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);

  VkClearValue clear{};
  clear.color.float32[0] = 0.055f;
  clear.color.float32[1] = 0.08f;
  clear.color.float32[2] = 0.17f;
  clear.color.float32[3] = 1.0f;

  VkRenderPassBeginInfo rpi{};
  rpi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  rpi.renderPass = render_pass;
  rpi.framebuffer = framebuffer;
  rpi.renderArea.offset = {0, 0};
  rpi.renderArea.extent = {width, height};
  rpi.clearValueCount = 1;
  rpi.pClearValues = &clear;
  vkCmdBeginRenderPass(cmd, &rpi, VK_SUBPASS_CONTENTS_INLINE);

  VkViewport viewport{};
  viewport.x = 0.0f;
  viewport.y = 0.0f;
  viewport.width = static_cast<float>(width);
  viewport.height = static_cast<float>(height);
  viewport.minDepth = 0.0f;
  viewport.maxDepth = 1.0f;
  vkCmdSetViewport(cmd, 0, 1, &viewport);
  VkRect2D scissor{{0, 0}, {width, height}};
  vkCmdSetScissor(cmd, 0, 1, &scissor);

  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
  vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float), &angle);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRenderPass(cmd);
}

// ---------------------------------------------------------------- Offscreen

VulkanOffscreenRenderer::~VulkanOffscreenRenderer() {
  if (!dev_) return;
  VkDevice d = dev_->Device();
  if (fence_) vkDestroyFence(d, fence_, nullptr);
  if (command_buffer_) vkFreeCommandBuffers(d, command_pool_, 1, &command_buffer_);
  if (command_pool_) vkDestroyCommandPool(d, command_pool_, nullptr);
  if (readback_buffer_) vkDestroyBuffer(d, readback_buffer_, nullptr);
  if (readback_memory_) vkFreeMemory(d, readback_memory_, nullptr);
  if (pipeline_) vkDestroyPipeline(d, pipeline_, nullptr);
  if (pipeline_layout_) vkDestroyPipelineLayout(d, pipeline_layout_, nullptr);
  if (framebuffer_) vkDestroyFramebuffer(d, framebuffer_, nullptr);
  if (render_pass_) vkDestroyRenderPass(d, render_pass_, nullptr);
  if (image_view_) vkDestroyImageView(d, image_view_, nullptr);
  if (image_) vkDestroyImage(d, image_, nullptr);
  if (image_memory_) vkFreeMemory(d, image_memory_, nullptr);
}

std::unique_ptr<VulkanOffscreenRenderer> VulkanOffscreenRenderer::Create(VulkanDevice* device,
                                                                         uint32_t width,
                                                                         uint32_t height) {
  auto r = std::unique_ptr<VulkanOffscreenRenderer>(new VulkanOffscreenRenderer());
  if (!r->Init(device, width, height)) return nullptr;
  return r;
}

bool VulkanOffscreenRenderer::Init(VulkanDevice* device, uint32_t width, uint32_t height) {
  if (!device || width == 0 || height == 0 || width > 4096 || height > 4096) return false;
  dev_ = device;
  width_ = width;
  height_ = height;
  if (!CreateRenderTarget()) return false;
  if (!CreatePipeline()) return false;

  VkDevice d = dev_->Device();
  VkCommandPoolCreateInfo cpci{};
  cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cpci.queueFamilyIndex = dev_->Info().graphics_queue_family;
  if (vkCreateCommandPool(d, &cpci, nullptr, &command_pool_) != VK_SUCCESS) return false;
  VkCommandBufferAllocateInfo cbai{};
  cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cbai.commandPool = command_pool_;
  cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cbai.commandBufferCount = 1;
  if (vkAllocateCommandBuffers(d, &cbai, &command_buffer_) != VK_SUCCESS) return false;

  VkBufferCreateInfo bci{};
  bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  bci.size = static_cast<VkDeviceSize>(width_) * height_ * 4;
  bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (vkCreateBuffer(d, &bci, nullptr, &readback_buffer_) != VK_SUCCESS) return false;
  VkMemoryRequirements req{};
  vkGetBufferMemoryRequirements(d, readback_buffer_, &req);
  const uint32_t mt = FindMemoryType(dev_->Physical(), req.memoryTypeBits,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (mt == UINT32_MAX) { ULTRA_LOG_ERROR("gfxvulkan", "no host-visible memory type"); return false; }
  VkMemoryAllocateInfo mai{};
  mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = mt;
  if (vkAllocateMemory(d, &mai, nullptr, &readback_memory_) != VK_SUCCESS) return false;
  vkBindBufferMemory(d, readback_buffer_, readback_memory_, 0);

  VkFenceCreateInfo fci{};
  fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  if (vkCreateFence(d, &fci, nullptr, &fence_) != VK_SUCCESS) return false;
  return true;
}

bool VulkanOffscreenRenderer::CreateRenderTarget() {
  VkDevice d = dev_->Device();
  VkImageCreateInfo ici{};
  ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  ici.imageType = VK_IMAGE_TYPE_2D;
  ici.format = VK_FORMAT_R8G8B8A8_UNORM;
  ici.extent = {width_, height_, 1};
  ici.mipLevels = 1;
  ici.arrayLayers = 1;
  ici.samples = VK_SAMPLE_COUNT_1_BIT;
  ici.tiling = VK_IMAGE_TILING_OPTIMAL;
  ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(d, &ici, nullptr, &image_) != VK_SUCCESS) return false;
  VkMemoryRequirements req{};
  vkGetImageMemoryRequirements(d, image_, &req);
  const uint32_t mt = FindMemoryType(dev_->Physical(), req.memoryTypeBits,
                                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (mt == UINT32_MAX) { ULTRA_LOG_ERROR("gfxvulkan", "no device-local memory type"); return false; }
  VkMemoryAllocateInfo mai{};
  mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = mt;
  if (vkAllocateMemory(d, &mai, nullptr, &image_memory_) != VK_SUCCESS) return false;
  vkBindImageMemory(d, image_, image_memory_, 0);

  VkImageViewCreateInfo ivci{};
  ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  ivci.image = image_;
  ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
  ivci.format = VK_FORMAT_R8G8B8A8_UNORM;
  ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  if (vkCreateImageView(d, &ivci, nullptr, &image_view_) != VK_SUCCESS) return false;

  render_pass_ = CreateTriangleRenderPass(d, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  if (render_pass_ == VK_NULL_HANDLE) return false;
  VkFramebufferCreateInfo fbci{};
  fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
  fbci.renderPass = render_pass_;
  fbci.attachmentCount = 1;
  fbci.pAttachments = &image_view_;
  fbci.width = width_;
  fbci.height = height_;
  fbci.layers = 1;
  return vkCreateFramebuffer(d, &fbci, nullptr, &framebuffer_) == VK_SUCCESS;
}

bool VulkanOffscreenRenderer::CreatePipeline() {
  pipeline_ = CreateTrianglePipeline(dev_->Device(), render_pass_, &pipeline_layout_);
  return pipeline_ != VK_NULL_HANDLE;
}

bool VulkanOffscreenRenderer::RenderFrame(float angle_radians) {
  if (!dev_) return false;
  VkDevice d = dev_->Device();
  vkResetCommandBuffer(command_buffer_, 0);
  RecordTriangleCommands(command_buffer_, render_pass_, framebuffer_, pipeline_layout_, pipeline_,
                         width_, height_, angle_radians);
  // حاجز ذاكرة صريح: إتاحة كتابة attachment لمرحلة النسخ
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image_;
  barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
  // نسخ الصورة إلى مخزن host-visible داخل نفس command buffer
  VkBufferImageCopy region{};
  region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  region.imageExtent = {width_, height_, 1};
  vkCmdCopyImageToBuffer(command_buffer_, image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         readback_buffer_, 1, &region);
  if (vkEndCommandBuffer(command_buffer_) != VK_SUCCESS) return false;

  vkResetFences(d, 1, &fence_);
  VkSubmitInfo si{};
  si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &command_buffer_;
  if (vkQueueSubmit(dev_->Queue(), 1, &si, fence_) != VK_SUCCESS) return false;
  const VkResult wrc = vkWaitForFences(d, 1, &fence_, VK_TRUE, UINT64_MAX);
  if (wrc != VK_SUCCESS) { ULTRA_LOG_ERROR("gfxvulkan", "fence wait failed: %d", wrc); return false; }
  return true;
}

bool VulkanOffscreenRenderer::ReadbackRGBA8(std::vector<uint8_t>* out_rgba8) {
  if (!out_rgba8 || !dev_) return false;
  const VkDeviceSize size = static_cast<VkDeviceSize>(width_) * height_ * 4;
  void* mapped = nullptr;
  if (vkMapMemory(dev_->Device(), readback_memory_, 0, size, 0, &mapped) != VK_SUCCESS) return false;
  out_rgba8->assign(static_cast<const uint8_t*>(mapped),
                    static_cast<const uint8_t*>(mapped) + size);
  vkUnmapMemory(dev_->Device(), readback_memory_);
  return true;
}

// ---------------------------------------------------------------- Swapchain

VulkanSwapchainRenderer::~VulkanSwapchainRenderer() {
  if (!dev_) return;
  VkDevice d = dev_->Device();
  vkDeviceWaitIdle(d);
  DestroySwapchain();
  if (image_available_) vkDestroySemaphore(d, image_available_, nullptr);
  if (render_finished_) vkDestroySemaphore(d, render_finished_, nullptr);
  if (fence_) vkDestroyFence(d, fence_, nullptr);
  if (command_buffers_.size()) vkFreeCommandBuffers(d, command_pool_,
                                                    static_cast<uint32_t>(command_buffers_.size()),
                                                    command_buffers_.data());
  if (command_pool_) vkDestroyCommandPool(d, command_pool_, nullptr);
  if (pipeline_) vkDestroyPipeline(d, pipeline_, nullptr);
  if (pipeline_layout_) vkDestroyPipelineLayout(d, pipeline_layout_, nullptr);
  if (render_pass_) vkDestroyRenderPass(d, render_pass_, nullptr);
  if (surface_) vkDestroySurfaceKHR(dev_->Instance(), surface_, nullptr);
}

std::unique_ptr<VulkanSwapchainRenderer> VulkanSwapchainRenderer::Create(VulkanDevice* device,
                                                                         xcb_connection_t* connection,
                                                                         uint32_t window_xid,
                                                                         uint32_t width,
                                                                         uint32_t height) {
  auto r = std::unique_ptr<VulkanSwapchainRenderer>(new VulkanSwapchainRenderer());
  if (!r->Init(device, connection, window_xid, width, height)) return nullptr;
  return r;
}

bool VulkanSwapchainRenderer::Init(VulkanDevice* device, xcb_connection_t* connection,
                                   uint32_t window_xid, uint32_t width, uint32_t height) {
  if (!device || !connection || window_xid == 0 || width == 0 || height == 0) return false;
  dev_ = device;
  width_ = width;
  height_ = height;
  if (!CreateSurface(connection, window_xid)) return false;
  if (!CreateSwapchain(width, height)) return false;
  if (!CreateRenderPassAndPipeline()) return false;
  if (!CreateFramebuffers()) return false;

  VkDevice d = dev_->Device();
  VkCommandPoolCreateInfo cpci{};
  cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cpci.queueFamilyIndex = dev_->Info().graphics_queue_family;
  if (vkCreateCommandPool(d, &cpci, nullptr, &command_pool_) != VK_SUCCESS) return false;
  command_buffers_.resize(swapchain_images_.size());
  VkCommandBufferAllocateInfo cbai{};
  cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cbai.commandPool = command_pool_;
  cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cbai.commandBufferCount = static_cast<uint32_t>(command_buffers_.size());
  if (vkAllocateCommandBuffers(d, &cbai, command_buffers_.data()) != VK_SUCCESS) return false;

  VkSemaphoreCreateInfo sci{};
  sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  VkFenceCreateInfo fci{};
  fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  if (vkCreateSemaphore(d, &sci, nullptr, &image_available_) != VK_SUCCESS) return false;
  if (vkCreateSemaphore(d, &sci, nullptr, &render_finished_) != VK_SUCCESS) return false;
  if (vkCreateFence(d, &fci, nullptr, &fence_) != VK_SUCCESS) return false;
  return true;
}

bool VulkanSwapchainRenderer::CreateSurface(xcb_connection_t* connection, uint32_t window_xid) {
  VkXcbSurfaceCreateInfoKHR sci{};
  sci.sType = VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR;
  sci.connection = connection;
  sci.window = window_xid;
  const VkResult rc = vkCreateXcbSurfaceKHR(dev_->Instance(), &sci, nullptr, &surface_);
  if (rc != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkCreateXcbSurfaceKHR failed: %d", static_cast<int>(rc));
    return false;
  }
  // دعم العرض على هذا السطح؟
  VkBool32 present_ok = VK_FALSE;
  vkGetPhysicalDeviceSurfaceSupportKHR(dev_->Physical(), dev_->Info().graphics_queue_family,
                                       surface_, &present_ok);
  if (!present_ok) {
    ULTRA_LOG_ERROR("gfxvulkan", "graphics queue family cannot present to this surface");
    return false;
  }
  return true;
}

bool VulkanSwapchainRenderer::CreateSwapchain(uint32_t width, uint32_t height) {
  VkPhysicalDevice phys = dev_->Physical();
  VkSurfaceCapabilitiesKHR caps{};
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface_, &caps) != VK_SUCCESS) return false;

  uint32_t fmt_count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface_, &fmt_count, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(fmt_count);
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface_, &fmt_count, formats.data());
  VkSurfaceFormatKHR chosen = formats.empty()
                                  ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM,
                                                       VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}
                                  : formats[0];
  for (const auto& f : formats)
    if (f.format == VK_FORMAT_B8G8R8A8_UNORM &&
        f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
      chosen = f;
      break;
    }
  swapchain_format_ = chosen.format;

  uint32_t pm_count = 0;
  vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface_, &pm_count, nullptr);
  std::vector<VkPresentModeKHR> modes(pm_count);
  vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface_, &pm_count, modes.data());
  VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;  // مضمون + vsync
  for (VkPresentModeKHR m : modes)
    if (m == VK_PRESENT_MODE_MAILBOX_KHR) { present_mode = m; break; }

  VkExtent2D extent = caps.currentExtent;
  if (extent.width == UINT32_MAX) {  // غير محدد: استخدم أبعاد النافذة ضمن الحدود
    extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
  }
  swapchain_extent_ = extent;
  width_ = extent.width;
  height_ = extent.height;

  uint32_t image_count = caps.minImageCount + 1;
  if (caps.maxImageCount > 0) image_count = std::min(image_count, caps.maxImageCount);

  VkSwapchainCreateInfoKHR sci{};
  sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  sci.surface = surface_;
  sci.minImageCount = image_count;
  sci.imageFormat = chosen.format;
  sci.imageColorSpace = chosen.colorSpace;
  sci.imageExtent = extent;
  sci.imageArrayLayers = 1;
  sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  sci.preTransform = caps.currentTransform;
  sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  sci.presentMode = present_mode;
  sci.clipped = VK_TRUE;
  sci.oldSwapchain = VK_NULL_HANDLE;
  if (vkCreateSwapchainKHR(dev_->Device(), &sci, nullptr, &swapchain_) != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkCreateSwapchainKHR failed");
    return false;
  }
  uint32_t count = 0;
  vkGetSwapchainImagesKHR(dev_->Device(), swapchain_, &count, nullptr);
  swapchain_images_.resize(count);
  vkGetSwapchainImagesKHR(dev_->Device(), swapchain_, &count, swapchain_images_.data());
  ULTRA_LOG_INFO("gfxvulkan", "swapchain: %ux%u images=%u format=%d present_mode=%d", extent.width,
                 extent.height, count, static_cast<int>(swapchain_format_),
                 static_cast<int>(present_mode));
  return true;
}

void VulkanSwapchainRenderer::DestroySwapchain() {
  VkDevice d = dev_->Device();
  for (VkFramebuffer fb : swapchain_framebuffers_) vkDestroyFramebuffer(d, fb, nullptr);
  swapchain_framebuffers_.clear();
  for (VkImageView v : swapchain_image_views_) vkDestroyImageView(d, v, nullptr);
  swapchain_image_views_.clear();
  swapchain_images_.clear();
  if (swapchain_) vkDestroySwapchainKHR(d, swapchain_, nullptr);
  swapchain_ = VK_NULL_HANDLE;
}

bool VulkanSwapchainRenderer::CreateRenderPassAndPipeline() {
  render_pass_ = CreateTriangleRenderPass(dev_->Device(), swapchain_format_,
                                          VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
  if (render_pass_ == VK_NULL_HANDLE) return false;
  pipeline_ = CreateTrianglePipeline(dev_->Device(), render_pass_, &pipeline_layout_);
  return pipeline_ != VK_NULL_HANDLE;
}

bool VulkanSwapchainRenderer::CreateFramebuffers() {
  VkDevice d = dev_->Device();
  swapchain_image_views_.resize(swapchain_images_.size());
  swapchain_framebuffers_.resize(swapchain_images_.size());
  for (size_t i = 0; i < swapchain_images_.size(); ++i) {
    VkImageViewCreateInfo ivci{};
    ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivci.image = swapchain_images_[i];
    ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    ivci.format = swapchain_format_;
    ivci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(d, &ivci, nullptr, &swapchain_image_views_[i]) != VK_SUCCESS) return false;
    VkFramebufferCreateInfo fbci{};
    fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fbci.renderPass = render_pass_;
    fbci.attachmentCount = 1;
    fbci.pAttachments = &swapchain_image_views_[i];
    fbci.width = swapchain_extent_.width;
    fbci.height = swapchain_extent_.height;
    fbci.layers = 1;
    if (vkCreateFramebuffer(d, &fbci, nullptr, &swapchain_framebuffers_[i]) != VK_SUCCESS) return false;
  }
  return true;
}

bool VulkanSwapchainRenderer::Resize(uint32_t width, uint32_t height) {
  if (!dev_ || width == 0 || height == 0) return false;
  vkDeviceWaitIdle(dev_->Device());
  DestroySwapchain();
  if (command_buffers_.size()) {
    vkFreeCommandBuffers(dev_->Device(), command_pool_,
                         static_cast<uint32_t>(command_buffers_.size()), command_buffers_.data());
    command_buffers_.clear();
  }
  if (!CreateSwapchain(width, height)) return false;
  if (!CreateFramebuffers()) return false;
  command_buffers_.resize(swapchain_images_.size());
  VkCommandBufferAllocateInfo cbai{};
  cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cbai.commandPool = command_pool_;
  cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cbai.commandBufferCount = static_cast<uint32_t>(command_buffers_.size());
  return vkAllocateCommandBuffers(dev_->Device(), &cbai, command_buffers_.data()) == VK_SUCCESS;
}

bool VulkanSwapchainRenderer::RenderToSwapchainImage(uint32_t image_index, float angle_radians) {
  VkCommandBuffer cmd = command_buffers_[image_index];
  vkResetCommandBuffer(cmd, 0);
  RecordTriangleCommands(cmd, render_pass_, swapchain_framebuffers_[image_index], pipeline_layout_,
                         pipeline_, swapchain_extent_.width, swapchain_extent_.height, angle_radians);
  return vkEndCommandBuffer(cmd) == VK_SUCCESS;
}

bool VulkanSwapchainRenderer::RenderFrame(float angle_radians) {
  if (!dev_ || !swapchain_) return false;
  VkDevice d = dev_->Device();
  vkWaitForFences(d, 1, &fence_, VK_TRUE, UINT64_MAX);

  uint32_t image_index = 0;
  VkResult rc = vkAcquireNextImageKHR(d, swapchain_, UINT64_MAX, image_available_, VK_NULL_HANDLE,
                                      &image_index);
  if (rc == VK_ERROR_OUT_OF_DATE_KHR) return Resize(width_, height_);
  if (rc != VK_SUCCESS && rc != VK_SUBOPTIMAL_KHR) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkAcquireNextImageKHR failed: %d", static_cast<int>(rc));
    return false;
  }
  vkResetFences(d, 1, &fence_);

  if (!RenderToSwapchainImage(image_index, angle_radians)) return false;

  VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo si{};
  si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &image_available_;
  si.pWaitDstStageMask = &wait_stage;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &command_buffers_[image_index];
  si.signalSemaphoreCount = 1;
  si.pSignalSemaphores = &render_finished_;
  rc = vkQueueSubmit(dev_->Queue(), 1, &si, fence_);
  if (rc != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkQueueSubmit failed: %d", static_cast<int>(rc));
    return false;
  }

  VkPresentInfoKHR pi{};
  pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &render_finished_;
  pi.swapchainCount = 1;
  pi.pSwapchains = &swapchain_;
  pi.pImageIndices = &image_index;
  rc = vkQueuePresentKHR(dev_->Queue(), &pi);
  if (rc == VK_ERROR_OUT_OF_DATE_KHR || rc == VK_SUBOPTIMAL_KHR) return Resize(width_, height_);
  if (rc != VK_SUCCESS) {
    ULTRA_LOG_ERROR("gfxvulkan", "vkQueuePresentKHR failed: %d", static_cast<int>(rc));
    return false;
  }
  return true;
}

}  // namespace ultra::gfxvulkan
