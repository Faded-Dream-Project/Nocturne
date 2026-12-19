/* NativeActivity runs the normal game loop on the NDK glue thread. */
#include "nc_internal.h"
#include "egl_host.h"
#include <android_native_app_glue.h>
#include <android/keycodes.h>
#include <android/log.h>
#include <unistd.h>

extern int nc_game_main(void);
static struct android_app *app;
static bool attached, failed, running;

static void resize(void)
{
    if (!app->window)
        return;
    int w = ANativeWindow_getWidth(app->window);
    int h = ANativeWindow_getHeight(app->window);
    nc__native_resize(w, h, w, h);
}

static void command(struct android_app *state, int32_t cmd)
{
    if (!running)
        return;
    switch (cmd)
    {
    case APP_CMD_INIT_WINDOW:
        if (state->window)
        {
            ANativeWindow_setBuffersGeometry(state->window, 0, 0, nc_egl_visual());
            attached = nc_egl_attach(state->window);
            failed = !attached;
            resize();
        }
        break;
    case APP_CMD_TERM_WINDOW:
        if (nc.ready)
            nc__native_pause(true);
        nc_egl_detach();
        attached = false;
        break;
    case APP_CMD_PAUSE:
    case APP_CMD_STOP:
        if (nc.ready)
            nc__native_pause(true);
        break;
    case APP_CMD_LOST_FOCUS:
        nc__native_cancel_touches();
        break;
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONFIG_CHANGED:
    case APP_CMD_CONTENT_RECT_CHANGED:
        resize();
        break;
    }
}

static NcKey key_code(int code)
{
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z)
        return (NcKey)(NC_KEY_A + code - AKEYCODE_A);
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9)
        return (NcKey)(NC_KEY_ZERO + code - AKEYCODE_0);
    switch (code)
    {
    case AKEYCODE_SPACE: return NC_KEY_SPACE;
    case AKEYCODE_ENTER: return NC_KEY_ENTER;
    case AKEYCODE_ESCAPE: return NC_KEY_ESCAPE;
    case AKEYCODE_DPAD_UP: return NC_KEY_UP;
    case AKEYCODE_DPAD_DOWN: return NC_KEY_DOWN;
    case AKEYCODE_DPAD_LEFT: return NC_KEY_LEFT;
    case AKEYCODE_DPAD_RIGHT: return NC_KEY_RIGHT;
    default: return NC_KEY_NONE;
    }
}

static int32_t input(struct android_app *state, AInputEvent *event)
{
    (void)state;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY)
    {
        NcKey key = key_code(AKeyEvent_getKeyCode(event));
        nc__native_key(key, AKeyEvent_getAction(event) != AKEY_EVENT_ACTION_UP);
        return key != NC_KEY_NONE;
    }
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION ||
        !(AInputEvent_getSource(event) & AINPUT_SOURCE_CLASS_POINTER))
        return 0;
    int raw = AMotionEvent_getAction(event);
    int action = raw & AMOTION_EVENT_ACTION_MASK;
    if (action == AMOTION_EVENT_ACTION_CANCEL)
    {
        nc__native_cancel_touches();
        return 1;
    }
    bool up = action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP;
    if (!up && action != AMOTION_EVENT_ACTION_DOWN &&
        action != AMOTION_EVENT_ACTION_POINTER_DOWN && action != AMOTION_EVENT_ACTION_MOVE)
        return 0;
    size_t index = (raw & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                   AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    for (size_t i = 0; i < AMotionEvent_getPointerCount(event); i++)
        if (action == AMOTION_EVENT_ACTION_MOVE || index == i)
            nc__native_touch(AMotionEvent_getPointerId(event, i), AMotionEvent_getX(event, i),
                             AMotionEvent_getY(event, i), !up);
    return 1;
}

static int poll_event(int timeout)
{
    void *data = NULL;
    int result = ALooper_pollOnce(timeout, NULL, NULL, &data);
    if (result >= 0 && data)
    {
        struct android_poll_source *source = data;
        source->process(app, source);
    }
    return result;
}

bool nc__native_events(void)
{
    while (!failed && !app->destroyRequested)
    {
        bool active = attached && app->activityState == APP_CMD_RESUME;
        int result = poll_event(active ? 0 : -1);
        if (result == ALOOPER_POLL_ERROR)
            return false;
        if (active && result == ALOOPER_POLL_TIMEOUT)
        {
            nc__native_pause(false);
            return true;
        }
    }
    return false;
}

bool nc__native_open(int width, int height, unsigned int flags)
{
    (void)width;
    (void)height;
    if (!app || !nc_egl_init(EGL_DEFAULT_DISPLAY, 0, flags))
        return false;
    running = true;
    failed = false;
    if (app->window)
        command(app, APP_CMD_INIT_WINDOW);
    return nc__native_events();
}

void nc__native_present(void)
{
    if (!nc_egl_swap())
    {
        __android_log_print(ANDROID_LOG_ERROR, "Nocturne", "EGL swap failed (%x)", eglGetError());
        failed = true;
    }
}

void nc__native_close(void)
{
    nc_egl_close();
    running = attached = false;
}

void android_main(struct android_app *state)
{
    app = state;
    app->onAppCmd = command;
    app->onInputEvent = input;
    if (app->activity->internalDataPath)
        (void)chdir(app->activity->internalDataPath);
    nc_game_main();
    nc_close_audio();
    nc_close_window();
    if (!app->destroyRequested)
        ANativeActivity_finish(app->activity);
    while (!app->destroyRequested && poll_event(-1) != ALOOPER_POLL_ERROR)
        ;
    app = NULL;
}
