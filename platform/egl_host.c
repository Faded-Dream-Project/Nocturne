#include "nc_internal.h"
#include "egl_host.h"
#include <dlfcn.h>
#include <stdlib.h>

static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface surface = EGL_NO_SURFACE;
static EGLConfig config;
static void *gles;
static int interval;

static bool choose_config(int visual, int samples)
{
    EGLint attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, 0x40 /* ES3 */,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_SAMPLES, samples, EGL_NONE
    };
    EGLint count = 0;
    if (!eglChooseConfig(display, attrs, NULL, 0, &count) || count <= 0)
        return false;
    EGLConfig *list = calloc((size_t)count, sizeof(*list));
    if (!list)
        return false;
    if (eglChooseConfig(display, attrs, list, count, &count))
        for (int i = 0; i < count; i++)
        {
            EGLint format = 0;
            eglGetConfigAttrib(display, list[i], EGL_NATIVE_VISUAL_ID, &format);
            if (!visual || visual == format)
            {
                config = list[i];
                break;
            }
        }
    free(list);
    return config != NULL;
}

bool nc_egl_init(EGLNativeDisplayType native, int visual, unsigned int flags)
{
#if defined(NC_ANGLE_METAL)
    // EGL_ANGLE_platform_angle with EGL_ANGLE_platform_angle_metal.
    const EGLAttrib options[] = { 0x3203, 0x3489, EGL_NONE };
    display = eglGetPlatformDisplay(0x3202, native, options);
#elif defined(NC_PLATFORM_KMS)
    display = eglGetPlatformDisplay(0x31D7 /* EGL_PLATFORM_GBM_KHR */, native, NULL);
#else
    display = eglGetDisplay(native);
#endif
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, NULL, NULL) ||
        !eglBindAPI(EGL_OPENGL_ES_API))
        return false;
    if (!((flags & NC_FLAG_MSAA_4X) && choose_config(visual, 4)) && !choose_config(visual, 0))
        return false;
    EGLint attributes[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, attributes);
    gles = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
    if (!gles)
        gles = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
    return context != EGL_NO_CONTEXT;
}

int nc_egl_visual(void)
{
    EGLint visual = 0;
    eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &visual);
    return visual;
}

GLFWglproc nc__native_proc(const char *name)
{
    // EGL 1.4 only promises extension entry points via eglGetProcAddress.
    GLFWglproc proc = gles ? (GLFWglproc)(uintptr_t)dlsym(gles, name) : NULL;
    return proc ? proc : eglGetProcAddress(name);
}

void nc__native_vsync(bool enabled)
{
    interval = enabled ? 1 : 0;
    if (surface != EGL_NO_SURFACE)
        eglSwapInterval(display, interval);
}

void nc_egl_detach(void)
{
    if (surface == EGL_NO_SURFACE)
        return;
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface);
    surface = EGL_NO_SURFACE;
}

bool nc_egl_attach(EGLNativeWindowType window)
{
    nc_egl_detach();
    surface = eglCreateWindowSurface(display, config, window, NULL);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, context))
    {
        nc_egl_detach();
        return false;
    }
    eglSwapInterval(display, interval);
    return true;
}

bool nc_egl_swap(void)
{
    return surface != EGL_NO_SURFACE && eglSwapBuffers(display, surface);
}

void nc_egl_close(void)
{
    nc_egl_detach();
    if (context != EGL_NO_CONTEXT)
        eglDestroyContext(display, context);
    if (display != EGL_NO_DISPLAY)
        eglTerminate(display);
    if (gles)
        dlclose(gles);
    gles = NULL;
    config = NULL;
    context = EGL_NO_CONTEXT;
    display = EGL_NO_DISPLAY;
}
