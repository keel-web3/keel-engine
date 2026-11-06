// Bounded mobile requests and receipts, independent of either device's graphics backend.
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "keel/platform/mobile_capture.hpp"

int main(int argc, char** argv) {
  using namespace keel::platform::mobile_capture;
  assert(argc == 2);
  Request request;
  std::string why;
  assert(parse("0,60,1000000", "640", "360", request, why));
  assert(request.ticks.size() == 3 && request.ticks[0] == 0 && request.ticks[2] == 1000000);
  for (const char* bad : {"", "0,", ",0", "0,0", "1,0", "-1", "1000001", "1x", "999999999999999999999"}) {
    why.clear();
    assert(!parse(bad, "640", "360", request, why) && !why.empty());
  }
  for (const char* bad : {"", "0", "4097", "-1", "1x"}) assert(!parse("0", bad, "360", request, why));
  assert(parse("0,1", "4096", "4096", request, why) && request.ticks.size() == 2);
  std::string ticks;
  for (int i = 0; i < 1001; ++i) ticks += (i ? "," : "") + std::to_string(i);
  assert(!parse(ticks, "1", "1", request, why));
  assert(!parse("0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16", "4096", "4096", request, why));
  assert(basename("input.json") && !basename("") && !basename("..") && !basename("../x") && !basename("a\\b"));
  assert(json_string("a\n\"\\") == "\"a\\u000a\\\"\\\\\"");
  const auto input = std::filesystem::path(argv[1]) / "input.json";
  std::string loaded;
  assert(!read_input(input, loaded, why));
  { std::ofstream out(input, std::ios::binary); out << "{}"; }
  assert(read_input(input, loaded, why) && loaded == "{}");
  { std::ofstream out(input, std::ios::binary); out.seekp(8 * 1024 * 1024); out.put('x'); }
  assert(!read_input(input, loaded, why) && loaded.empty());
  std::filesystem::remove(input);
  Receipt receipt;
  assert(parse("0,60", "640", "360", receipt.request, why));
  receipt.target = "ios", receipt.renderer = "Metal", receipt.frames = {0, 60};
  assert(receipt.write(argv[1], why));
  std::ifstream in(std::filesystem::path(argv[1]) / "capture.json", std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), {});
  assert(text == receipt.json() && text.find("frame-0.png") != std::string::npos && text.find("\"ok\":true") != std::string::npos);
  receipt.error = "cannot draw";
  assert(receipt.json().find("\"ok\":false") != std::string::npos);
}
