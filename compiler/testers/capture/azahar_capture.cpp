// Capture-only Azahar 2126.2 frontend. It has no window or graphics context.
#include <atomic>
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
#include "core/frontend/input.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/image_interface.h"
#include "video_core/gpu.h"
#include "video_core/renderer_software/renderer_software.h"

// Buttons are supplied to the core through its ordinary HID input-device factory.
static std::atomic<unsigned> capture_buttons{0};
class CaptureButton final : public Input::ButtonDevice {
public:
    explicit CaptureButton(unsigned bit_) : bit(bit_) {}
    bool GetStatus() const override { return (capture_buttons.load() & (1u << bit)) != 0; }
private:
    unsigned bit;
};
class CaptureButtonFactory final : public Input::Factory<Input::ButtonDevice> {
public:
    std::unique_ptr<Input::ButtonDevice> Create(const Common::ParamPackage& params) override {
        return std::make_unique<CaptureButton>(params.Get("bit", 0));
    }
};
static std::vector<unsigned> pads;
static void SetPad(unsigned frame) {
    if (frame >= pads.size()) { std::fprintf(stderr, "azahar controller tape ended\n"); std::_Exit(2); }
    capture_buttons.store(pads[frame]);
}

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
        SetPad(frame);
    }
private:
    std::string output;
    std::vector<unsigned> wanted;
    size_t next = 0;
    unsigned frame = 0;
};

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-azahar-capture@3"); return 0; }
    if (argc < 5 || argc > 68) return 2;
    std::vector<unsigned> frames;
    for (int i = 4; i < argc; ++i) {
        char* end = nullptr; unsigned long n = std::strtoul(argv[i], &end, 10);
        if (!*argv[i] || *end || n > 1000000 || (!frames.empty() && n <= frames.back())) return 2;
        frames.push_back(static_cast<unsigned>(n));
    }
    const char* model = std::getenv("KEEL_AZAHAR_MODEL");
    const char* pad_path = std::getenv("KEEL_AZAHAR_PADS");
    if (!model || (std::string(model) != "3ds" && std::string(model) != "new3ds") || !pad_path) return 2;
    FILE* pad_file = std::fopen(pad_path, "rb");
    if (!pad_file) return 2;
    unsigned char bytes[2];
    while (std::fread(bytes, 1, 2, pad_file) == 2) {
        pads.push_back(unsigned(bytes[0]) | unsigned(bytes[1]) << 8);
        if (pads.size() > 1000001) return 2;
    }
    std::fclose(pad_file);
    if (pads.size() <= frames.back()) return 2;
    SetPad(0);
    Input::RegisterFactory<Input::ButtonDevice>("keel_capture", std::make_shared<CaptureButtonFactory>());
    const int bits[] = {0, 1, 10, 11, 6, 7, 5, 4, 9, 8, 3, 2, -1, -1, 14, 15};
    for (unsigned i = 0; i < sizeof(bits)/sizeof(bits[0]); ++i)
        Settings::values.current_input_profile.buttons[i] = bits[i] < 0 ? "engine:null" : "engine:keel_capture,bit:" + std::to_string(bits[i]);
    // Host-scheduled filesystem completions can move guest startup across video frames.
    Settings::values.async_fs_operations.SetValue(false);
    Settings::values.is_new_3ds.SetValue(std::string(model) == "new3ds");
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
