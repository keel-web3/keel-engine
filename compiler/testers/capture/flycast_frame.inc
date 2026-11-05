// Runs on the renderer thread immediately after its real frame presentation.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>
static std::atomic<unsigned> keel_flycast_buttons{0};
unsigned KeelFlycastButtons() { return keel_flycast_buttons.load(); }
void KeelFlycastSetPad(unsigned frame) {
    static FILE* input=nullptr;
    if (!input) { const char* path=std::getenv("KEEL_FLYCAST_PADS"); if (!path || !(input=std::fopen(path,"rb"))) std::_Exit(2); }
    unsigned char b[2];
    if (std::fseek(input,long(frame)*2,SEEK_SET) || std::fread(b,1,2,input)!=2) std::_Exit(2);
    keel_flycast_buttons.store(unsigned(b[0]) | unsigned(b[1])<<8);
}
static void KeelFlycastFrame() {
    static unsigned frame=0; static size_t next=0; static bool initialized=false; static std::vector<unsigned> frames;
    if (!initialized) {
        initialized=true;
        if (!settings.platform.isConsole() || !config::UseReios) {
            std::fprintf(stderr,"flycast capture: Dreamcast HLE boot required\n"); std::_Exit(2);
        }
        const char* value=std::getenv("KEEL_FLYCAST_FRAMES");
        if (!value || !std::getenv("KEEL_FLYCAST_OUT")) std::_Exit(2);
        std::istringstream stream(value); std::string part;
        while (std::getline(stream,part,',')) {
            char* end=nullptr; unsigned long n=std::strtoul(part.c_str(),&end,10);
            if (part.empty() || *end || n>1000000 || (!frames.empty() && n<=frames.back())) std::_Exit(2);
            frames.push_back((unsigned)n);
        }
        if (frames.empty() || frames.size()>64) std::_Exit(2);
    }
    std::vector<u8> pixels; int width=0,height=0;
    if (!renderer || !renderer->GetLastFrame(pixels,width,height)) return;
    if (width<=0 || height<=0 || width>2048 || height>2048 || pixels.size()!=size_t(width)*height*3) std::_Exit(2);
    if (frame==frames[next]) {
        std::string path=std::string(std::getenv("KEEL_FLYCAST_OUT"))+"/frame-"+std::to_string(frame)+".ppm";
        FILE* f=std::fopen(path.c_str(),"wb");
        if (!f || std::fprintf(f,"P6\n%d %d\n255\n",width,height)<0 || std::fwrite(pixels.data(),1,pixels.size(),f)!=pixels.size() || std::fclose(f)) std::_Exit(2);
        if (++next==frames.size()) std::_Exit(0);
    }
    ++frame;
    KeelFlycastSetPad(frame);
}
