/*
    nc_webg.c - the web platform backend (Emscripten + WebGL2)

    Desktop platforms link the vendored GLFW. GLFW 3.4 has no Emscripten
    backend, so the web build (`make web`) compiles this drop-in shim
    instead: it implements the GLFW functions Nocturne actually calls on
    top of the browser canvas, DOM events and navigator.getGamepads().
    The JavaScript half is src/nc_webg.js, linked in with --js-library.

    The browser owns the main thread, so nothing here blocks or calls
    into WebAssembly from JavaScript: browser events only update plain JS
    state, and the engine pulls that state once per frame through
    glfwPollEvents() and the getters. That is also what keeps this shim
    safe with -sASYNCIFY (no re-entrant wasm calls while the frame
    limiter is suspended).

    This file is only compiled for PLATFORM=web; the Makefile filters it
    out of every desktop build, and its content is additionally guarded
    so the amalgamation (nocturne_all.c) can include it everywhere.
*/

#if defined(__EMSCRIPTEN__)

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <emscripten.h>
#include <emscripten/html5.h>

#include <GLES3/gl3.h> // GL function declarations (implemented by Emscripten's WebGL2 layer)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// The JS half of this backend (src/nc_webg.js).
extern int      nc_webg_js_init(void);
extern void     nc_webg_js_set_title(const char *title);
extern void     nc_webg_js_sizes(int *w, int *h, int *fw, int *fh);
extern int      nc_webg_js_get_key(int glfw_key);
extern int      nc_webg_js_get_mouse_button(int button);
extern void     nc_webg_js_get_cursor_pos(double *x, double *y);
extern void     nc_webg_js_take_wheel(double *dx, double *dy);
extern void     nc_webg_js_set_cursor_mode(int mode);
extern int      nc_webg_js_joystick_present(int jid);
extern const char *nc_webg_js_joystick_name(int jid);
extern int      nc_webg_js_gamepad_state(int jid, GLFWgamepadstate *state);
extern double   nc_webg_js_get_time(void);

// There is exactly one window: the page. A non-NULL constant plays the
// role of the GLFWwindow* so the engine's handle checks keep working.
static GLFWwindow *const nc_webg_window = (GLFWwindow *)(size_t)1;

static GLFWerrorfun           nc_webg_error_cb = NULL;
static GLFWscrollfun          nc_webg_scroll_cb = NULL;
static GLFWwindowsizefun      nc_webg_size_cb = NULL;
static GLFWframebuffersizefun nc_webg_fb_cb = NULL;
static GLFWjoystickfun        nc_webg_joy_cb = NULL;

// Last reported canvas sizes, so size callbacks fire once per change
// instead of once per frame.
static int nc_webg_last_w = -1, nc_webg_last_h = -1;
static int nc_webg_last_fw = -1, nc_webg_last_fh = -1;

// Stable storage for gamepad names: the JS side hands us a pointer into
// its own buffer, which could be rewritten by the next call.
static char nc_webg_pad_name[GLFW_JOYSTICK_LAST + 1][128];

// The JS side fills GLFWgamepadstate.buttons/axes through heap views and
// assumes axes sit at byte offset 16; catch any layout drift at compile
// time instead of corrupting memory at runtime.
#include <stddef.h>
typedef char nc_webg_axes_offset_check[offsetof(GLFWgamepadstate, axes) == 16 ? 1 : -1];

//----------------------------------------------------------------------------------
// Init / window
//----------------------------------------------------------------------------------

int glfwGetPlatform(void)
{
    return GLFW_PLATFORM_NULL; // nc_core.c logs this as the web backend
}

int glfwInit(void)
{
    static bool inited = false;
    if (inited)
        return GLFW_TRUE;

    // Examples write scratch assets to /tmp before loading them back;
    // the in-memory filesystem needs the directory to exist.
    mkdir("/tmp", 0777);

    if (!nc_webg_js_init()) // finds the canvas, attaches DOM listeners
    {
        if (nc_webg_error_cb)
            nc_webg_error_cb(GLFW_PLATFORM_ERROR, "no #canvas element for WebGL");
        return GLFW_FALSE;
    }
    inited = true;
    return GLFW_TRUE;
}

void glfwTerminate(void)
{
    // The page outlives the program: listeners and state stay; the
    // engine re-runs glfwInit() if a second window is opened.
}

static bool nc_webg_antialias;

void glfwWindowHint(int hint, int value)
{
    if (hint == GLFW_SAMPLES)
        nc_webg_antialias = value > 1;
}

