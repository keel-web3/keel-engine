// SDL's Metal driver asks for GPU family Apple3 and the Simulator's device says no, though it runs everything a phone's does here.
// This answers yes for that one family, on the Simulator only. A phone's build compiles to nothing.
#include <TargetConditionals.h>
#if TARGET_OS_SIMULATOR
#import <Metal/Metal.h>
#import <objc/runtime.h>

static BOOL (*keel_real_supports)(id, SEL, MTLGPUFamily);
static BOOL keel_supports(id self, SEL cmd, MTLGPUFamily family) {
  return family == MTLGPUFamilyApple3 ? YES : keel_real_supports(self, cmd, family);
}
extern "C" void keel_simulator_metal(void) {
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  Method method = class_getInstanceMethod([device class], @selector(supportsFamily:));
  if (method != nullptr) keel_real_supports = reinterpret_cast<decltype(keel_real_supports)>(method_setImplementation(method, reinterpret_cast<IMP>(keel_supports)));
}
#else
extern "C" void keel_simulator_metal(void) {}
#endif
