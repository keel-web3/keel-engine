#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <sstream>
static void KeelCemuFrame(const std::vector<uint8>& rgb, int width, int height) {
 static unsigned frame=0; static size_t next=0; static std::vector<unsigned> wanted;
 if (wanted.empty()) {
  const char* v=std::getenv("KEEL_CEMU_FRAMES"); if(!v || !std::getenv("KEEL_CEMU_OUTPUT"))std::_Exit(2);
  std::string spec(v); if (spec.empty() || spec.back() == ',') std::_Exit(2);
  std::istringstream in(spec); std::string part;
  while(std::getline(in,part,',')){char* end; unsigned long n=std::strtoul(part.c_str(),&end,10);if(part.empty()||part.find_first_not_of("0123456789")!=std::string::npos||*end||n>1000000||(!wanted.empty()&&n<=wanted.back()))std::_Exit(2);wanted.push_back(n);}
  if(wanted.empty()||wanted.size()>64)std::_Exit(2);
 }
 if(width<1||height<1||width>2048||height>2048||rgb.size()!=size_t(width)*height*3)std::_Exit(2);
 if(frame==wanted[next]){
  std::string name=std::string(std::getenv("KEEL_CEMU_OUTPUT"))+"/frame-"+std::to_string(frame)+".ppm";
  FILE* f=std::fopen(name.c_str(),"wb");
  if(!f||std::fprintf(f,"P6\n%d %d\n255\n",width,height)<0||std::fwrite(rgb.data(),1,rgb.size(),f)!=rgb.size()||std::fclose(f))std::_Exit(2);
  if(++next==wanted.size())std::_Exit(0);
 }
 ++frame;
}
