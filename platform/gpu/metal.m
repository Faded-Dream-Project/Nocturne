#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#define SOKOL_IMPL
#include "device.h"
#ifdef NC_NATIVE
#include "ios.h"
#else
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3native.h>
#endif

static CAMetalLayer *surface;
static id<CAMetalDrawable> drawable;
#ifndef NC_NATIVE
static CALayer *previous;
static BOOL wantedLayer;
#else
void nc_metal_wait_idle(void)
{
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)sg_mtl_command_queue();
    id<MTLCommandBuffer> fence = [queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
}
#endif

bool nc_device_open(sg_environment *env)
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device)
        return false;
#ifdef NC_NATIVE
    surface = nc_ios_metal_layer();
    if (!surface)
        return false;
#else
    NSView *view = [glfwGetCocoaWindow(nc.window) contentView];
    if (!view)
        return false;
    previous = view.layer;
    wantedLayer = view.wantsLayer;
    surface = [CAMetalLayer layer];
    view.layer = surface;
    view.wantsLayer = YES;
#endif
    surface.device = device;
    surface.pixelFormat = MTLPixelFormatBGRA8Unorm;
    surface.framebufferOnly = YES;
    env->metal.device = (__bridge const void *)device;
    return true;
}
bool nc_device_acquire(sg_swapchain *frame)
{
    @autoreleasepool
    {
        CGSize size = CGSizeMake(frame->width, frame->height);
        if (!CGSizeEqualToSize(surface.drawableSize, size))
            surface.drawableSize = size;
#ifndef NC_NATIVE
        if (surface.displaySyncEnabled != nc.vsync)
            surface.displaySyncEnabled = nc.vsync;
#endif
        drawable = [surface nextDrawable];
        frame->metal.current_drawable = (__bridge const void *)drawable;
        return drawable != nil;
    }
}
void nc_device_present(void)
{
    // sg_commit schedules presentation on its Metal command buffer.
    drawable = nil;
}
void nc_device_close(void)
{
#ifndef NC_NATIVE
    if (surface)
    {
        NSView *view = [glfwGetCocoaWindow(nc.window) contentView];
        view.layer = previous;
        view.wantsLayer = wantedLayer;
    }
    previous = nil;
#endif
    drawable = nil;
    surface = nil;
}

bool nc_device_read(sg_image image, int w, int h, void *out)
{
    @autoreleasepool
    {
        sg_commit();
        sg_mtl_image_info info = sg_mtl_query_image_info(image);
        id<MTLTexture> tex = (__bridge id<MTLTexture>)info.tex[info.active_slot];
        id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)sg_mtl_command_queue();
        NSUInteger pitch = (w * 4 + 255) & ~255;
        id<MTLBuffer> staging = [surface.device newBufferWithLength:pitch * h
                                                            options:MTLResourceStorageModeShared];
        if (!staging || !tex)
            return false;
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        [blit copyFromTexture:tex
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(w, h, 1)
                            toBuffer:staging
                   destinationOffset:0
              destinationBytesPerRow:pitch
            destinationBytesPerImage:pitch * h];
        [blit endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        if (commands.status != MTLCommandBufferStatusCompleted)
            return false;
        for (int i = 0; i < h; i++)
            memcpy((char *)out + (size_t)i * w * 4, (char *)staging.contents + i * pitch, w * 4);
        return true;
    }
}
