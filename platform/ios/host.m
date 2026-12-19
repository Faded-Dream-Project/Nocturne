/* UIKit stays on the main thread. The game's existing blocking loop owns
   the graphics context and receives input snapshots at frame boundaries. */
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#include "nc_internal.h"
#ifdef NC_GPU
#import <QuartzCore/CAMetalLayer.h>
#include "gpu/ios.h"
#elif defined(NC_ANGLE_METAL)
#import <QuartzCore/CAMetalLayer.h>
#include "egl_host.h"
#else
#include <dlfcn.h>
#import <OpenGLES/ES3/gl.h>
#import <OpenGLES/EAGL.h>
#endif

extern int nc_game_main(void);
static NSCondition *gate;
static BOOL active, started, suspended, finished, terminating;
static CGSize logicalSize;
static CGFloat pixelScale;
static CALayer *drawable;
static NcTouch pending[NC_MAX_TOUCHES];
static int pendingCount;
static int64_t nextID;
static NcVec2 lastPoint;
static BOOL tapped;
#if !defined(NC_ANGLE_METAL) && !defined(NC_GPU)
static void *symbols;
static EAGLContext *context;
static GLuint frame, color, depth;
#endif

@interface NocturneView : UIView
@property(nonatomic, strong) NSMapTable<UITouch *, NSNumber *> *contacts;
@end

@implementation NocturneView
+ (Class)layerClass
{
#if defined(NC_ANGLE_METAL) || defined(NC_GPU)
    return [CAMetalLayer class];
#else
    return [CAEAGLLayer class];
#endif
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    [gate lock];
    logicalSize = self.bounds.size;
    pixelScale = self.contentScaleFactor;
    [gate broadcast];
    [gate unlock];
}

- (void)change:(NSSet<UITouch *> *)touches down:(BOOL)down
{
    [gate lock];
    for (UITouch *touch in touches)
    {
        NSNumber *key = [self.contacts objectForKey:touch];
        if (!key)
        {
            if (!down || pendingCount >= NC_MAX_TOUCHES)
                continue;
            key = @(++nextID);
            [self.contacts setObject:key forKey:touch];
            pending[pendingCount++].id = key.longLongValue;
            tapped = YES;
        }
        CGPoint point = [touch locationInView:self];
        lastPoint = nc_vec2((float)point.x, (float)point.y);
        for (int i = 0; i < pendingCount; i++)
            if (pending[i].id == key.longLongValue)
            {
                pending[i].position = lastPoint;
                if (!down)
                {
                    pendingCount--;
                    memmove(pending+i, pending+i+1, (size_t)(pendingCount-i)*sizeof(NcTouch));
                }
                break;
            }
        if (!down)
            [self.contacts removeObjectForKey:touch];
    }
    [gate unlock];
}

- (void)touchesBegan:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self change:t down:YES]; }
- (void)touchesMoved:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self change:t down:YES]; }
- (void)touchesEnded:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self change:t down:NO]; }
- (void)touchesCancelled:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self change:t down:NO]; }
@end

#if !defined(NC_ANGLE_METAL) && !defined(NC_GPU)
static bool allocate_drawable(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, frame);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    if (![context renderbufferStorage:GL_RENDERBUFFER fromDrawable:(CAEAGLLayer *)drawable])
        return false;
    GLint width = 0, height = 0;
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &width);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
    nc.screen_fbo = frame;
    nc.fb_width = width;
    nc.fb_height = height;
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

GLFWglproc nc__native_proc(const char *name)
{
    return (GLFWglproc)(uintptr_t)dlsym(symbols, name);
}

#elif defined(NC_GPU)
CAMetalLayer *nc_ios_metal_layer(void)
{
    return (CAMetalLayer *)drawable;
}
#endif

#ifndef NC_ANGLE_METAL
void nc__native_vsync(bool enabled)
{
    (void)enabled; // iOS controls presentation timing.
}
#endif

