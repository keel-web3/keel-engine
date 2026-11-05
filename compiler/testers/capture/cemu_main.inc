#include "Cafe/HW/Latte/Renderer/OpenGL/OpenGLRenderer.h"
#include "Cafe/HW/Latte/Renderer/Renderer.h"
extern "C" bool KeelCemuInit();
class KeelCemuImpl final : public CafeSystem::SystemImplementation {
public:
 void CafeRecreateCanvas() override {}
};
static int KeelCemuMain(int argc,char** argv) {
 if(argc == 2 && std::string(argv[1]) == "--keel-capture-version") { std::puts("keel-cemu-experimental@1"); return 0; }
 if(argc != 3)return 2;
 std::set<fs::path> failed;
 const fs::path dir=fs::absolute(argv[2]);
 ActiveSettings::SetPaths(false,fs::absolute(argv[0]),dir,dir,dir,dir,failed);
 if(!failed.empty())return 2;
 g_config.SetFilename((dir/"settings.xml").generic_wstring());
 if(!KeelCemuInit()){std::fprintf(stderr,"Cemu EGL initialization failed\n");return 2;}
 CemuCommonInit();
 GetConfig().tv_device.clear(); GetConfig().pad_device.clear();
 static KeelCemuImpl impl; CafeSystem::SetImplementation(&impl);
 auto& win=gui_getWindowInfo(); win.width=1280;win.height=720;win.phys_width=1280;win.phys_height=720;win.dpi_scale=1.0;win.app_active=true;
 g_renderer=std::make_unique<OpenGLRenderer>();
 auto result=CafeSystem::PrepareForegroundTitleFromStandaloneRPX(fs::absolute(argv[1]));
 if(result!=CafeSystem::PREPARE_STATUS_CODE::SUCCESS){std::fprintf(stderr,"Cemu RPX load failed %d\n",int(result));return 1;}
 CafeSystem::LaunchForegroundTitle();
 for(;;)std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
