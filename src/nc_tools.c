// Optional editor/inspector windows. Software surfaces avoid switching or
// sharing the primary renderer's context, including when it uses Vulkan.
#include "nc_internal.h"
#include <limits.h>
#include <stdlib.h>

#ifdef NC_SDL3
#include <SDL3/SDL.h>
typedef struct NcTool {
    NcToolWindow handle;
    SDL_Window *window;
    SDL_WindowID native_id;
    NcToolInput input;
    struct NcTool *next;
} NcTool;
static NcTool *nc__tools;
static unsigned nc__tool_serial;
static bool nc__tool_video;

static NcTool *nc__tool_lookup(NcToolWindow handle)
{
    for (NcTool *t = nc__tools; t; t = t->next)
        if (t->handle.id == handle.id)
            return t;
    return NULL;
}

static void nc__tool_text(char dest[512], const char *src)
{
    size_t n = strlen(dest);
    if (!src)
        return;
    size_t bytes = strlen(src);
    if (bytes >= 512 - n)
    {
        bytes = 511 - n;
        while (bytes && ((unsigned char)src[bytes] & 0xc0) == 0x80)
            --bytes;
    }
    memcpy(dest + n, src, bytes);
    dest[n + bytes] = 0;
}

static void nc__tool_event(NcTool *t, const SDL_Event *e)
{
    NcToolInput *s = &t->input;
    switch (e->type)
    {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: s->close_requested = true; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        memset(s->buttons, 0, sizeof s->buttons);
        s->preedit[0] = 0;
        break;
    case SDL_EVENT_TEXT_INPUT:
        nc__tool_text(s->text, e->text.text);
        s->preedit[0] = 0;
        break;
    case SDL_EVENT_TEXT_EDITING:
        s->preedit[0] = 0;
        nc__tool_text(s->preedit, e->edit.text);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        s->mouse = nc_vec2(e->motion.x, e->motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    {
        static const NcMouseButton order[] = {NC_MOUSE_BUTTON_LEFT, NC_MOUSE_BUTTON_MIDDLE,
            NC_MOUSE_BUTTON_RIGHT, NC_MOUSE_BUTTON_BACK, NC_MOUSE_BUTTON_FORWARD};
        int button = e->button.button - 1;
        if ((unsigned)button < NC_MOUSE_BUTTON_COUNT)
            s->buttons[order[button]] = e->button.down;
        s->mouse = nc_vec2(e->button.x, e->button.y);
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        s->wheel.x += e->wheel.x;
        s->wheel.y += e->wheel.y;
        break;
    }
}
#endif

NcToolWindow nc_open_tool_window(int width, int height, const char *title)
{
#ifdef NC_SDL3
    if (!nc.ready || width <= 0 || height <= 0)
        return (NcToolWindow){0};
    if (!nc__tool_video)
    {
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
        nc__tool_video = SDL_InitSubSystem(SDL_INIT_VIDEO);
        if (!nc__tool_video)
            return (NcToolWindow){0};
    }
    NcTool *t = calloc(1, sizeof *t);
    if (!t)
        return (NcToolWindow){0};
    t->window = SDL_CreateWindow(title ? title : "Nocturne tool", width, height, SDL_WINDOW_RESIZABLE);
    if (t->window)
    {
        t->native_id = SDL_GetWindowID(t->window);
        t->handle.id = ++nc__tool_serial;
        t->input.width = width;
        t->input.height = height;
        SDL_StartTextInput(t->window);
        t->next = nc__tools;
        nc__tools = t;
        return t->handle;
    }
    free(t);
#else
    (void)width; (void)height; (void)title;
#endif
    return (NcToolWindow){0};
}

void nc__poll_tools(void)
{
#ifdef NC_SDL3
    if (!nc__tool_video)
        return;
    for (NcTool *t = nc__tools; t; t = t->next)
    {
        t->input.text[0] = 0;
        t->input.wheel = (NcVec2){0};
    }
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        SDL_Window *window = SDL_GetWindowFromEvent(&event);
        for (NcTool *t = nc__tools; t; t = t->next)
        {
            if (event.type == SDL_EVENT_QUIT)
                t->input.close_requested = true;
            if (t->window == window)
                nc__tool_event(t, &event);
        }
    }
    for (NcTool *t = nc__tools; t; t = t->next)
    {
        SDL_GetWindowSize(t->window, &t->input.width, &t->input.height);
        t->input.focused = SDL_GetKeyboardFocus() == t->window;
    }
#endif
}

bool nc_tool_input(NcToolWindow handle, NcToolInput *out)
{
#ifdef NC_SDL3
    NcTool *t = nc__tool_lookup(handle);
    if (t && out)
    {
        *out = t->input;
        return true;
    }
#else
    (void)handle; (void)out;
#endif
    return false;
}

bool nc_present_tool_window(NcToolWindow handle, NcImage image)
{
#ifdef NC_SDL3
    NcTool *t = nc__tool_lookup(handle);
    if (!t || !image.pixels || image.width <= 0 || image.height <= 0 || image.width > INT_MAX / 4)
        return false;
    SDL_Surface *target = SDL_GetWindowSurface(t->window);
    if (!target)
        return false;
    SDL_Surface *source = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32,
                                                 image.pixels, image.width * 4);
    if (!source)
        return false;
    SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_NONE);
    bool ok = SDL_BlitSurfaceScaled(source, NULL, target, NULL, SDL_SCALEMODE_NEAREST);
    SDL_DestroySurface(source);
    return ok && SDL_UpdateWindowSurface(t->window);
#else
    (void)handle; (void)image;
    return false;
#endif
}

void nc_close_tool_window(NcToolWindow handle)
{
#ifdef NC_SDL3
    for (NcTool **link = &nc__tools; *link; link = &(*link)->next)
    {
        NcTool *t = *link;
        if (t->handle.id == handle.id)
        {
            *link = t->next;
            SDL_DestroyWindow(t->window);
            free(t);
            return;
        }
    }
#else
    (void)handle;
#endif
}

void nc__tools_shutdown(void)
{
#ifdef NC_SDL3
    while (nc__tools)
        nc_close_tool_window(nc__tools->handle);
    if (nc__tool_video)
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    nc__tool_video = false;
#endif
}
