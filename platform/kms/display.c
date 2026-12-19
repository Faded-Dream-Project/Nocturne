/* Single-display Linux console output using GBM scanout buffers and DRM page flips. */
#include "nc_internal.h"
#include "egl_host.h"
#include <errno.h>
#include <fcntl.h>
#include <gbm.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static int card = -1;
static int input_fds[32], input_count;
static struct gbm_device *device;
static struct gbm_surface *surface;
static struct gbm_bo *front;
static drmModeCrtc *previous;
static drmModeModeInfo mode;
static uint32_t connector, crtc;
static struct sigaction old_int, old_term;
static volatile sig_atomic_t stopping;
static bool signals_installed, flipped;
static float pointer_x, pointer_y;
static bool pointer_down;

static void stop(int sig)
{
    (void)sig;
    stopping = 1;
}

static uint32_t find_crtc(drmModeRes *res, drmModeConnector *output)
{
    drmModeEncoder *encoder = drmModeGetEncoder(card, output->encoder_id);
    if (encoder)
    {
        uint32_t id = encoder->crtc_id;
        drmModeFreeEncoder(encoder);
        if (id)
            return id;
    }
    for (int i = 0; i < output->count_encoders; i++)
    {
        encoder = drmModeGetEncoder(card, output->encoders[i]);
        if (!encoder)
            continue;
        uint32_t possible = encoder->possible_crtcs;
        drmModeFreeEncoder(encoder);
        for (int j = 0; j < res->count_crtcs && j < 32; j++)
            if (possible & (1u << j))
            {
                drmModeCrtc *candidate = drmModeGetCrtc(card, res->crtcs[j]);
                if (!candidate)
                    continue;
                bool available = !candidate->mode_valid;
                drmModeFreeCrtc(candidate);
                if (available)
                    return res->crtcs[j];
            }
    }
    return 0;
}

static bool select_output(const char *path, int width, int height)
{
    card = open(path, O_RDWR | O_CLOEXEC);
    if (card < 0)
        return false;
    drmModeRes *res = drmModeGetResources(card);
    if (res)
    {
        for (int i = 0; i < res->count_connectors && !previous; i++)
        {
            drmModeConnector *out = drmModeGetConnector(card, res->connectors[i]);
            if (!out)
                continue;
            if (out->connection == DRM_MODE_CONNECTED && out->count_modes > 0)
            {
                connector = out->connector_id;
                crtc = find_crtc(res, out);
                if (crtc)
                    previous = drmModeGetCrtc(card, crtc);
                mode = out->modes[0];
                for (int j = 0; j < out->count_modes; j++)
                {
                    drmModeModeInfo m = out->modes[j];
                    if (m.hdisplay == width && m.vdisplay == height)
                    {
                        mode = m;
                        break;
                    }
                    if (m.type & DRM_MODE_TYPE_PREFERRED)
                        mode = m;
                }
            }
            drmModeFreeConnector(out);
        }
        drmModeFreeResources(res);
    }
    if (previous)
        return true;
    close(card);
    card = -1;
    return false;
}

static void open_inputs(void)
{
    for (int i = 0; i < 32; i++)
    {
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0)
            input_fds[input_count++] = fd;
    }
}

bool nc__native_open(int width, int height, unsigned int flags)
{
    const char *path = getenv("NC_DRM_DEVICE");
    if (path)
        select_output(path, width, height);
    else
        for (int i = 0; i < 16 && !previous; i++)
        {
            char name[64];
            snprintf(name, sizeof(name), "/dev/dri/card%d", i);
            select_output(name, width, height);
        }
    if (!previous || !drmIsMaster(card))
    {
        nc_log(NC_LOG_ERROR, "KMS requires a connected display and DRM master access");
        return false;
    }
    device = gbm_create_device(card);
    if (!device || !nc_egl_init(device, GBM_FORMAT_XRGB8888, flags))
        return false;
    surface = gbm_surface_create(device, mode.hdisplay, mode.vdisplay, GBM_FORMAT_XRGB8888,
                                 GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!surface || !nc_egl_attach(surface))
        return false;
    nc__native_resize(mode.hdisplay, mode.vdisplay, mode.hdisplay, mode.vdisplay);
    pointer_x = mode.hdisplay * 0.5f;
    pointer_y = mode.vdisplay * 0.5f;
    stopping = 0;
    open_inputs();
    struct sigaction action = {0};
    action.sa_handler = stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, &old_int);
    sigaction(SIGTERM, &action, &old_term);
    signals_installed = true;
    return true;
}

