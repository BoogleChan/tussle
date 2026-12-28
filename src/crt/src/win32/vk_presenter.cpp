// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "crt/vk_presenter.h"

namespace crt::vk {
namespace {

#define CRT_VK_INSTANCE_FNS(X)                                                                       \
  X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties)                 \
  X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) \
  X(vkGetDeviceProcAddr) X(vkCreateWin32SurfaceKHR) X(vkDestroySurfaceKHR)                            \
  X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)               \
  X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define CRT_VK_DEVICE_FNS(X)                                                                          \
  X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR)             \
  X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) X(vkCreateImageView)       \
  X(vkDestroyImageView) X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer)           \
  X(vkDestroyFramebuffer) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers)  \
  X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) X(vkCmdBeginRenderPass)       \
  X(vkCmdEndRenderPass) X(vkCmdClearAttachments) X(vkQueueSubmit) X(vkCreateFence) X(vkDestroyFence)  \
  X(vkWaitForFences) X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkDeviceWaitIdle)

#define CRT_VK_DECLARE(name) PFN_##name name = nullptr;

bool has_ext(const std::vector<VkExtensionProperties>& list, const char* name) {
  for (const auto& e : list)
    if (std::strcmp(e.extensionName, name) == 0) return true;
  return false;
}

std::string version_string(uint32_t v) {
  char b[32];
  std::snprintf(b, sizeof b, "%u.%u.%u", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
  return b;
}

const char* mode_name(VkPresentModeKHR m) {
  switch (m) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
    case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox (frames wait for vblank: frame delay cannot place the flip)";
    case VK_PRESENT_MODE_FIFO_KHR: return "fifo (vsync: frame delay cannot place the flip)";
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "fifo relaxed";
    default: return "other";
  }
}

}  // namespace

struct Presenter::Impl {
  // Loader and functions.
  HMODULE lib = nullptr;
  PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
  PFN_vkCreateInstance vkCreateInstance = nullptr;
  PFN_vkEnumerateInstanceExtensionProperties vkEnumerateInstanceExtensionProperties = nullptr;
  PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion = nullptr;
  CRT_VK_INSTANCE_FNS(CRT_VK_DECLARE)
  PFN_vkGetPhysicalDeviceProperties2 vkGetPhysicalDeviceProperties2 = nullptr;
  PFN_vkGetPhysicalDeviceProperties2KHR vkGetPhysicalDeviceProperties2KHR = nullptr;
  CRT_VK_DEVICE_FNS(CRT_VK_DECLARE)
  PFN_vkAcquireFullScreenExclusiveModeEXT vkAcquireFullScreenExclusiveModeEXT = nullptr;
  PFN_vkReleaseFullScreenExclusiveModeEXT vkReleaseFullScreenExclusiveModeEXT = nullptr;

  // Objects.
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  uint32_t queue_family = 0;
  VkQueue queue = VK_NULL_HANDLE;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent{};
  VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
  std::vector<VkImage> images;
  std::vector<VkImageView> views;
  std::vector<VkFramebuffer> framebuffers;
  VkRenderPass render_pass = VK_NULL_HANDLE;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkSemaphore acquired = VK_NULL_HANDLE;
  uint32_t image_index = 0;
  bool have_image = false;
  bool rendered = false;  // render() done, present() pending

  HWND hwnd = nullptr;
  HMONITOR hmonitor = nullptr;
  bool fse_enabled = false;
  bool id_props_khr = false;  // VkPhysicalDeviceIDProperties via VK_KHR_get_physical_device_properties2
  PresenterConfig cfg;
  PresenterInfo info;
  std::string* error = nullptr;
  std::string last_error;
  static constexpr uint64_t kWaitNs = 200ull * 1000 * 1000;  // 200 ms

  bool fail(const std::string& why) {
    if (error) *error = "vulkan: " + why;
    return false;
  }
  bool fail(const char* what, VkResult r) {
    char b[160];
    std::snprintf(b, sizeof b, "%s failed (VkResult %d)", what, static_cast<int>(r));
    return fail(std::string(b));
  }

