// Opt-in frame capture on the existing melonDS 1.1 software core.
#include <NDS.h>
#include <NDSCart.h>
#include <Args.h>
#include <GPU.h>
#include <GPU3D_Soft.h>
#include <SPU.h>
#include <Platform.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace melonDS;

// What melonDS asks of a frontend. This tester has no disk, net, camera, mic or addon, so these are all empty.
namespace melonDS::Platform {
struct FileHandle { FILE* f; };
void SignalStop(StopReason, void*) {}
std::string GetLocalFilePath(const std::string& n) { return n; }
FileHandle* OpenFile(const std::string&, FileMode) { return nullptr; }
FileHandle* OpenLocalFile(const std::string&, FileMode) { return nullptr; }
bool FileExists(const std::string&) { return false; }
bool LocalFileExists(const std::string&) { return false; }
bool CheckFileWritable(const std::string&) { return false; }
bool CheckLocalFileWritable(const std::string&) { return false; }
bool CloseFile(FileHandle*) { return true; }
bool IsEndOfFile(FileHandle*) { return true; }
bool FileReadLine(char*, int, FileHandle*) { return false; }
u64 FilePosition(FileHandle*) { return 0; }
bool FileSeek(FileHandle*, s64, FileSeekOrigin) { return false; }
void FileRewind(FileHandle*) {}
u64 FileRead(void*, u64, u64, FileHandle*) { return 0; }
bool FileFlush(FileHandle*) { return true; }
u64 FileWrite(const void*, u64, u64, FileHandle*) { return 0; }
u64 FileWriteFormatted(FileHandle*, const char*, ...) { return 0; }
u64 FileLength(FileHandle*) { return 0; }
void Log(LogLevel, const char*, ...) {}
struct Thread { std::thread t; };
Thread* Thread_Create(std::function<void()> f) { return new Thread{std::thread(std::move(f))}; }
void Thread_Free(Thread* t) { delete t; }
void Thread_Wait(Thread* t) { t->t.join(); }
struct Semaphore { int n = 0; };
Semaphore* Semaphore_Create() { return new Semaphore; }
void Semaphore_Free(Semaphore* s) { delete s; }
void Semaphore_Reset(Semaphore*) {}
void Semaphore_Wait(Semaphore*) {}
bool Semaphore_TryWait(Semaphore*, int) { return true; }
void Semaphore_Post(Semaphore*, int) {}
struct Mutex { std::mutex m; };
Mutex* Mutex_Create() { return new Mutex; }
void Mutex_Free(Mutex* m) { delete m; }
void Mutex_Lock(Mutex* m) { m->m.lock(); }
void Mutex_Unlock(Mutex* m) { m->m.unlock(); }
bool Mutex_TryLock(Mutex* m) { return m->m.try_lock(); }
void Sleep(u64) {}
u64 GetMSCount() { return 0; }
u64 GetUSCount() { return 0; }
void WriteNDSSave(const u8*, u32, u32, u32, void*) {}
void WriteGBASave(const u8*, u32, u32, u32, void*) {}
void WriteFirmware(const Firmware&, u32, u32, void*) {}
void WriteDateTime(int, int, int, int, int, int, void*) {}
void MP_Begin(void*) {}
void MP_End(void*) {}
int MP_SendPacket(u8*, int, u64, void*) { return 0; }
int MP_RecvPacket(u8*, u64*, void*) { return 0; }
int MP_SendCmd(u8*, int, u64, void*) { return 0; }
int MP_SendReply(u8*, int, u64, u16, void*) { return 0; }
int MP_SendAck(u8*, int, u64, void*) { return 0; }
int MP_RecvHostPacket(u8*, u64*, void*) { return 0; }
u16 MP_RecvReplies(u8*, u64, u16, void*) { return 0; }
int Net_SendPacket(u8*, int, void*) { return 0; }
int Net_RecvPacket(u8*, void*) { return 0; }
void Camera_Start(int, void*) {}
void Camera_Stop(int, void*) {}
void Camera_CaptureFrame(int, u32*, int, int, bool, void*) {}
void Mic_Start(void*) {}
void Mic_Stop(void*) {}
int Mic_ReadInput(s16*, int, void*) { return 0; }
struct AACDecoder {};
AACDecoder* AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder*) {}
bool AAC_Configure(AACDecoder*, int, int) { return false; }
bool AAC_DecodeFrame(AACDecoder*, const void*, int, void*, int) { return false; }
bool Addon_KeyDown(KeyType, void*) { return false; }
void Addon_RumbleStart(u32, void*) {}
void Addon_RumbleStop(void*) {}
float Addon_MotionQuery(MotionQueryType, void*) { return 0; }
struct DynamicLibrary {};
DynamicLibrary* DynamicLibrary_Load(const char*) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary*) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary*, const char*) { return nullptr; }
}

