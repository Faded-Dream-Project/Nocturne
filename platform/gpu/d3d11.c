#define COBJMACROS
#define GLFW_EXPOSE_NATIVE_WIN32
#include "device.h"
#include <GLFW/glfw3native.h>
#include <d3d11.h>

static struct
{
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain *swap;
    ID3D11RenderTargetView *view;
    int width, height;
} dx;

bool nc_device_open(sg_environment *env)
{
    DXGI_SWAP_CHAIN_DESC desc = {0};
    desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.OutputWindow = glfwGetWin32Window(nc.window);
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
                                             D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION,
                                             &desc, &dx.swap, &dx.device, NULL, &dx.context)))
        return false;
    env->d3d11.device = dx.device;
    env->d3d11.device_context = dx.context;
    return true;
}

bool nc_device_acquire(sg_swapchain *frame)
{
    if (!dx.view || dx.width != frame->width || dx.height != frame->height)
    {
        ID3D11DeviceContext_OMSetRenderTargets(dx.context, 0, NULL, NULL);
        if (dx.view)
            ID3D11RenderTargetView_Release(dx.view);
        dx.view = NULL;
        if (FAILED(IDXGISwapChain_ResizeBuffers(dx.swap, 0, frame->width, frame->height, DXGI_FORMAT_UNKNOWN,
                                                0)))
            return false;
        ID3D11Texture2D *buffer = NULL;
        if (FAILED(IDXGISwapChain_GetBuffer(dx.swap, 0, &IID_ID3D11Texture2D, (void **)&buffer)))
            return false;
        HRESULT result =
            ID3D11Device_CreateRenderTargetView(dx.device, (ID3D11Resource *)buffer, NULL, &dx.view);
        ID3D11Texture2D_Release(buffer);
        if (FAILED(result))
            return false;
        dx.width = frame->width;
        dx.height = frame->height;
    }
    frame->d3d11.render_view = dx.view;
    return true;
}
void nc_device_present(void)
{
    if (FAILED(IDXGISwapChain_Present(dx.swap, nc.vsync ? 1 : 0, 0)))
    {
        nc_log(NC_LOG_ERROR, "D3D11 presentation failed");
        nc.should_close = true;
    }
}
void nc_device_close(void)
{
    if (dx.view)
        ID3D11RenderTargetView_Release(dx.view);
    if (dx.swap)
        IDXGISwapChain_Release(dx.swap);
    if (dx.context)
        ID3D11DeviceContext_Release(dx.context);
    if (dx.device)
        ID3D11Device_Release(dx.device);
    memset(&dx, 0, sizeof dx);
}

bool nc_device_read(sg_image image, int w, int h, void *out)
{
    sg_commit();
    ID3D11Texture2D *src = (ID3D11Texture2D *)sg_d3d11_query_image_info(image).tex2d;
    if (!src)
        return false;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(src, &desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *stage = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(dx.device, &desc, NULL, &stage)))
        return false;
    ID3D11DeviceContext_CopyResource(dx.context, (ID3D11Resource *)stage, (ID3D11Resource *)src);
    D3D11_MAPPED_SUBRESOURCE mapped;
    HRESULT result =
        ID3D11DeviceContext_Map(dx.context, (ID3D11Resource *)stage, 0, D3D11_MAP_READ, 0, &mapped);
    if (SUCCEEDED(result))
    {
        for (int i = 0; i < h; i++)
            memcpy((char *)out + (size_t)i * w * 4, (char *)mapped.pData + (size_t)i * mapped.RowPitch,
                   w * 4);
        ID3D11DeviceContext_Unmap(dx.context, (ID3D11Resource *)stage, 0);
    }
    ID3D11Texture2D_Release(stage);
    return SUCCEEDED(result);
}
