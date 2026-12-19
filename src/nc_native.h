#ifndef NC_NATIVE_H
#define NC_NATIVE_H

// A native host owns the display and keeps its graphics context current on
// the game thread. Event processing waits while the app is suspended.
bool nc__native_open(int width, int height, unsigned int flags);
bool nc__native_events(void);
void nc__native_present(void);
void nc__native_vsync(bool enabled);
void nc__native_close(void);
GLFWglproc nc__native_proc(const char *name);
double nc__native_time(void);
void nc__native_resize(int width, int height, int pixels_w, int pixels_h);
void nc__native_pause(bool paused);
void nc__native_audio(bool paused);
void nc__native_touch(int64_t id, float x, float y, bool down);
void nc__native_cancel_touches(void);
void nc__native_input(void);
void nc__native_reset(void);
void nc__native_key(NcKey key, bool pressed);
void nc__native_pointer(float x, float y, bool down);

#endif