static bool next_frame(void)
{
    [gate lock];
    while (!terminating && (!active || logicalSize.width < 1 || logicalSize.height < 1))
    {
        if (!suspended)
        {
            [gate unlock];
            if (nc.ready)
            {
                nc__native_pause(true);
#ifdef NC_GPU
                nc_metal_wait_idle();
#elif defined(NC_ANGLE_METAL)
                eglWaitClient();
#else
                glFinish();
#endif
            }
            [gate lock];
            suspended = YES;
            [gate broadcast];
            continue;
        }
        [gate wait];
    }
    if (terminating)
    {
        [gate unlock];
        return false;
    }
    suspended = NO;
    CGSize size = logicalSize;
    CGFloat scale = pixelScale;
    nc.touch_count = pendingCount;
    memcpy(nc.touches, pending, (size_t)pendingCount * sizeof(NcTouch));
    NcVec2 p = pendingCount ? pending[0].position : lastPoint;
    if (tapped)
        nc__native_pointer(p.x, p.y, true);
    tapped = NO;
    nc__native_pointer(p.x, p.y, pendingCount > 0);
    [gate unlock];
    int w = (int)size.width, h = (int)size.height;
    int pw = (int)(size.width*scale + 0.5), ph = (int)(size.height*scale + 0.5);
    if (w != nc.window_width || h != nc.window_height || pw != nc.fb_width || ph != nc.fb_height)
    {
        nc__native_resize(w, h, pw, ph);
#if !defined(NC_ANGLE_METAL) && !defined(NC_GPU)
        if (!allocate_drawable())
            return false;
#endif
    }
    nc__native_pause(false);
    return true;
}

bool nc__native_events(void)
{
    @autoreleasepool { return next_frame(); }
}

bool nc__native_open(int width, int height, unsigned int flags)
{
    (void)width;
    (void)height;
#ifdef NC_GPU
    (void)flags;
#elif defined(NC_ANGLE_METAL)
    if (!nc_egl_init(EGL_DEFAULT_DISPLAY, 0, flags) ||
        !nc_egl_attach((EGLNativeWindowType)(__bridge void *)drawable))
        return false;
#else
    (void)flags;
    // A process handle also works when strict POSIX headers hide Darwin extensions.
    symbols = dlopen(NULL, RTLD_LAZY);
    if (!symbols)
        return false;
    context = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    if (!context || ![EAGLContext setCurrentContext:context])
        return false;
    glGenFramebuffers(1, &frame);
    glGenRenderbuffers(1, &color);
    glGenRenderbuffers(1, &depth);
#endif
    return nc__native_events();
}

#ifndef NC_GPU
void nc__native_present(void)
{
    @autoreleasepool
    {
#ifdef NC_ANGLE_METAL
        if (!nc_egl_swap())
            nc.should_close = true;
#else
        glBindRenderbuffer(GL_RENDERBUFFER, color);
        if (![context presentRenderbuffer:GL_RENDERBUFFER])
            nc.should_close = true;
#endif
    }
}

#endif

void nc__native_close(void)
{
#ifdef NC_GPU
    // The device releases the layer before host teardown.
#elif defined(NC_ANGLE_METAL)
    nc_egl_close();
#else
    if (context)
    {
        glDeleteFramebuffers(1, &frame);
        glDeleteRenderbuffers(1, &color);
        glDeleteRenderbuffers(1, &depth);
        frame = color = depth = 0;
        [EAGLContext setCurrentContext:nil];
        context = nil;
    }
    if (symbols)
        dlclose(symbols);
    symbols = NULL;
#endif
}

@interface NocturneDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow *window;
@property(nonatomic, strong) NocturneView *view;
@end

@implementation NocturneDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
    gate = [[NSCondition alloc] init];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.view = [[NocturneView alloc] initWithFrame:self.window.bounds];
    self.view.contacts = [NSMapTable weakToStrongObjectsMapTable];
    self.view.multipleTouchEnabled = YES;
    self.view.contentScaleFactor = UIScreen.mainScreen.scale;
    self.view.layer.opaque = YES;
    drawable = self.view.layer;
    self.window.rootViewController = [[UIViewController alloc] init];
    self.window.rootViewController.view = self.view;
    [self.window makeKeyAndVisible];
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    return YES;
}

- (void)runGame:(id)sender
{
    @autoreleasepool
    {
        nc_game_main();
        nc_close_audio();
        nc_close_window();
        [gate lock];
        finished = YES;
        [gate broadcast];
        [gate unlock];
    }
}

- (void)applicationDidBecomeActive:(UIApplication *)application
{
    [gate lock];
    active = YES;
    [gate broadcast];
    [gate unlock];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        started = YES;
        [NSThread detachNewThreadSelector:@selector(runGame:) toTarget:self withObject:nil];
    });
}

- (void)applicationWillResignActive:(UIApplication *)application
{
    [gate lock];
    active = NO;
    pendingCount = 0;
    tapped = NO;
    [self.view.contacts removeAllObjects];
    [gate unlock];
}

- (void)applicationDidEnterBackground:(UIApplication *)application
{
    [gate lock];
    while (started && !finished && !suspended)
        [gate wait];
    [gate unlock];
}

- (void)applicationWillTerminate:(UIApplication *)application
{
    [gate lock];
    terminating = YES;
    [gate broadcast];
    [gate unlock];
}
@end

int main(int argc, char **argv)
{
    @autoreleasepool
    {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([NocturneDelegate class]));
    }
}
