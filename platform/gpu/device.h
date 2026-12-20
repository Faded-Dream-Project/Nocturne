#ifndef NC_DEVICE_H
#define NC_DEVICE_H
#include "nc_internal.h"
#include "sokol_gfx.h"

// The host owns the swapchain. The renderer owns all offscreen attachments.
bool nc_device_open(sg_environment *env);
bool nc_device_acquire(sg_swapchain *frame);
void nc_device_present(void);
#ifdef SOKOL_VULKAN
bool nc_device_read_region(sg_image image, int x, int y, int w, int h, void *out);
#else
bool nc_device_read(sg_image image, int w, int h, void *out);
#endif
void nc_device_close(void);
#endif