GLFWwindow *glfwCreateWindow(int width, int height, const char *title,
                             GLFWmonitor *monitor, GLFWwindow *share)
{
    (void)width;
    (void)height; // the canvas fills the browser window
    (void)monitor;
    (void)share;

    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;          // WebGL 2 == OpenGL ES 3.0
    attrs.minorVersion = 0;
    attrs.alpha = EM_FALSE;          // opaque canvas; we clear it anyway
    attrs.depth = EM_TRUE;
    attrs.stencil = EM_TRUE;
    attrs.antialias = nc_webg_antialias;
    attrs.premultipliedAlpha = EM_FALSE;

    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx <= 0)
        ctx = emscripten_webgl_create_context("canvas", &attrs);
    if (ctx <= 0)
    {
        if (nc_webg_error_cb)
            nc_webg_error_cb(GLFW_PLATFORM_ERROR, "WebGL2 context creation failed");
        return NULL;
    }
    if (emscripten_webgl_make_context_current(ctx) != EMSCRIPTEN_RESULT_SUCCESS)
    {
        if (nc_webg_error_cb)
            nc_webg_error_cb(GLFW_PLATFORM_ERROR, "could not make the WebGL2 context current");
        return NULL;
    }

    // WebGL exposes compressed formats only after enabling the extensions.
    emscripten_webgl_enable_extension(ctx, "WEBGL_compressed_texture_s3tc");
    emscripten_webgl_enable_extension(ctx, "WEBGL_compressed_texture_etc");
    emscripten_webgl_enable_extension(ctx, "WEBGL_compressed_texture_astc");

    // Remember the initial canvas size so the first poll does not report
    // a spurious resize (the engine already queried it at open).
    nc_webg_js_sizes(&nc_webg_last_w, &nc_webg_last_h, &nc_webg_last_fw, &nc_webg_last_fh);

    if (title)
        glfwSetWindowTitle(nc_webg_window, title);
    return nc_webg_window;
}

void glfwMakeContextCurrent(GLFWwindow *window) { (void)window; }
void glfwSwapBuffers(GLFWwindow *window) { (void)window; } // presented by the browser on rAF
void glfwSwapInterval(int interval) { (void)interval; }    // rAF paces the page already

double glfwGetTime(void)
{
    return nc_webg_js_get_time(); // performance.now(), page-load relative
}

int glfwWindowShouldClose(GLFWwindow *window)
{
    // The tab's lifetime is the window's lifetime; closing it runs no
    // more code. User-initiated closes (nc_set_window_should_close)
    // still work through Nocturne's own flag.
    (void)window;
    return GLFW_FALSE;
}

void glfwGetWindowSize(GLFWwindow *window, int *width, int *height)
{
    (void)window;
    int w = 0, h = 0, fw = 0, fh = 0;
    nc_webg_js_sizes(&w, &h, &fw, &fh);
    if (width)
        *width = w;
    if (height)
        *height = h;
}

void glfwGetFramebufferSize(GLFWwindow *window, int *width, int *height)
{
    (void)window;
    int w = 0, h = 0, fw = 0, fh = 0;
    nc_webg_js_sizes(&w, &h, &fw, &fh);
    if (width)
        *width = fw;
    if (height)
        *height = fh;
}

void glfwSetWindowSize(GLFWwindow *window, int width, int height)
{
    // The window is the browser window; a game cannot resize it.
    (void)window;
    (void)width;
    (void)height;
}

void glfwSetWindowPos(GLFWwindow *window, int x, int y)
{
    (void)window;
    (void)x;
    (void)y;
}

void glfwSetWindowTitle(GLFWwindow *window, const char *title)
{
    (void)window;
    if (title)
        nc_webg_js_set_title(title);
}

//----------------------------------------------------------------------------------
// Events
//----------------------------------------------------------------------------------

void glfwPollEvents(void)
{
    if (!nc_webg_window)
        return;

    // Mouse wheel: forward what accumulated since the last poll, exactly
    // like the desktop scroll callback.
    double dx = 0.0, dy = 0.0;
    nc_webg_js_take_wheel(&dx, &dy);
    if ((dx != 0.0 || dy != 0.0) && nc_webg_scroll_cb)
        nc_webg_scroll_cb(nc_webg_window, dx, dy);

    // Canvas resizes, delivered through the same callbacks GLFW uses.
    int w = 0, h = 0, fw = 0, fh = 0;
    nc_webg_js_sizes(&w, &h, &fw, &fh);
    if (w != nc_webg_last_w || h != nc_webg_last_h)
    {
        nc_webg_last_w = w;
        nc_webg_last_h = h;
        if (nc_webg_size_cb)
            nc_webg_size_cb(nc_webg_window, w, h);
    }
    if (fw != nc_webg_last_fw || fh != nc_webg_last_fh)
    {
        nc_webg_last_fw = fw;
        nc_webg_last_fh = fh;
        if (nc_webg_fb_cb)
            nc_webg_fb_cb(nc_webg_window, fw, fh);
    }
}

