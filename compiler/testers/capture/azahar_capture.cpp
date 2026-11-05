// Capture-only Azahar 2126.2 frontend. It has no window or graphics context.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "common/settings.h"
#include "common/file_util.h"
#include "core/core.h"
#include "core/hle/service/service.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/image_interface.h"
#include "video_core/gpu.h"
#include "video_core/renderer_software/renderer_software.h"

class CaptureWindow final : public Frontend::EmuWindow {
public:
    explicit CaptureWindow(const char* out, std::vector<unsigned> frames)
        : output(out), wanted(std::move(frames)) {}
    void PollEvents() override {
        auto& renderer = static_cast<SwRenderer::RendererSoftware&>(Core::System::GetInstance().GPU().Renderer());
        const auto& top = renderer.Screen(VideoCore::ScreenId::TopLeft);
        const auto& bottom = renderer.Screen(VideoCore::ScreenId::Bottom);
        if (top.height != 400 || top.width != 240 || bottom.height != 320 || bottom.width != 240 ||
            top.pixels.size() != 400 * 240 * 4 || bottom.pixels.size() != 320 * 240 * 4) return;
        if (frame == wanted[next]) {
            std::string path = output + "/frame-" + std::to_string(frame) + ".ppm";
            FILE* f = std::fopen(path.c_str(), "wb");
            if (!f || std::fprintf(f, "P6\n400 480\n255\n") < 0) std::_Exit(2);
            const unsigned char black[3] = {};
            for (unsigned y = 0; y < 480; ++y) for (unsigned x = 0; x < 400; ++x) {
                const unsigned char* pixel = black;
                if (y < 240) pixel = top.pixels.data() + (y * 400 + x) * 4;
                else if (x >= 40 && x < 360) pixel = bottom.pixels.data() + ((y - 240) * 320 + x - 40) * 4;
                if (std::fwrite(pixel, 1, 3, f) != 3) std::_Exit(2);
            }
            if (std::fclose(f)) std::_Exit(2);
            if (++next == wanted.size()) std::_Exit(0);
        }
        ++frame;
    }
private:
    std::string output;
    std::vector<unsigned> wanted;
    size_t next = 0;
    unsigned frame = 0;
};

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-azahar-capture@1"); return 0; }
    if (argc < 5 || argc > 68) return 2;
    std::vector<unsigned> frames;
    for (int i = 4; i < argc; ++i) {
        char* end = nullptr; unsigned long n = std::strtoul(argv[i], &end, 10);
        if (!*argv[i] || *end || n > 1000000 || (!frames.empty() && n <= frames.back())) return 2;
        frames.push_back(static_cast<unsigned>(n));
    }
    FileUtil::SetUserPath(std::string(argv[3]) + "/");
    for (const auto& mod : Service::service_module_map) Settings::values.lle_modules.emplace(mod.name, false);
    Settings::values.graphics_api.SetValue(Settings::GraphicsAPI::Software);
    auto& system = Core::System::GetInstance();
    Frontend::RegisterDefaultApplets(system);
    system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
    CaptureWindow window(argv[2], std::move(frames));
    auto result = system.Load(window, argv[1]);
    if (result != Core::System::ResultStatus::Success) { std::fprintf(stderr, "azahar load failed: %d\n", int(result)); return 1; }
    system.RegisterCoreLoopThreadId();
    while (system.RunLoop() == Core::System::ResultStatus::Success) {}
    std::fprintf(stderr, "azahar run failed: %s\n", system.GetStatusDetails().c_str());
    return 1;
}