static NcKey translate_key(unsigned int code)
{
    static const NcKey keys[] = {
        [KEY_ESC] = NC_KEY_ESCAPE, [KEY_ENTER] = NC_KEY_ENTER, [KEY_SPACE] = NC_KEY_SPACE,
        [KEY_LEFT] = NC_KEY_LEFT, [KEY_RIGHT] = NC_KEY_RIGHT, [KEY_UP] = NC_KEY_UP,
        [KEY_DOWN] = NC_KEY_DOWN, [KEY_LEFTSHIFT] = NC_KEY_LEFT_SHIFT,
        [KEY_LEFTCTRL] = NC_KEY_LEFT_CONTROL, [KEY_TAB] = NC_KEY_TAB,
        [KEY_BACKSPACE] = NC_KEY_BACKSPACE, [KEY_0] = NC_KEY_ZERO
    };
    if (code >= KEY_1 && code <= KEY_9)
        return (NcKey)(NC_KEY_ONE + code - KEY_1);
    if (code >= KEY_F1 && code <= KEY_F10)
        return (NcKey)(NC_KEY_F1 + code - KEY_F1);
    const char *row = NULL;
    if (code >= KEY_Q && code <= KEY_P) row = &"QWERTYUIOP"[code - KEY_Q];
    if (code >= KEY_A && code <= KEY_L) row = &"ASDFGHJKL"[code - KEY_A];
    if (code >= KEY_Z && code <= KEY_M) row = &"ZXCVBNM"[code - KEY_Z];
    if (row)
        return (NcKey)(NC_KEY_A + *row - 'A');
    return code < sizeof(keys)/sizeof(*keys) ? keys[code] : NC_KEY_NONE;
}

bool nc__native_events(void)
{
    for (int i = 0; i < input_count; i++)
    {
        struct input_event ev;
        while (read(input_fds[i], &ev, sizeof(ev)) == sizeof(ev))
        {
            if (ev.type == EV_KEY)
            {
                if (ev.code == BTN_LEFT || ev.code == BTN_TOUCH)
                    pointer_down = ev.value != 0;
                else
                    nc__native_key(translate_key(ev.code), ev.value != 0);
            }
            if (ev.type == EV_REL)
            {
                if (ev.code == REL_X) pointer_x += ev.value;
                if (ev.code == REL_Y) pointer_y += ev.value;
                if (ev.code == REL_WHEEL) nc.wheel_accum_y += ev.value;
            }
        }
    }
    pointer_x = nc_clamp(pointer_x, 0, mode.hdisplay - 1);
    pointer_y = nc_clamp(pointer_y, 0, mode.vdisplay - 1);
    nc__native_pointer(pointer_x, pointer_y, pointer_down);
    return !stopping;
}

static void destroy_fb(struct gbm_bo *bo, void *data)
{
    (void)bo;
    drmModeRmFB(card, (uint32_t)(uintptr_t)data);
}

static void flip_done(int fd, unsigned int frame, unsigned int sec, unsigned int usec, void *user)
{
    (void)fd; (void)frame; (void)sec; (void)usec; (void)user;
    flipped = true;
}

static bool scanout(struct gbm_bo *bo)
{
    uint32_t fb = (uint32_t)(uintptr_t)gbm_bo_get_user_data(bo);
    if (!fb)
    {
        if (drmModeAddFB(card, mode.hdisplay, mode.vdisplay, 24, 32, gbm_bo_get_stride(bo),
                         gbm_bo_get_handle(bo).u32, &fb))
            return false;
        gbm_bo_set_user_data(bo, (void *)(uintptr_t)fb, destroy_fb);
    }
    if (!front)
        return drmModeSetCrtc(card, crtc, fb, 0, 0, &connector, 1, &mode) == 0;
    flipped = false;
    if (drmModePageFlip(card, crtc, fb, DRM_MODE_PAGE_FLIP_EVENT, NULL))
        return false;
    drmEventContext events = {0};
    events.version = 2;
    events.page_flip_handler = flip_done;
    while (!flipped)
    {
        struct pollfd p = { card, POLLIN, 0 };
        int n = poll(&p, 1, 1500);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0 || !(p.revents & POLLIN) || drmHandleEvent(card, &events))
            return false;
    }
    return true;
}

void nc__native_present(void)
{
    struct gbm_bo *bo = nc_egl_swap() ? gbm_surface_lock_front_buffer(surface) : NULL;
    if (!bo || !scanout(bo))
    {
        nc_log(NC_LOG_ERROR, "DRM presentation failed");
        if (bo)
            gbm_surface_release_buffer(surface, bo);
        stopping = 1;
        return;
    }
    if (front)
        gbm_surface_release_buffer(surface, front);
    front = bo;
}

void nc__native_close(void)
{
    if (previous)
    {
        if (front)
            drmModeSetCrtc(card, crtc, previous->buffer_id, previous->x, previous->y,
                           previous->mode_valid ? &connector : NULL, previous->mode_valid ? 1 : 0,
                           previous->mode_valid ? &previous->mode : NULL);
        drmModeFreeCrtc(previous);
        previous = NULL;
    }
    if (front)
        gbm_surface_release_buffer(surface, front);
    front = NULL;
    nc_egl_close();
    if (surface) gbm_surface_destroy(surface);
    if (device) gbm_device_destroy(device);
    surface = NULL;
    device = NULL;
    if (card >= 0) close(card);
    card = -1;
    while (input_count) close(input_fds[--input_count]);
    pointer_down = false;
    if (signals_installed)
    {
        sigaction(SIGINT, &old_int, NULL);
        sigaction(SIGTERM, &old_term, NULL);
        signals_installed = false;
    }
}