namespace {
std::vector<u8> slurp(const char* path) {
  std::vector<u8> out;
  FILE* f = fopen(path, "rb");
  if(!f) return out;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  out.resize(size);
  if(fread(out.data(), 1, size, f) != size_t(size)) out.clear();
  fclose(f);
  return out;
}
}  // namespace

int main(int argc, char** argv) {
  if(argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-melonds-capture@2"); fflush(stdout); _exit(0); }
  if(argc < 5) {
    fprintf(stderr, "usage: melonds_capture ROM DIR PADS|- FRAME...\n");
    return 2;
  }
  std::string out = argv[2];
  std::vector<u32> wanted;
  for(int i = 4; i < argc; i++) wanted.push_back(u32(strtoul(argv[i], nullptr, 10)));
  std::vector<u8> pads;
  if(std::string(argv[3]) != "-") { pads = slurp(argv[3]); if(pads.empty()) return fprintf(stderr, "invalid pad tape\n"), 2; }
  std::vector<u8> rom = slurp(argv[1]);
  auto cart = NDSCart::ParseROM(rom.data(), u32(rom.size()), nullptr, std::nullopt);
  if(!cart) {
    fprintf(stderr, "melonDS can't parse %s\n", argv[1]);
    return 2;
  }
  NDSArgs args;
  // Far too big for the stack.
  NDS& nds = *new NDS(std::move(args), nullptr);
  nds.GPU.SetRenderer3D(std::make_unique<SoftRenderer>());
  nds.Reset();
  nds.SetNDSCart(std::move(cart));
  nds.SetupDirectBoot("game.nds");
  nds.Start();
  u32 frame = 0;
  for(u32 wanted_frame : wanted) {
    while(frame <= wanted_frame) {
      if(!pads.empty()) {
        size_t pos = size_t(frame) * 2;
        if(pos + 2 > pads.size()) { fprintf(stderr, "controller tape ended\n"); _exit(2); }
        nds.SetKeyMask((~(u32(pads[pos]) | u32(pads[pos+1]) << 8)) & 0xfff);
      }
      nds.RunFrame(); ++frame;
    }
    const u32* top = nds.GPU.Framebuffer[nds.GPU.FrontBuffer][0].get();
    const u32* bottom = nds.GPU.Framebuffer[nds.GPU.FrontBuffer][1].get();
    FILE* f = fopen((out + "/frame-" + std::to_string(wanted_frame) + ".ppm").c_str(), "wb");
    if(!f) { fprintf(stderr, "cannot write frame\n"); _exit(2); }
    bool ok = fprintf(f, "P6\n256 384\n255\n") > 0;
    for(int screen = 0; screen < 2; screen++) {
      const u32* pixels = screen == 0 ? top : bottom;
      for(int i = 0; i < 256 * 192; i++) {
        u8 rgb[3] = {u8(pixels[i] >> 16), u8(pixels[i] >> 8), u8(pixels[i])};
        if(fwrite(rgb, 1, 3, f) != 3) ok = false;
      }
    }
    if(fclose(f) || !ok) { fprintf(stderr, "cannot write frame\n"); _exit(2); }
  }
  fflush(stdout); fflush(stderr); _exit(0);
}