//----------------------------------------------------------------------------------
// Input
//----------------------------------------------------------------------------------

int glfwGetKey(GLFWwindow *window, int key)
{
    (void)window;
    return nc_webg_js_get_key(key) ? GLFW_PRESS : GLFW_RELEASE;
}

int glfwGetMouseButton(GLFWwindow *window, int button)
{
    (void)window;
    return nc_webg_js_get_mouse_button(button) ? GLFW_PRESS : GLFW_RELEASE;
}

void glfwGetCursorPos(GLFWwindow *window, double *xpos, double *ypos)
{
    (void)window;
    double x = 0.0, y = 0.0;
    nc_webg_js_get_cursor_pos(&x, &y);
    if (xpos)
        *xpos = x;
    if (ypos)
        *ypos = y;
}

void glfwSetCursorPos(GLFWwindow *window, double xpos, double ypos)
{
    // Browsers do not let a page warp the mouse.
    (void)window;
    (void)xpos;
    (void)ypos;
}

void glfwSetInputMode(GLFWwindow *window, int mode, int value)
{
    (void)window;
    if (mode == GLFW_CURSOR)
        nc_webg_js_set_cursor_mode(value);
}

//----------------------------------------------------------------------------------
// Gamepads
//----------------------------------------------------------------------------------

int glfwJoystickPresent(int jid)
{
    if (jid < 0 || jid > GLFW_JOYSTICK_LAST)
        return GLFW_FALSE;
    return nc_webg_js_joystick_present(jid) ? GLFW_TRUE : GLFW_FALSE;
}

const char *glfwGetJoystickName(int jid)
{
    if (jid < 0 || jid > GLFW_JOYSTICK_LAST)
        return NULL;
    const char *js_name = nc_webg_js_joystick_name(jid);
    if (js_name == NULL)
        return NULL;
    snprintf(nc_webg_pad_name[jid], sizeof(nc_webg_pad_name[jid]), "%s", js_name);
    return nc_webg_pad_name[jid];
}

const char *glfwGetGamepadName(int jid)
{
    // The browser has no mapping database: the pad's own id is the best
    // name available.
    return glfwGetJoystickName(jid);
}

int glfwGetGamepadState(int jid, GLFWgamepadstate *state)
{
    if (jid < 0 || jid > GLFW_JOYSTICK_LAST || state == NULL)
        return GLFW_FALSE;
    memset(state, 0, sizeof(*state));
    return nc_webg_js_gamepad_state(jid, state) ? GLFW_TRUE : GLFW_FALSE;
}

//----------------------------------------------------------------------------------
// Callbacks (stored; delivery happens inside glfwPollEvents / getters)
//----------------------------------------------------------------------------------

GLFWerrorfun glfwSetErrorCallback(GLFWerrorfun cb)            { GLFWerrorfun old = nc_webg_error_cb;  nc_webg_error_cb  = cb; return old; }
GLFWscrollfun glfwSetScrollCallback(GLFWwindow *w, GLFWscrollfun cb) { (void)w; GLFWscrollfun old = nc_webg_scroll_cb; nc_webg_scroll_cb = cb; return old; }
GLFWwindowsizefun glfwSetWindowSizeCallback(GLFWwindow *w, GLFWwindowsizefun cb) { (void)w; GLFWwindowsizefun old = nc_webg_size_cb; nc_webg_size_cb = cb; return old; }
GLFWframebuffersizefun glfwSetFramebufferSizeCallback(GLFWwindow *w, GLFWframebuffersizefun cb) { (void)w; GLFWframebuffersizefun old = nc_webg_fb_cb; nc_webg_fb_cb = cb; return old; }
GLFWjoystickfun glfwSetJoystickCallback(GLFWjoystickfun cb)   { GLFWjoystickfun old = nc_webg_joy_cb;   nc_webg_joy_cb   = cb; return old; }

// The engine polls joystick presence itself every frame, so connection
// events are discovered there; the stored callback stays unused.

//----------------------------------------------------------------------------------
// GL loading
//----------------------------------------------------------------------------------

// Emscripten implements every GL function we need as a linked symbol, so
// "loading" is just a name -> address table for the loader in nc_gl.c.
int glfwExtensionSupported(const char *name)
{
    if (strcmp(name, "GL_EXT_texture_filter_anisotropic") != 0)
        return GLFW_FALSE;
    return emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(),
                                              "EXT_texture_filter_anisotropic");
}