  bool load() {
    lib = LoadLibraryW(L"vulkan-1.dll");
    if (!lib) return fail("vulkan-1.dll not found (no Vulkan driver installed?)");
    vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(lib, "vkGetInstanceProcAddr"));
    if (!vkGetInstanceProcAddr) return fail("vkGetInstanceProcAddr missing from vulkan-1.dll");
    vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vkGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    vkEnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceExtensionProperties"));
    vkEnumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));  // null on a 1.0 loader
    return vkCreateInstance && vkEnumerateInstanceExtensionProperties ? true : fail("loader functions missing");
  }

  bool create_instance() {
    uint32_t loader_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&loader_version);
    info.instance_api = loader_version;
    const bool core11 = loader_version >= VK_API_VERSION_1_1;

    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> avail(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, avail.data());
    if (!has_ext(avail, VK_KHR_SURFACE_EXTENSION_NAME) || !has_ext(avail, VK_KHR_WIN32_SURFACE_EXTENSION_NAME))
      return fail("the driver cannot present to a window (no VK_KHR_win32_surface)");

    std::vector<const char*> exts = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    // The adapter LUID needs Vulkan 1.1, or these two extensions on a 1.0 driver.
    if (!core11 && has_ext(avail, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME) &&
        has_ext(avail, VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME)) {
      exts.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
      exts.push_back(VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME);
      id_props_khr = true;
    }
    const bool caps2 = has_ext(avail, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
    if (cfg.exclusive_fullscreen && caps2) exts.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "slippi-crt-recomp";
    app.apiVersion = core11 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    if (VkResult r = vkCreateInstance(&ci, nullptr, &instance); r != VK_SUCCESS) return fail("vkCreateInstance", r);

#define CRT_VK_LOAD_INSTANCE(name) name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));
    CRT_VK_INSTANCE_FNS(CRT_VK_LOAD_INSTANCE)
#undef CRT_VK_LOAD_INSTANCE
    if (core11)
      vkGetPhysicalDeviceProperties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
          vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2"));
    if (id_props_khr)
      vkGetPhysicalDeviceProperties2KHR = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2KHR>(
          vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2KHR"));
    if (!vkCreateWin32SurfaceKHR || !vkCreateDevice) return fail("instance functions missing");

    VkWin32SurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    si.hinstance = GetModuleHandleW(nullptr);
    si.hwnd = hwnd;
    if (VkResult r = vkCreateWin32SurfaceKHR(instance, &si, nullptr, &surface); r != VK_SUCCESS)
      return fail("vkCreateWin32SurfaceKHR", r);
    fse_enabled = cfg.exclusive_fullscreen && caps2;  // still needs the device extension
    return true;
  }

  // The GPU behind the CRT: by LUID when the driver reports it, else the first AMD GPU that can
  // present to the window, else any that can.
  bool pick_device(const win32::AdapterLuid& luid) {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devs(n);
    vkEnumeratePhysicalDevices(instance, &n, devs.data());
    VkPhysicalDevice by_luid = VK_NULL_HANDLE, by_vendor = VK_NULL_HANDLE, any = VK_NULL_HANDLE;
    uint32_t fam_luid = 0, fam_vendor = 0, fam_any = 0;
    for (VkPhysicalDevice d : devs) {
      VkPhysicalDeviceProperties p{};
      vkGetPhysicalDeviceProperties(d, &p);
      uint32_t qn = 0;
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
      std::vector<VkQueueFamilyProperties> q(qn);
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, q.data());
      int fam = -1;
      for (uint32_t i = 0; i < qn && fam < 0; ++i) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface, &present);
        if ((q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) fam = static_cast<int>(i);
      }
      if (fam < 0) continue;

      VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
      VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
      p2.pNext = &id;
      bool have_id = false;
      if (vkGetPhysicalDeviceProperties2 && p.apiVersion >= VK_API_VERSION_1_1) {
        vkGetPhysicalDeviceProperties2(d, &p2);
        have_id = true;
      } else if (vkGetPhysicalDeviceProperties2KHR) {
        vkGetPhysicalDeviceProperties2KHR(d, &p2);
        have_id = true;
      }
      if (have_id && id.deviceLUIDValid && win32::same_luid(luid, id.deviceLUID) && !by_luid) {
        by_luid = d;
        fam_luid = static_cast<uint32_t>(fam);
      }
      if (p.vendorID == 0x1002 && !by_vendor) {
        by_vendor = d;
        fam_vendor = static_cast<uint32_t>(fam);
      }
      if (!any) {
        any = d;
        fam_any = static_cast<uint32_t>(fam);
      }
    }
    if (by_luid) {
      phys = by_luid;
      queue_family = fam_luid;
      info.luid_matched = true;
    } else if (by_vendor) {
      phys = by_vendor;
      queue_family = fam_vendor;
      info.notes += "GPU picked by vendor (the driver did not report a matching LUID); ";
    } else if (any) {
      phys = any;
      queue_family = fam_any;
      info.notes += "GPU picked as the first that can present (no LUID match, no AMD GPU); ";
    } else {
      return fail("no GPU can present to the CRT's window");
    }
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(phys, &p);
    info.device_name = p.deviceName;
    info.device_api = p.apiVersion;
    info.driver_version = p.driverVersion;
    info.vendor_id = p.vendorID;
    return true;
  }

  bool create_device() {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> avail(n);
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, avail.data());
    if (!has_ext(avail, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) return fail("no VK_KHR_swapchain");
    std::vector<const char*> exts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    info.fse_supported = has_ext(avail, VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME);
    fse_enabled = fse_enabled && info.fse_supported;
    if (fse_enabled) exts.push_back(VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME);

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = queue_family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    di.ppEnabledExtensionNames = exts.data();
    if (VkResult r = vkCreateDevice(phys, &di, nullptr, &device); r != VK_SUCCESS) return fail("vkCreateDevice", r);

#define CRT_VK_LOAD_DEVICE(name) name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));
    CRT_VK_DEVICE_FNS(CRT_VK_LOAD_DEVICE)
#undef CRT_VK_LOAD_DEVICE
    if (fse_enabled) {
      vkAcquireFullScreenExclusiveModeEXT = reinterpret_cast<PFN_vkAcquireFullScreenExclusiveModeEXT>(
          vkGetDeviceProcAddr(device, "vkAcquireFullScreenExclusiveModeEXT"));
      vkReleaseFullScreenExclusiveModeEXT = reinterpret_cast<PFN_vkReleaseFullScreenExclusiveModeEXT>(
          vkGetDeviceProcAddr(device, "vkReleaseFullScreenExclusiveModeEXT"));
      if (!vkAcquireFullScreenExclusiveModeEXT) fse_enabled = false;
    }
    vkGetDeviceQueue(device, queue_family, 0, &queue);

    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = queue_family;
    if (VkResult r = vkCreateCommandPool(device, &pi, nullptr, &pool); r != VK_SUCCESS)
      return fail("vkCreateCommandPool", r);
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    if (VkResult r = vkAllocateCommandBuffers(device, &ai, &cmd); r != VK_SUCCESS)
      return fail("vkAllocateCommandBuffers", r);
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (VkResult r = vkCreateFence(device, &fi, nullptr, &fence); r != VK_SUCCESS) return fail("vkCreateFence", r);
    VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (VkResult r = vkCreateSemaphore(device, &semi, nullptr, &acquired); r != VK_SUCCESS)
      return fail("vkCreateSemaphore", r);
    return true;
  }

  bool create_swapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps);
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &n, formats.data());
    if (formats.empty()) return fail("the surface reports no formats");
    VkSurfaceFormatKHR fmt = formats[0];
    for (const auto& f : formats)
      if (f.format == VK_FORMAT_B8G8R8A8_UNORM) fmt = f;
    if (fmt.format == VK_FORMAT_UNDEFINED) fmt.format = VK_FORMAT_B8G8R8A8_UNORM;

    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &n, modes.data());
    auto offered = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
    if (offered(VK_PRESENT_MODE_IMMEDIATE_KHR)) mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    else if (!cfg.allow_fallback_modes) return fail("the driver offers no Immediate present mode");
    else if (offered(VK_PRESENT_MODE_MAILBOX_KHR)) mode = VK_PRESENT_MODE_MAILBOX_KHR;
    else mode = VK_PRESENT_MODE_FIFO_KHR;
    info.present_mode = mode_name(mode);

    extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {
      RECT rc{};
      GetClientRect(hwnd, &rc);
      extent.width = static_cast<uint32_t>(rc.right - rc.left);
      extent.height = static_cast<uint32_t>(rc.bottom - rc.top);
    }
    uint32_t count = std::max(caps.minImageCount, 2u) + 1;
    if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);

    VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    VkSurfaceFullScreenExclusiveInfoEXT fse{VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT};
    VkSurfaceFullScreenExclusiveWin32InfoEXT fse_win{VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_WIN32_INFO_EXT};
    if (fse_enabled) {
      fse.fullScreenExclusive = VK_FULL_SCREEN_EXCLUSIVE_APPLICATION_CONTROLLED_EXT;
      fse.pNext = &fse_win;
      fse_win.hmonitor = hmonitor;
      sc.pNext = &fse;
    }
    sc.surface = surface;
    sc.minImageCount = count;
    sc.imageFormat = fmt.format;
    sc.imageColorSpace = fmt.colorSpace;
    sc.imageExtent = extent;
    sc.imageArrayLayers = 1;
    sc.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    sc.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sc.preTransform = caps.currentTransform;
    sc.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : static_cast<VkCompositeAlphaFlagBitsKHR>(caps.supportedCompositeAlpha &
                                                                       (~caps.supportedCompositeAlpha + 1));
    sc.presentMode = mode;
    sc.clipped = VK_TRUE;
    sc.oldSwapchain = swapchain;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(device, &sc, nullptr, &created);
    destroy_swapchain_objects();
    if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
    swapchain = created;
    if (r != VK_SUCCESS) return fail("vkCreateSwapchainKHR", r);

    if (format != fmt.format && render_pass) {
      vkDestroyRenderPass(device, render_pass, nullptr);
      render_pass = VK_NULL_HANDLE;
    }
    format = fmt.format;
    if (!render_pass && !create_render_pass()) return false;

    vkGetSwapchainImagesKHR(device, swapchain, &n, nullptr);
    images.resize(n);
    vkGetSwapchainImagesKHR(device, swapchain, &n, images.data());
    for (VkImage img : images) {
      VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      vi.image = img;
      vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
      vi.format = format;
      vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      VkImageView view = VK_NULL_HANDLE;
      if (VkResult rv = vkCreateImageView(device, &vi, nullptr, &view); rv != VK_SUCCESS)
        return fail("vkCreateImageView", rv);
      views.push_back(view);
      VkFramebufferCreateInfo fbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
      fbi.renderPass = render_pass;
      fbi.attachmentCount = 1;
      fbi.pAttachments = &view;
      fbi.width = extent.width;
      fbi.height = extent.height;
      fbi.layers = 1;
      VkFramebuffer fb = VK_NULL_HANDLE;
      if (VkResult rf = vkCreateFramebuffer(device, &fbi, nullptr, &fb); rf != VK_SUCCESS)
        return fail("vkCreateFramebuffer", rf);
      framebuffers.push_back(fb);
    }
    info.images = static_cast<uint32_t>(images.size());
    info.width = static_cast<int>(extent.width);
    info.height = static_cast<int>(extent.height);

    info.fse_acquired = false;
    if (fse_enabled) {
      const VkResult ra = vkAcquireFullScreenExclusiveModeEXT(device, swapchain);
      info.fse_acquired = ra == VK_SUCCESS;
      if (!info.fse_acquired) {
        char b[96];
        std::snprintf(b, sizeof b, "exclusive fullscreen refused (VkResult %d); ", static_cast<int>(ra));
        info.notes += b;
      }
    }
    have_image = false;
    return acquire_next();
  }

  bool create_render_pass() {
    VkAttachmentDescription a{};
    a.format = format;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ri.attachmentCount = 1;
    ri.pAttachments = &a;
    ri.subpassCount = 1;
    ri.pSubpasses = &sub;
    ri.dependencyCount = 1;
    ri.pDependencies = &dep;
    if (VkResult r = vkCreateRenderPass(device, &ri, nullptr, &render_pass); r != VK_SUCCESS)
      return fail("vkCreateRenderPass", r);
    return true;
  }

  void destroy_swapchain_objects() {
    for (VkFramebuffer fb : framebuffers) vkDestroyFramebuffer(device, fb, nullptr);
    for (VkImageView v : views) vkDestroyImageView(device, v, nullptr);
    framebuffers.clear();
    views.clear();
    images.clear();
  }

  bool acquire_next() {
    // Bounded: a driver that never hands an image back must show up as an error, not a hang.
    const VkResult r = vkAcquireNextImageKHR(device, swapchain, kWaitNs, acquired, VK_NULL_HANDLE, &image_index);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
      have_image = true;
      return true;
    }
    if (r == VK_TIMEOUT || r == VK_NOT_READY) {
      ++info.timeouts;
      last_error = "vkAcquireNextImageKHR timed out: the driver is not handing swapchain images back";
      return false;
    }
    last_error = "vkAcquireNextImageKHR failed (VkResult " + std::to_string(static_cast<int>(r)) + ")";
    return fail("vkAcquireNextImageKHR", r);
  }

  bool recreate() {
    vkDeviceWaitIdle(device);
    // The acquire semaphore may be signalled for an image we never used: start it over.
    vkDestroySemaphore(device, acquired, nullptr);
    VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(device, &semi, nullptr, &acquired);
    return create_swapchain();
  }

  void destroy() {
    if (device) {
      vkDeviceWaitIdle(device);
      if (info.fse_acquired && vkReleaseFullScreenExclusiveModeEXT) vkReleaseFullScreenExclusiveModeEXT(device, swapchain);
      destroy_swapchain_objects();
      if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
      if (render_pass) vkDestroyRenderPass(device, render_pass, nullptr);
      if (acquired) vkDestroySemaphore(device, acquired, nullptr);
      if (fence) vkDestroyFence(device, fence, nullptr);
      if (pool) vkDestroyCommandPool(device, pool, nullptr);
      vkDestroyDevice(device, nullptr);
    }
    if (instance) {
      if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
      vkDestroyInstance(instance, nullptr);
    }
    if (lib) FreeLibrary(lib);
    *this = Impl{};
  }
};

