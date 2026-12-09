// Minimal EGL stubs for devkitPro's static switch-sdl2 (libSDL2.a).
// libSDL2's unused Switch EGL/GLES video driver references these symbols, which
// would otherwise pull in switch-mesa (libEGL.a, libGLESv2.a, libglapi.a) and
// clash with vendored uam's Mesa 19 symbols.
#include <stddef.h>

typedef void* EGLDisplay;
typedef void* EGLSurface;
typedef void* EGLContext;
typedef void* EGLConfig;
typedef void* EGLNativeDisplayType;
typedef void* EGLNativeWindowType;
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef int EGLint;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);

#define EGL_FALSE 0
#define EGL_SUCCESS 0x3000
#define EGL_NONE 0x3038

EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id) {
    (void)display_id;
    return NULL;
}

EGLDisplay eglGetPlatformDisplay(EGLenum platform, void* native_display, const EGLint* attrib_list) {
    (void)platform;
    (void)native_display;
    (void)attrib_list;
    return NULL;
}

EGLBoolean eglInitialize(EGLDisplay dpy, EGLint* major, EGLint* minor) {
    (void)dpy;
    if (major) *major = 0;
    if (minor) *minor = 0;
    return EGL_FALSE;
}

EGLBoolean eglTerminate(EGLDisplay dpy) {
    (void)dpy;
    return EGL_FALSE;
}

EGLint eglGetError(void) {
    return EGL_SUCCESS;
}

const char* eglQueryString(EGLDisplay dpy, EGLint name) {
    (void)dpy;
    (void)name;
    return "";
}

EGLBoolean eglBindAPI(EGLenum api) {
    (void)api;
    return EGL_FALSE;
}

EGLenum eglQueryAPI(void) {
    return EGL_NONE;
}

EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint* attrib_list, EGLConfig* configs, EGLint config_size,
                           EGLint* num_config) {
    (void)dpy;
    (void)attrib_list;
    (void)configs;
    (void)config_size;
    if (num_config) *num_config = 0;
    return EGL_FALSE;
}

EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint* value) {
    (void)dpy;
    (void)config;
    (void)attribute;
    if (value) *value = 0;
    return EGL_FALSE;
}

EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint* attrib_list) {
    (void)dpy;
    (void)config;
    (void)win;
    (void)attrib_list;
    return NULL;
}

EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint* attrib_list) {
    (void)dpy;
    (void)config;
    (void)attrib_list;
    return NULL;
}

EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface) {
    (void)dpy;
    (void)surface;
    return EGL_FALSE;
}

EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context, const EGLint* attrib_list) {
    (void)dpy;
    (void)config;
    (void)share_context;
    (void)attrib_list;
    return NULL;
}

EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx) {
    (void)dpy;
    (void)ctx;
    return EGL_FALSE;
}

EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    (void)dpy;
    (void)draw;
    (void)read;
    (void)ctx;
    return EGL_FALSE;
}

EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    (void)dpy;
    (void)surface;
    return EGL_FALSE;
}

EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval) {
    (void)dpy;
    (void)interval;
    return EGL_FALSE;
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* procname) {
    (void)procname;
    return NULL;
}

EGLBoolean eglWaitGL(void) {
    return EGL_FALSE;
}

EGLBoolean eglWaitNative(EGLint engine) {
    (void)engine;
    return EGL_FALSE;
}
