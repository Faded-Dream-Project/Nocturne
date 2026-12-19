#include <vulkan/vulkan.h>
#include "device.h"
#include <stdlib.h>

// Acquire semaphores follow frames in flight. Present semaphores follow images,
// since a presentation engine may still be using an older submission.
typedef struct
{
    VkImage image;
    VkImageView view;
    VkSemaphore done;
} SurfaceImage;
static struct
{
    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice gpu;
    VkDevice device;
    VkQueue queue;
    VkSwapchainKHR swap;
    VkExtent2D extent;
    VkSemaphore ready[SG_NUM_INFLIGHT_FRAMES + 1];
    SurfaceImage *images;
    uint32_t count, index, slot;
    bool stale, vsync;
} vk;

static bool select_device(VkPhysicalDevice gpu, sg_environment *env)
{
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    if (props.apiVersion < VK_API_VERSION_1_3)
        return false;
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, NULL);
    VkQueueFamilyProperties *queues = calloc(count, sizeof(*queues));
    if (!queues)
        return false;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues);
    uint32_t family = 0;
    for (; family < count; family++)
    {
        VkBool32 supported = 0;
        if ((queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
            vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, vk.surface, &supported) == VK_SUCCESS &&
            supported)
            break;
    }
    free(queues);
    if (family == count)
        return false;
    const float priority = 1;
    VkDeviceQueueCreateInfo queue = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                     .queueFamilyIndex = family,
                                     .queueCount = 1,
                                     .pQueuePriorities = &priority};
    VkPhysicalDeviceDescriptorBufferFeaturesEXT descriptor = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT,
        .descriptorBuffer = VK_TRUE};
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT dynamic = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT,
        .pNext = &descriptor,
        .extendedDynamicState = VK_TRUE};
    VkPhysicalDeviceVulkan12Features v12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
                                            .pNext = &dynamic,
                                            .bufferDeviceAddress = VK_TRUE};
    VkPhysicalDeviceVulkan13Features v13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
                                            .pNext = &v12,
                                            .dynamicRendering = VK_TRUE,
                                            .synchronization2 = VK_TRUE};
    VkPhysicalDeviceFeatures available;
    vkGetPhysicalDeviceFeatures(gpu, &available);
    VkPhysicalDeviceFeatures features = {.samplerAnisotropy = VK_TRUE,
                                         .fragmentStoresAndAtomics = VK_TRUE,
                                         .dualSrcBlend = VK_TRUE,
                                         .textureCompressionBC = available.textureCompressionBC,
                                         .textureCompressionETC2 = available.textureCompressionETC2,
                                         .textureCompressionASTC_LDR = available.textureCompressionASTC_LDR};
    const char *extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME};
    VkDeviceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                               .pNext = &v13,
                               .pEnabledFeatures = &features,
                               .queueCreateInfoCount = 1,
                               .pQueueCreateInfos = &queue,
                               .enabledExtensionCount = 2,
                               .ppEnabledExtensionNames = extensions};
    if (vkCreateDevice(gpu, &info, NULL, &vk.device) != VK_SUCCESS)
        return false;
    vk.gpu = gpu;
    vkGetDeviceQueue(vk.device, family, 0, &vk.queue);
    env->vulkan = (sg_vulkan_environment){vk.instance, gpu, vk.device, vk.queue, family};
    return true;
}

static void release_swap(void)
{
    vkDeviceWaitIdle(vk.device);
    for (uint32_t i = 0; i < vk.count; i++)
    {
        vkDestroyImageView(vk.device, vk.images[i].view, NULL);
        vkDestroySemaphore(vk.device, vk.images[i].done, NULL);
    }
    free(vk.images);
    vk.images = NULL;
    vk.count = 0;
    vkDestroySwapchainKHR(vk.device, vk.swap, NULL);
    vk.swap = VK_NULL_HANDLE;
}

static bool resize(void)
{
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk.gpu, vk.surface, &caps) != VK_SUCCESS)
        return false;
    VkExtent2D size = caps.currentExtent;
    if (size.width == UINT32_MAX)
    {
        size.width = (uint32_t)nc.fb_width;
        size.height = (uint32_t)nc.fb_height;
    }
    if (!size.width || !size.height)
        return false;
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(vk.gpu, vk.surface, &n, NULL);
    VkSurfaceFormatKHR *formats = calloc(n, sizeof(*formats));
    if (!formats)
        return false;
    bool found = false;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(vk.gpu, vk.surface, &n, formats) == VK_SUCCESS)
        for (uint32_t i = 0; i < n; i++)
            if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM &&
                formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                found = true;
    free(formats);
    if (!found)
        return false;
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!nc.vsync)
    {
        VkPresentModeKHR modes[16];
        n = 16;
        if (vkGetPhysicalDeviceSurfacePresentModesKHR(vk.gpu, vk.surface, &n, modes) == VK_SUCCESS)
            for (uint32_t i = 0; i < n; i++)
                if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR ||
                    (mode == VK_PRESENT_MODE_FIFO_KHR && modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR))
                    mode = modes[i];
    }
    n = caps.minImageCount + 1;
    if (caps.maxImageCount && n > caps.maxImageCount)
        n = caps.maxImageCount;
    VkSwapchainCreateInfoKHR info = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
                                     .surface = vk.surface,
                                     .minImageCount = n,
                                     .imageFormat = VK_FORMAT_B8G8R8A8_UNORM,
                                     .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
                                     .imageExtent = size,
                                     .imageArrayLayers = 1,
                                     .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                     .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
                                     .preTransform = caps.currentTransform,
                                     .compositeAlpha =
                                         caps.supportedCompositeAlpha & (0u - caps.supportedCompositeAlpha),
                                     .presentMode = mode,
                                     .clipped = VK_TRUE};
    release_swap();
    if (vkCreateSwapchainKHR(vk.device, &info, NULL, &vk.swap) != VK_SUCCESS)
        return false;
    if (vkGetSwapchainImagesKHR(vk.device, vk.swap, &n, NULL) != VK_SUCCESS)
        goto fail;
    VkImage *images = calloc(n, sizeof(*images));
    vk.images = calloc(n, sizeof(*vk.images));
    if (!images || !vk.images || vkGetSwapchainImagesKHR(vk.device, vk.swap, &n, images) != VK_SUCCESS)
    {
        free(images);
        goto fail;
    }
    vk.count = n;
    for (uint32_t i = 0; i < n; i++)
        vk.images[i].image = images[i];
    free(images);
    for (uint32_t i = 0; i < n; i++)
    {
        VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                      .image = vk.images[i].image,
                                      .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                      .format = info.imageFormat,
                                      .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VkSemaphoreCreateInfo sem = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (vkCreateImageView(vk.device, &view, NULL, &vk.images[i].view) != VK_SUCCESS ||
            vkCreateSemaphore(vk.device, &sem, NULL, &vk.images[i].done) != VK_SUCCESS)
            goto fail;
    }
    vk.extent = size;
    vk.vsync = nc.vsync;
    vk.stale = false;
    return true;
