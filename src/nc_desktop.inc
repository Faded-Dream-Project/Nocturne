// GLFW handles committed characters (including platform IME commits),
// clipboard and drops. Keep callback data until the next input snapshot.
typedef struct NcInputEvents {
    char text[512];
    char *files[16];
    int count;
} NcInputEvents;
static NcInputEvents nc__pending, nc__events;
static char nc__composition[512];
static bool nc__captured, nc__hidden, nc__reset_delta = true;
static NcVec2 nc__delta;

static void nc__free_events(NcInputEvents *e)
{
    for (int i = 0; i < e->count; ++i)
        free(e->files[i]);
    *e = (NcInputEvents){0};
}

#if !defined(NC_NATIVE) && !defined(__EMSCRIPTEN__)
#define NC_DESKTOP_INPUT
static GLFWcursor *nc__custom_cursor;

static void nc__character(GLFWwindow *window, unsigned cp)
{
    (void)window;
    char bytes[5];
    int n = nc_utf8_encode((int)cp, bytes);
    size_t pos = strlen(nc__pending.text);
    if (n > 0 && pos + (size_t)n < sizeof nc__pending.text)
        memcpy(nc__pending.text + pos, bytes, (size_t)n + 1);
}

static void nc__drop(GLFWwindow *window, int count, const char **files)
{
    (void)window;
    for (int i = 0; i < count && nc__pending.count < 16; ++i)
    {
        size_t bytes = strlen(files[i]) + 1;
        char *copy = malloc(bytes);
        if (copy)
        {
            memcpy(copy, files[i], bytes);
            nc__pending.files[nc__pending.count++] = copy;
        }
    }
}

#if defined(_WIN32) || defined(__linux__)
static void nc__desktop_touch(int64_t id, float x, float y, bool down)
{
    int i = 0;
    while (i < nc.touch_count && nc.touches[i].id != id)
        ++i;
    if (down && i < NC_MAX_TOUCHES)
    {
        if (i == nc.touch_count)
            ++nc.touch_count;
        nc.touches[i] = (NcTouch){id, {x,y}};
    }
    else if (!down && i < nc.touch_count)
    {
        --nc.touch_count;
        memmove(nc.touches + i, nc.touches + i + 1, (size_t)(nc.touch_count-i) * sizeof(NcTouch));
    }
}
#endif

#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <imm.h>
static WNDPROC nc__prior_proc;

static LRESULT CALLBACK nc__input_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_TOUCH)
    {
        // A packet may include releases as well as new contacts.
        UINT count = LOWORD(w);
        TOUCHINPUT local[NC_MAX_TOUCHES];
        TOUCHINPUT *points = count <= NC_MAX_TOUCHES ? local : malloc(count * sizeof *points);
        if (points && GetTouchInputInfo((HTOUCHINPUT)l, count, points, sizeof *points))
        {
            for (UINT i = 0; i < count; ++i)
            {
                POINT p = {points[i].x / 100, points[i].y / 100};
                ScreenToClient(hwnd, &p);
                nc__desktop_touch(points[i].dwID, (float)p.x, (float)p.y, !(points[i].dwFlags & TOUCHEVENTF_UP));
            }
        }
        if (points != local)
            free(points);
        CloseTouchInputHandle((HTOUCHINPUT)l);
        return 0;
    }
    if (msg == WM_IME_COMPOSITION && (l & GCS_COMPSTR))
    {
        HIMC context = ImmGetContext(hwnd);
        if (context)
        {
            WCHAR text[256];
            LONG n = ImmGetCompositionStringW(context, GCS_COMPSTR, text, sizeof text);
            int bytes = n > 0 && (size_t)n <= sizeof text ?
                WideCharToMultiByte(CP_UTF8, 0, text, n / (int)sizeof(WCHAR), nc__composition,
                                    sizeof nc__composition - 1, NULL, NULL) : 0;
            nc__composition[bytes] = 0;
            ImmReleaseContext(hwnd, context);
        }
    }
    if (msg == WM_IME_ENDCOMPOSITION || msg == WM_KILLFOCUS)
        nc__composition[0] = 0;
    if (msg == WM_KILLFOCUS)
        nc.touch_count = 0;
    return CallWindowProcW(nc__prior_proc, hwnd, msg, w, l);
}
#elif defined(__linux__)
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/extensions/XInput2.h>
// A separate XI2 connection keeps GLFW's event queue and raw-motion mask
// intact. Subscribe only on our client window, never on the desktop root.
static Display *nc__touch_display;
static int nc__xi_opcode;

static void nc__x11_touch_init(void)
{
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;
    Display *display = XOpenDisplay(DisplayString(glfwGetX11Display()));
    if (!display)
        return;
    int base, error, major = 2, minor = 2;
    if (!XQueryExtension(display, "XInputExtension", &nc__xi_opcode, &base, &error) ||
        XIQueryVersion(display, &major, &minor) != Success || major < 2 || (major == 2 && minor < 2))
    {
        XCloseDisplay(display);
        return;
    }
    unsigned char bits[XIMaskLen(XI_TouchEnd)] = {0};
    XISetMask(bits, XI_TouchBegin);
    XISetMask(bits, XI_TouchUpdate);
    XISetMask(bits, XI_TouchEnd);
    XIEventMask mask = {XIAllMasterDevices, sizeof bits, bits};
    XISelectEvents(display, glfwGetX11Window(nc.window), &mask, 1);
    XFlush(display);
    nc__touch_display = display;
}

