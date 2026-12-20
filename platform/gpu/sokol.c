#define SOKOL_IMPL
// SOKOL_DEBUG (set by the build system for the GPU sources) keeps the library's
// log-message table compiled in, so the logger callback in renderer.c receives
// real text instead of a NULL the release build cannot turn into anything
// readable ("see sokol_gfx.h" was the old placeholder). The device layer keys
// its VK_EXT_debug_utils instance request off the same define, so the extension
// function pointers sokol loads under SOKOL_DEBUG actually exist.
#include "sokol_gfx.h"
#include "../../nocturne.h"

#ifdef SOKOL_VULKAN
// The pinned Vulkan backend has no public image handle query. Keep this
// bridge local to its implementation so both barriers update its tracker.
bool nc_device_read_region(sg_image image, int x, int y, int w, int h, void *out)
{
    _sg_image_t *src = _sg_lookup_image(image.id);
    if (!src)
        return false;
    VkDevice device = _sg.vk.dev;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                               .size = (VkDeviceSize)w * h * 4,
                               .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    if (vkCreateBuffer(device, &info, NULL, &buffer) != VK_SUCCESS)
        return false;
    bool ok = false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, buffer, &req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties((VkPhysicalDevice)sg_query_desc().environment.vulkan.physical_device,
                                        &props);
    uint32_t i = 0;
    VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (; i < props.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags)
            break;
    VkMemoryAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = i};
    if (i < props.memoryTypeCount && vkAllocateMemory(device, &alloc, NULL, &memory) == VK_SUCCESS &&
        vkBindBufferMemory(device, buffer, memory, 0) == VK_SUCCESS)
    {
        VkImageAspectFlags aspect = src->cmn.pixel_format == SG_PIXELFORMAT_DEPTH_STENCIL
            ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        VkBufferImageCopy copy = {.imageSubresource = {aspect, 0, 0, 1},
                                  .imageOffset = {x, y, 0},
                                  .imageExtent = {(uint32_t)w, (uint32_t)h, 1}};
        // A private command buffer, not the frame's: reads run after
        // sg_commit() (post-swap screenshots), where the frame's buffer is
        // already submitted and invalid to record into.
        VkCommandBufferAllocateInfo cmds = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = _sg.vk.frame.cmd_pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1};
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        if (vkAllocateCommandBuffers(_sg.vk.dev, &cmds, &cmd) != VK_SUCCESS || !cmd)
        {
            nc_log(NC_LOG_ERROR, "device_read: cmdbuf alloc failed");
            goto cleanup;
        }
        VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        _sg_vk_access_t previous = src->vk.cur_access;
        if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS)
            goto cleanup;
        _sg_vk_image_barrier(cmd, src, _SG_VK_ACCESS_COPY_SRC);
        vkCmdCopyImageToBuffer(cmd, src->vk.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
        _sg_vk_image_barrier(cmd, src, previous);
        if (vkEndCommandBuffer(cmd) != VK_SUCCESS)
        {
            nc_log(NC_LOG_ERROR, "device_read: end cmdbuf failed");
            goto cleanup;
        }
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                               .commandBufferCount = 1,
                               .pCommandBuffers = &cmd};
        VkResult submitted = vkQueueSubmit(_sg.vk.queue, 1, &submit, VK_NULL_HANDLE);
        if (submitted != VK_SUCCESS)
        {
            nc_log(NC_LOG_ERROR, "device_read: queue submit 0x%x", submitted);
            goto cleanup;
        }
        void *mapped;
        if (vkDeviceWaitIdle(device) == VK_SUCCESS &&
            vkMapMemory(device, memory, 0, info.size, 0, &mapped) == VK_SUCCESS)
        {
            memcpy(out, mapped, (size_t)info.size);
            vkUnmapMemory(device, memory);
            ok = true;
        }
        if (cmd != VK_NULL_HANDLE)
            vkFreeCommandBuffers(_sg.vk.dev, _sg.vk.frame.cmd_pool, 1, &cmd);
    }
cleanup:
    vkDestroyBuffer(device, buffer, NULL);
    vkFreeMemory(device, memory, NULL);
    return ok;
}
#endif
