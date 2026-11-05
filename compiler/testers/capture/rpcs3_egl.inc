// Capture-only RPCS3 EGL frontend; all pixels come from the real RSX texture.
#include "Emu/RSX/GSFrameBase.h"
#include "Emu/RSX/GL/GLGSRender.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>
class KeelCaptureFrame final : public GSFrameBase {
 struct Context { EGLContext context; EGLSurface surface; };
 EGLDisplay display = EGL_NO_DISPLAY;
 EGLConfig config{};
 EGLContext primary = EGL_NO_CONTEXT;
 mutable unsigned frame = 0;
 mutable size_t next = 0;
 std::vector<unsigned> requested;
 std::string output;
public:
 KeelCaptureFrame() {
  const char* out=std::getenv("KEEL_RPCS3_OUT"), *stops=std::getenv("KEEL_RPCS3_FRAMES");
  if(!out||!stops||!*stops||std::string(stops).back()==',')std::_Exit(2); output=out; std::string part; std::istringstream in(stops);
  while(std::getline(in,part,',')){char* end=nullptr;auto n=std::strtoul(part.c_str(),&end,10);if(part.empty()||part.find_first_not_of("0123456789")!=std::string::npos||*end||n>1000000||(!requested.empty()&&n<=requested.back()))std::_Exit(2);requested.push_back(n);}
  if(requested.empty()||requested.size()>64)std::_Exit(2);
  auto get_display=reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  if(!get_display)std::_Exit(2);display=get_display(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,nullptr);
  EGLint major,minor,n; const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
  if(display==EGL_NO_DISPLAY||!eglInitialize(display,&major,&minor)||!eglBindAPI(EGL_OPENGL_API)||!eglChooseConfig(display,attrs,&config,1,&n)||n!=1)std::_Exit(2);
 }
 ~KeelCaptureFrame() override { if(display!=EGL_NO_DISPLAY)eglTerminate(display); }
 void close() override {} void reset() override {} bool shown() override {return true;} void hide() override {} void show() override {} void toggle_fullscreen() override {}
 draw_context_t make_context() override {
  eglBindAPI(EGL_OPENGL_API); const EGLint sz[]={EGL_WIDTH,1280,EGL_HEIGHT,720,EGL_NONE}; const EGLint ca[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,EGL_NONE};
  auto* c=new Context{eglCreateContext(display,config,primary,ca),eglCreatePbufferSurface(display,config,sz)};
  if(c->context==EGL_NO_CONTEXT||c->surface==EGL_NO_SURFACE)std::_Exit(2);if(primary==EGL_NO_CONTEXT)primary=c->context;return c;
 }
 void delete_context(draw_context_t raw) override {if(!raw)return;auto* c=static_cast<Context*>(raw);eglDestroyContext(display,c->context);eglDestroySurface(display,c->surface);delete c;}
 void set_current(draw_context_t raw) override {if(!raw)std::_Exit(2);auto* c=static_cast<Context*>(raw);if(!eglBindAPI(EGL_OPENGL_API)||!eglMakeCurrent(display,c->surface,c->surface,c->context))std::_Exit(2);}
 void flip(draw_context_t raw,bool skip=false) override {if(!skip){auto* c=static_cast<Context*>(raw);eglSwapBuffers(display,c->surface);}}
 int client_width() override{return 1280;} int client_height() override{return 720;} f64 client_display_rate() override{return 60.0;} bool has_alpha() override{return false;}
 display_handle_t handle() const override {
#if defined(HAVE_X11)
  return std::pair<Display*,Window>{nullptr,0};
#elif defined(HAVE_WAYLAND)
  return std::pair<wl_display*,wl_surface*>{nullptr,nullptr};
#else
  return {};
#endif
 }
 bool can_consume_frame() const override{return true;}
 void present_frame(std::vector<u8>&& pixels,u32 pitch,u32 width,u32 height,bool bgra) const override {
  if(!width||!height||width>2048||height>2048||pitch<width*4||pixels.size()<size_t(pitch)*height)std::_Exit(2);
  if(frame==requested[next]){
   auto name=output+"/frame-"+std::to_string(frame)+".ppm";FILE* f=std::fopen(name.c_str(),"wb");if(!f||std::fprintf(f,"P6\n%u %u\n255\n",width,height)<0)std::_Exit(2);
   for(u32 y=0;y<height;++y)for(u32 x=0;x<width;++x){const u8* p=pixels.data()+size_t(y)*pitch+x*4;u8 rgb[]={p[bgra?2:0],p[1],p[bgra?0:2]};if(std::fwrite(rgb,1,3,f)!=3)std::_Exit(2);}
   if(std::fclose(f))std::_Exit(2);if(++next==requested.size())std::_Exit(0);
  }++frame;
 }
 void take_screenshot(std::vector<u8>&&,u32,u32,bool) override {}
 void update_title(double=0.0) override {}
};