GLFWglproc glfwGetProcAddress(const char *name)
{
    if (name == NULL)
        return NULL;

#define NC_WEBG_PROC(f) if (strcmp(name, #f) == 0) return (GLFWglproc)f;
    NC_WEBG_PROC(glGetString)
    NC_WEBG_PROC(glClearColor)
    NC_WEBG_PROC(glClear)
    NC_WEBG_PROC(glGetError)
    NC_WEBG_PROC(glGetIntegerv)
    NC_WEBG_PROC(glViewport)
    NC_WEBG_PROC(glScissor)
    NC_WEBG_PROC(glEnable)
    NC_WEBG_PROC(glDisable)
    NC_WEBG_PROC(glIsEnabled)
    NC_WEBG_PROC(glBlendFunc)
    NC_WEBG_PROC(glBlendEquation)
    NC_WEBG_PROC(glGenBuffers)
    NC_WEBG_PROC(glDeleteBuffers)
    NC_WEBG_PROC(glBindBuffer)
    NC_WEBG_PROC(glBufferData)
    NC_WEBG_PROC(glBufferSubData)
    NC_WEBG_PROC(glEnableVertexAttribArray)
    NC_WEBG_PROC(glDisableVertexAttribArray)
    NC_WEBG_PROC(glVertexAttribPointer)
    NC_WEBG_PROC(glDrawArrays)
    NC_WEBG_PROC(glDrawElements)
    NC_WEBG_PROC(glIsBuffer)
    NC_WEBG_PROC(glIsTexture)
    NC_WEBG_PROC(glGenerateMipmap)
    NC_WEBG_PROC(glDepthMask)
    NC_WEBG_PROC(glCullFace)
    NC_WEBG_PROC(glStencilFunc)
    NC_WEBG_PROC(glStencilOp)
    NC_WEBG_PROC(glStencilMask)
    NC_WEBG_PROC(glVertexAttribDivisor)
    NC_WEBG_PROC(glDrawElementsInstanced)
    NC_WEBG_PROC(glActiveTexture)
    NC_WEBG_PROC(glCompressedTexImage2D)
    NC_WEBG_PROC(glGenTextures)
    NC_WEBG_PROC(glDeleteTextures)
    NC_WEBG_PROC(glBindTexture)
    NC_WEBG_PROC(glTexImage2D)
    NC_WEBG_PROC(glTexSubImage2D)
    NC_WEBG_PROC(glTexParameteri)
    NC_WEBG_PROC(glPixelStorei)
    NC_WEBG_PROC(glCreateShader)
    NC_WEBG_PROC(glDeleteShader)
    NC_WEBG_PROC(glShaderSource)
    NC_WEBG_PROC(glCompileShader)
    NC_WEBG_PROC(glGetShaderiv)
    NC_WEBG_PROC(glGetShaderInfoLog)
    NC_WEBG_PROC(glCreateProgram)
    NC_WEBG_PROC(glDeleteProgram)
    NC_WEBG_PROC(glAttachShader)
    NC_WEBG_PROC(glLinkProgram)
    NC_WEBG_PROC(glBindAttribLocation)
    NC_WEBG_PROC(glGetProgramiv)
    NC_WEBG_PROC(glGetProgramInfoLog)
    NC_WEBG_PROC(glUseProgram)
    NC_WEBG_PROC(glGetUniformLocation)
    NC_WEBG_PROC(glUniform1i)
    NC_WEBG_PROC(glUniform2i)
    NC_WEBG_PROC(glUniform3i)
    NC_WEBG_PROC(glUniform4i)
    NC_WEBG_PROC(glUniform1f)
    NC_WEBG_PROC(glUniform2f)
    NC_WEBG_PROC(glUniform3f)
    NC_WEBG_PROC(glUniform4f)
    NC_WEBG_PROC(glUniform1fv)
    NC_WEBG_PROC(glUniform3fv)
    NC_WEBG_PROC(glUniform4fv)
    NC_WEBG_PROC(glUniformMatrix4fv)
    NC_WEBG_PROC(glReadPixels)
    NC_WEBG_PROC(glFinish)
    NC_WEBG_PROC(glGenRenderbuffers)
    NC_WEBG_PROC(glDeleteRenderbuffers)
    NC_WEBG_PROC(glBindRenderbuffer)
    NC_WEBG_PROC(glRenderbufferStorageMultisample)
    NC_WEBG_PROC(glFramebufferRenderbuffer)
    NC_WEBG_PROC(glBlitFramebuffer)
    NC_WEBG_PROC(glGenFramebuffers)
    NC_WEBG_PROC(glDeleteFramebuffers)
    NC_WEBG_PROC(glBindFramebuffer)
    NC_WEBG_PROC(glFramebufferTexture2D)
    NC_WEBG_PROC(glCheckFramebufferStatus)
#undef NC_WEBG_PROC

    return NULL;
}

#endif // __EMSCRIPTEN__
