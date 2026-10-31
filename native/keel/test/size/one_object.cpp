// One generated object from its seed, and nothing else: links keel_bake and what it needs. Prints the object's digest, so a size
// report can't be of a program the linker emptied.
#include <cstdio>

#include "keel/codec.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/specimen.hpp"
#include "keel/specimen_read.hpp"

int main() {
  const char* text = R"({"version":2,"hue":30,"variation":0.04,"materials":[{"finish":"metal","screen":"bayer4","pattern":"none"}],"joints":[],
    "parts":[{"kind":"box","c":[0,0.2,0],"h":[0.2,0.2,0.2],"yaw":0,"lo":0},{"kind":"capsule","a":[0,0.4,0],"b":[0.3,0.5,0],"r":0.05}],
    "motion":{"action":"Still","period":1.6,"tracks":[]},"emitters":[],"dynamics":[]})";
  const keel::Program program = keel::read_specimen(keel::program_from_json(keel::json::parse(text)));
  const keel::CompiledObject object = keel::compile_object(program, "0x5eed");
  const auto& p = object.meshes[0].positions;
  std::printf("%s\n", keel::sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(p.data()), p.size() * 4)).c_str());
}
