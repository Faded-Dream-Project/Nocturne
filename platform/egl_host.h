#ifndef NC_EGL_HOST_H
#define NC_EGL_HOST_H
#include <EGL/egl.h>

bool nc_egl_init(EGLNativeDisplayType native, int visual, unsigned int flags);
bool nc_egl_attach(EGLNativeWindowType window);
void nc_egl_detach(void);
bool nc_egl_swap(void);
void nc_egl_close(void);
int nc_egl_visual(void);
#endif