std::string PresenterInfo::describe() const {
  char b[512];
  std::snprintf(b, sizeof b,
                "Vulkan: %s (vendor 0x%04x, driver 0x%08x) | loader %s, device %s | GPU %s | present %s | "
                "%dx%d, %u images | exclusive fullscreen: %s%s%s",
                device_name.c_str(), vendor_id, driver_version, version_string(instance_api).c_str(),
                version_string(device_api).c_str(), luid_matched ? "matched by LUID" : "NOT matched by LUID",
                present_mode.c_str(), width, height, images,
                fse_acquired ? "acquired" : fse_supported ? "offered, not acquired" : "not offered by the driver",
                notes.empty() ? "" : " | ", notes.c_str());
  return b;
}

Presenter::~Presenter() { shutdown(); }

bool Presenter::init(void* hwnd, void* hmonitor, const win32::AdapterLuid& luid, const PresenterConfig& cfg,
                     std::string* error) {
  shutdown();
  m_ = new Impl();
  m_->hwnd = static_cast<HWND>(hwnd);
  m_->hmonitor = static_cast<HMONITOR>(hmonitor);
  m_->cfg = cfg;
  m_->error = error;
  const bool ok = m_->load() && m_->create_instance() && m_->pick_device(luid) && m_->create_device() &&
                  m_->create_swapchain();
  m_->error = nullptr;
  if (!ok && error && error->empty()) *error = "vulkan: " + m_->last_error;
  if (!ok) shutdown();
  return ok;
}

