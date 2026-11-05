#!/usr/bin/env python3
"""Link an opt-in Flycast EGL capture host from the installed Ninja objects."""
import pathlib, shlex, subprocess, sys, tempfile
if len(sys.argv) != 4: raise SystemExit('usage: build-flycast.py SOURCE BUILD OUTPUT')
src, build, out = map(lambda x: pathlib.Path(x).resolve(), sys.argv[1:])
if out.exists(): raise SystemExit('output exists')
if subprocess.check_output(['git','-C',str(src),'rev-parse','HEAD'],text=True).strip() != '5aa091fde632fb332c8d8c34e280d62dc951954c': raise SystemExit('pinned Flycast source required')
files={'main':'core/linux-dist/main.cpp','sdl':'core/sdl/sdl.cpp','gl':'core/wsi/gl_context.cpp','render':'core/hw/pvr/Renderer_if.cpp','os':'core/oslib/oslib.cpp','maple':'core/hw/maple/maple_cfg.cpp'}
if subprocess.check_output(['git','-C',str(src),'status','--porcelain','--',*files.values()],text=True).strip(): raise SystemExit('Flycast capture source files are modified')
texts={k:(src/p).read_text() for k,p in files.items()}
def replace(k,old,new):
 if texts[k].count(old)!=1: raise SystemExit('unexpected Flycast source layout: '+k)
 texts[k]=texts[k].replace(old,new,1)
replace('main','int main(int argc, char* argv[])\n{','void KeelFlycastSetPad(unsigned);\n\nint main(int argc, char* argv[])\n{\n if (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-flycast-capture@1"); return 0; }')
replace('main','\tif (flycast_init(argc, argv))', '\tif (std::getenv("KEEL_FLYCAST_OUT")) KeelFlycastSetPad(0);\n\tif (flycast_init(argc, argv))')
replace('main','if (SDL_Init(SDL_INIT_VIDEO) != 0)','if (SDL_Init(std::getenv("KEEL_FLYCAST_OUT") ? SDL_INIT_EVENTS : SDL_INIT_VIDEO) != 0)')
texts['main']='#undef USE_BREAKPAD\n'+texts['main']
replace('sdl','void sdl_window_create()\n{','void sdl_window_create()\n{\n if (std::getenv("KEEL_FLYCAST_OUT")) { initRenderApi(); return; }')
replace('os','void os_SetupInput()\n{','void os_SetupInput()\n{\n if (std::getenv("KEEL_FLYCAST_OUT")) return;')
replace('gl','void GLGraphicsContext::Create(void *window, void *display)','#include "flycast_gl.inc"\n\nvoid GLGraphicsContext::Create(void *window, void *display)')
replace('gl','{\n#if defined(LIBRETRO)\n\tLibretroGraphicsContext::Create(window, display);','{\n if (std::getenv("KEEL_FLYCAST_OUT")) { new KeelFlycastGL(); return; }\n#if defined(LIBRETRO)\n\tLibretroGraphicsContext::Create(window, display);')
replace('maple','void MapleConfigMap::GetInput(PlainJoystickState* pjs)','unsigned KeelFlycastButtons();\n\nvoid MapleConfigMap::GetInput(PlainJoystickState* pjs)')
replace('maple','if (settings.platform.isConsole())\n\t{\n\t\tpjs->kcode = inputState.kcode;', 'if (settings.platform.isConsole())\n\t{\n\t\tpjs->kcode = (std::getenv("KEEL_FLYCAST_OUT") && playerNum() == 0) ? ~KeelFlycastButtons() : inputState.kcode;')
replace('render','class PvrMessageQueue', '#include "flycast_frame.inc"\n\nclass PvrMessageQueue')
replace('render','\t\tif (renderer->Present())\n\t\t{','\t\tif (renderer->Present())\n\t\t{\n            if (std::getenv("KEEL_FLYCAST_OUT")) KeelFlycastFrame();')
lines=subprocess.check_output(['ninja','-t','commands','flycast'],cwd=build,text=True).splitlines()
link=next((x for x in reversed(lines) if ' -o flycast ' in x),None)
if not link: raise SystemExit('existing Flycast build link command unavailable')
here=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='keel-flycast-',dir=out.parent) as tmp:
 tmp=pathlib.Path(tmp);objects={}
 for k,path in files.items():
  source=src/path;line=next((x for x in lines if ' -c '+str(source) in x),None)
  if not line: raise SystemExit('compile command unavailable: '+path)
  generated=tmp/(k+'.cpp');generated.write_text(texts[k]);obj=tmp/(k+'.o');dep=tmp/(k+'.d')
  args=shlex.split(line)
  while args and pathlib.Path(args[0]).name!='c++':args.pop(0)
  if not args:raise SystemExit('unsupported compiler command')
  for flag,value in [('-o',str(obj)),('-MF',str(dep)),('-MT',str(obj))]:
   if flag in args:args[args.index(flag)+1]=value
  args[args.index('-c')+1]=str(generated);args += ['-I'+str(here),'-I'+str(source.parent)]
  subprocess.run(args,cwd=build,check=True);objects[k]=obj
 line=link.split('&&',1)[1].rsplit('&&',1)[0] if link.startswith(': &&') else link
 args=shlex.split(line)
 for k,path in files.items():
  old='CMakeFiles/flycast.dir/'+path+'.o'
  args[args.index(old)]=str(objects[k])
 args[args.index('-o')+1]=str(out);args.append('-lEGL')
 subprocess.run(args,cwd=build,check=True)
