// Capture-only EGL pbuffer: no window system connection or SDL video.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <cstdlib>
class KeelFlycastGL final : public GLGraphicsContext {
public:
    KeelFlycastGL() : GLGraphicsContext(nullptr, nullptr) {
        auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
        dpy = get ? get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
        EGLint major, minor, count;
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_API)) fail();
        EGLint attrs[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
        EGLConfig cfg;
        if (!eglChooseConfig(dpy,attrs,&cfg,1,&count) || count != 1) fail();
        EGLint size[] = {EGL_WIDTH,640,EGL_HEIGHT,480,EGL_NONE};
        surface = eglCreatePbufferSurface(dpy,cfg,size);
        EGLint contextAttrs[] = {EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_NONE};
        context = eglCreateContext(dpy,cfg,EGL_NO_CONTEXT,contextAttrs);
        if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(dpy,surface,surface,context)) fail();
        if (!gladLoadGL((GLADloadfunc)eglGetProcAddress) || !GLAD_GL_VERSION_3_0) fail();
        settings.display.width=640; settings.display.height=480;
        postInit();
    }
    ~KeelFlycastGL() override {
        preTerm(); eglMakeCurrent(dpy,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT) eglDestroyContext(dpy,context);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(dpy,surface);
        if (dpy != EGL_NO_DISPLAY) eglTerminate(dpy);
    }
    void swap() override { eglSwapBuffers(dpy,surface); }
private:
    [[noreturn]] void fail() { std::fprintf(stderr,"flycast capture: EGL pbuffer initialization failed: 0x%x\n",eglGetError()); std::_Exit(2); }
    EGLDisplay dpy=EGL_NO_DISPLAY; EGLSurface surface=EGL_NO_SURFACE; EGLContext context=EGL_NO_CONTEXT;
};