void Presenter::shutdown() {
  if (!m_) return;
  m_->destroy();
  delete m_;
  m_ = nullptr;
}

const std::string& Presenter::last_error() const {
  static const std::string none;
  return m_ ? m_->last_error : none;
}

const PresenterInfo& Presenter::info() const {
  static const PresenterInfo none;
  return m_ ? m_->info : none;
}

bool Presenter::render(const float bg[3], const Rect* rects, int count, Clock& clock, FrameTiming* timing) {
  if (!m_ || (!m_->have_image && !m_->acquire_next())) return false;
  Impl& v = *m_;
  const double t0 = clock.now();

  v.vkResetFences(v.device, 1, &v.fence);
  v.vkResetCommandBuffer(v.cmd, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  v.vkBeginCommandBuffer(v.cmd, &bi);
  VkClearValue clear{};
  clear.color.float32[0] = bg[0];
  clear.color.float32[1] = bg[1];
  clear.color.float32[2] = bg[2];
  clear.color.float32[3] = 1.0f;
  VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rp.renderPass = v.render_pass;
  rp.framebuffer = v.framebuffers[v.image_index];
  rp.renderArea.extent = v.extent;
  rp.clearValueCount = 1;
  rp.pClearValues = &clear;
  v.vkCmdBeginRenderPass(v.cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
  const int W = static_cast<int>(v.extent.width), H = static_cast<int>(v.extent.height);
  for (int i = 0; i < count; ++i) {
    const int x0 = std::max(0, rects[i].x), y0 = std::max(0, rects[i].y);
    const int x1 = std::min(W, rects[i].x + rects[i].w), y1 = std::min(H, rects[i].y + rects[i].h);
    if (x1 <= x0 || y1 <= y0) continue;
    VkClearAttachment att{};
    att.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    att.colorAttachment = 0;
    att.clearValue.color.float32[0] = rects[i].r;
    att.clearValue.color.float32[1] = rects[i].g;
    att.clearValue.color.float32[2] = rects[i].b;
    att.clearValue.color.float32[3] = 1.0f;
    VkClearRect cr{};
    cr.rect.offset = {x0, y0};
    cr.rect.extent = {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)};
    cr.baseArrayLayer = 0;
    cr.layerCount = 1;
    v.vkCmdClearAttachments(v.cmd, 1, &att, 1, &cr);
  }
  v.vkCmdEndRenderPass(v.cmd);
  v.vkEndCommandBuffer(v.cmd);

  const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &v.acquired;
  si.pWaitDstStageMask = &wait_stage;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &v.cmd;
  VkResult r = v.vkQueueSubmit(v.queue, 1, &si, v.fence);
  const double t1 = clock.now();
  if (r == VK_SUCCESS) r = v.vkWaitForFences(v.device, 1, &v.fence, VK_TRUE, Impl::kWaitNs);
  const double t2 = clock.now();
  if (r == VK_TIMEOUT) {
    ++v.info.timeouts;
    v.last_error = "the GPU did not finish a frame within 200 ms (vkWaitForFences)";
    v.vkDeviceWaitIdle(v.device);  // do not reuse the command buffer while it may still run
  } else if (r != VK_SUCCESS) {
    v.last_error = "submit / fence wait failed (VkResult " + std::to_string(static_cast<int>(r)) + ")";
  }
  if (timing) {
    timing->record_s = t1 - t0;
    timing->gpu_wait_s = t2 - t1;
    timing->ok = r == VK_SUCCESS;
  }
  v.rendered = r == VK_SUCCESS;
  return v.rendered;
}

bool Presenter::present(Clock& clock, FrameTiming* timing) {
  if (!m_ || !m_->rendered) return false;
  Impl& v = *m_;
  // The frame is finished on the GPU: with Immediate present this call is the flip.
  VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.swapchainCount = 1;
  pi.pSwapchains = &v.swapchain;
  pi.pImageIndices = &v.image_index;
  const double t0 = clock.now();
  const VkResult r = v.vkQueuePresentKHR(v.queue, &pi);
  const double t1 = clock.now();
  v.have_image = false;
  v.rendered = false;
  const bool ok = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
  if (!ok) v.last_error = "vkQueuePresentKHR failed (VkResult " + std::to_string(static_cast<int>(r)) + ")";
  if (timing) {
    timing->present_s = t1 - t0;
    timing->ok = timing->ok && ok;
  }
  // Get the next image now, outside the timed part of the next frame.
  if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT) {
    if (!v.recreate()) return false;
  } else if (ok) {
    v.acquire_next();
  }
  if (timing) timing->acquire_s = clock.now() - t1;
  return ok;
}

}  // namespace crt::vk

#endif  // _WIN32