static void nc__x11_touch_poll(void)
{
    while (nc__touch_display && XPending(nc__touch_display))
    {
        XEvent event;
        XNextEvent(nc__touch_display, &event);
        XGenericEventCookie *cookie = &event.xcookie;
        if (event.type != GenericEvent || cookie->extension != nc__xi_opcode ||
            !XGetEventData(nc__touch_display, cookie))
            continue;
        if (cookie->evtype >= XI_TouchBegin && cookie->evtype <= XI_TouchEnd)
        {
            XIDeviceEvent *e = cookie->data;
            int64_t id = (int64_t)e->deviceid * 4294967296LL + (uint32_t)e->detail;
            nc__desktop_touch(id, (float)e->event_x, (float)e->event_y, cookie->evtype != XI_TouchEnd);
        }
        XFreeEventData(nc__touch_display, cookie);
    }
}
#endif
#endif

static void nc__desktop_init(void)
{
#ifdef NC_DESKTOP_INPUT
    glfwSetCharCallback(nc.window, nc__character);
    glfwSetDropCallback(nc.window, nc__drop);
#if defined(_WIN32)
    HWND hwnd = glfwGetWin32Window(nc.window);
    nc__prior_proc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)nc__input_proc);
    if (nc__prior_proc)
        RegisterTouchWindow(hwnd, 0);
#elif defined(__linux__)
    nc__x11_touch_init();
#endif
#endif
}

static void nc__desktop_shutdown(void)
{
#ifdef NC_DESKTOP_INPUT
    if (nc.window)
    {
        glfwSetCharCallback(nc.window, NULL);
        glfwSetDropCallback(nc.window, NULL);
#if defined(_WIN32)
        if (nc__prior_proc)
        {
            HWND hwnd = glfwGetWin32Window(nc.window);
            UnregisterTouchWindow(hwnd);
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)nc__prior_proc);
            nc__prior_proc = NULL;
        }
#elif defined(__linux__)
        if (nc__touch_display)
            XCloseDisplay(nc__touch_display);
        nc__touch_display = NULL;
#endif
    }
    if (nc__custom_cursor)
        glfwDestroyCursor(nc__custom_cursor);
    nc__custom_cursor = NULL;
#endif
    nc__free_events(&nc__events);
    nc__free_events(&nc__pending);
    nc__composition[0] = 0;
    nc__captured = nc__hidden = false;
    nc__reset_delta = true;
    nc__delta = (NcVec2){0};
}

const char *nc_text_input(void) { return nc__events.text; }

int nc_dropped_file_count(void) { return nc__events.count; }
const char *nc_dropped_file(int i) { return i >= 0 && i < nc__events.count ? nc__events.files[i] : NULL; }
NcVec2 nc_get_mouse_delta(void) { return nc__delta; }

const char *nc_get_clipboard_text(void)
{
#ifdef NC_DESKTOP_INPUT
    if (nc.ready)
        return glfwGetClipboardString(nc.window);
#endif
    return NULL;
}

bool nc_set_clipboard_text(const char *text)
{
#ifdef NC_DESKTOP_INPUT
    if (nc.ready && text && nc_utf8_valid(text))
    {
        glfwSetClipboardString(nc.window, text);
        return true;
    }
#else
    (void)text;
#endif
    return false;
}

bool nc_raw_mouse_supported(void)
{
#ifdef NC_DESKTOP_INPUT
    return nc.ready && glfwRawMouseMotionSupported();
#else
    return false;
#endif
}

bool nc_capture_mouse(bool captured, bool raw)
{
#ifdef NC_DESKTOP_INPUT
    if (!nc.ready || (raw && (!captured || !nc_raw_mouse_supported())))
        return false;
    glfwSetInputMode(nc.window, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED :
                     nc__hidden ? GLFW_CURSOR_HIDDEN : GLFW_CURSOR_NORMAL);
    if (nc_raw_mouse_supported())
        glfwSetInputMode(nc.window, GLFW_RAW_MOUSE_MOTION, raw);
    nc__captured = captured;
    nc__reset_delta = true;
    return true;
#else
    (void)captured; (void)raw;
    return false;
#endif
}

bool nc_set_custom_cursor(NcImage image, int x, int y)
{
#ifdef NC_DESKTOP_INPUT
    if (!nc.ready)
        return false;
    GLFWcursor *cursor = NULL;
    if (image.pixels || image.width || image.height)
    {
        if (!image.pixels || x < 0 || y < 0 || x >= image.width || y >= image.height)
            return false;
        GLFWimage pixels = {image.width, image.height, (unsigned char *)image.pixels};
        cursor = glfwCreateCursor(&pixels, x, y);
        if (!cursor)
            return false;
    }
    glfwSetCursor(nc.window, cursor);
    if (nc__custom_cursor)
        glfwDestroyCursor(nc__custom_cursor);
    nc__custom_cursor = cursor;
    return true;
#else
    (void)image; (void)x; (void)y;
    return false;
#endif
}
