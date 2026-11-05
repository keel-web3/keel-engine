#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
static EGLDisplay d=EGL_NO_DISPLAY;
static EGLSurface s=EGL_NO_SURFACE;
static EGLContext c=EGL_NO_CONTEXT;
extern "C" bool KeelCemuInit() {
 auto f=reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
 d=f?f(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr):EGL_NO_DISPLAY;
 EGLint a,b,n; EGLConfig cfg;
 if(d==EGL_NO_DISPLAY || !eglInitialize(d,&a,&b) || !eglBindAPI(EGL_OPENGL_API)) return false;
 EGLint at[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
 if(!eglChooseConfig(d,at,&cfg,1,&n)||n!=1)return false;
 EGLint sz[]={EGL_WIDTH,1280,EGL_HEIGHT,720,EGL_NONE};
 s=eglCreatePbufferSurface(d,cfg,sz);
 EGLint ca[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR,EGL_NONE};
 c=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ca);
 return s!=EGL_NO_SURFACE && c!=EGL_NO_CONTEXT;
}
extern "C" bool KeelCemuMakeCurrent(){return eglMakeCurrent(d,s,s,c);}
extern "C" void KeelCemuSwap(){eglSwapBuffers(d,s);}