fail:
    release_swap();
    return false;
}
bool nc_device_open(sg_environment *env)
{
    uint32_t count = 0;
    const char **required = glfwGetRequiredInstanceExtensions(&count);
    const char *extensions[16];
    if (!required || count >= 16)
        return false;
    memcpy(extensions, required, count * sizeof(*extensions));
#if !defined(NDEBUG) || defined(SOKOL_DEBUG)
    extensions[count++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
#endif
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                             .pApplicationName = "Nocturne",
                             .apiVersion = VK_API_VERSION_1_3};
    VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                 .pApplicationInfo = &app,
                                 .enabledExtensionCount = count,
                                 .ppEnabledExtensionNames = extensions};
    if (vkCreateInstance(&info, NULL, &vk.instance) != VK_SUCCESS ||
        glfwCreateWindowSurface(vk.instance, nc.window, NULL, &vk.surface) != VK_SUCCESS)
        return false;
    if (vkEnumeratePhysicalDevices(vk.instance, &count, NULL) != VK_SUCCESS || !count)
        return false;
    VkPhysicalDevice *devices = calloc(count, sizeof(*devices));
    if (!devices)
        return false;
    if (vkEnumeratePhysicalDevices(vk.instance, &count, devices) == VK_SUCCESS)
        for (uint32_t i = 0; i < count; i++)
            if (select_device(devices[i], env))
                break;
    free(devices);
    if (!vk.device)
    {
        nc_log(NC_LOG_ERROR, "No compatible Vulkan 1.3 device with VK_EXT_descriptor_buffer");
        return false;
    }
    VkSemaphoreCreateInfo sem = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (int i = 0; i < SG_NUM_INFLIGHT_FRAMES + 1; i++)
        if (vkCreateSemaphore(vk.device, &sem, NULL, &vk.ready[i]) != VK_SUCCESS)
            return false;
    return resize();
}
bool nc_device_acquire(sg_swapchain *frame)
{
    if (vk.stale || vk.vsync != nc.vsync || vk.extent.width != (uint32_t)frame->width ||
        vk.extent.height != (uint32_t)frame->height)
        if (!resize())
            return false;
    VkResult result =
        vkAcquireNextImageKHR(vk.device, vk.swap, UINT64_MAX, vk.ready[vk.slot], VK_NULL_HANDLE, &vk.index);
    vk.stale = result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
    {
        if (!vk.stale)
            nc.should_close = true;
        return false;
    }
    frame->width = vk.extent.width;
    frame->height = vk.extent.height;
    frame->vulkan.render_image = vk.images[vk.index].image;
    frame->vulkan.render_view = vk.images[vk.index].view;
    frame->vulkan.present_complete_semaphore = vk.ready[vk.slot];
    frame->vulkan.render_finished_semaphore = vk.images[vk.index].done;
    return true;
}
void nc_device_present(void)
{
    VkPresentInfoKHR info = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                             .waitSemaphoreCount = 1,
                             .pWaitSemaphores = &vk.images[vk.index].done,
                             .swapchainCount = 1,
                             .pSwapchains = &vk.swap,
                             .pImageIndices = &vk.index};
    VkResult result = vkQueuePresentKHR(vk.queue, &info);
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
        vk.stale = true;
    else if (result != VK_SUCCESS)
        nc.should_close = true;
    vk.slot = (vk.slot + 1) % (SG_NUM_INFLIGHT_FRAMES + 1);
}
void nc_device_close(void)
{
    if (vk.device)
    {
        release_swap();
        for (int i = 0; i < SG_NUM_INFLIGHT_FRAMES + 1; i++)
            vkDestroySemaphore(vk.device, vk.ready[i], NULL);
        vkDestroyDevice(vk.device, NULL);
    }
    if (vk.surface)
        vkDestroySurfaceKHR(vk.instance, vk.surface, NULL);
    if (vk.instance)
        vkDestroyInstance(vk.instance, NULL);
    memset(&vk, 0, sizeof vk);
}
