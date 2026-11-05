import pathlib, shlex, subprocess, sys
if len(sys.argv) != 5:
 raise SystemExit('usage: build-cemu-experimental.py SOURCE BUILD SCRATCH OUTPUT')
src,build,proto,out=map(lambda p:pathlib.Path(p).resolve(),sys.argv[1:])
if out.exists(): raise SystemExit('output already exists')
proto.mkdir(parents=True,exist_ok=True)
here=pathlib.Path(__file__).resolve().parent
for name in ('egl.cpp','main.inc','frame.inc'):
 (proto/name).write_bytes((here/('cemu_'+name)).read_bytes())
files={'main':'src/main.cpp','canvas':'src/gui/canvas/OpenGLCanvas.cpp','renderer':'src/Cafe/HW/Latte/Renderer/OpenGL/OpenGLRenderer.cpp','system':'src/Cafe/CafeSystem.cpp'}
texts={k:(src/p).read_text() for k,p in files.items()}
def sub(k,a,b):
 if texts[k].count(a)!=1:raise RuntimeError(f'unexpected marker {k}: {a!r}')
 texts[k]=texts[k].replace(a,b,1)
sub('main','int main(int argc, char *argv[])\n{','#include "main.inc"\n\nint main(int argc, char *argv[])\n{\n if (std::getenv("KEEL_CEMU_OUTPUT") || (argc == 2 && std::string(argv[1]) == "--keel-capture-version")) return KeelCemuMain(argc,argv);')
sub('main','\tInputManager::instance().load();','\tif (!std::getenv("KEEL_CEMU_OUTPUT")) InputManager::instance().load();')
sub('canvas','bool GLCanvas_MakeCurrent(bool padView)\n{','extern "C" bool KeelCemuMakeCurrent();\nextern "C" void KeelCemuSwap();\nbool GLCanvas_MakeCurrent(bool padView)\n{\n if (std::getenv("KEEL_CEMU_OUTPUT")) return KeelCemuMakeCurrent();')
sub('canvas','void GLCanvas_SwapBuffers(bool swapTV, bool swapDRC)\n{','void GLCanvas_SwapBuffers(bool swapTV, bool swapDRC)\n{\n if (std::getenv("KEEL_CEMU_OUTPUT")) { KeelCemuSwap(); return; }')
sub('renderer','void OpenGLRenderer::HandleScreenshotRequest(LatteTextureView* texView, bool padView)','#include "frame.inc"\n\nvoid OpenGLRenderer::HandleScreenshotRequest(LatteTextureView* texView, bool padView)')
sub('renderer','\tconst bool hasScreenshotRequest = gui_hasScreenshotRequest();','\tif (std::getenv("KEEL_CEMU_OUTPUT") && padView) return;\n\tconst bool hasScreenshotRequest = std::getenv("KEEL_CEMU_OUTPUT") || gui_hasScreenshotRequest();')
sub('renderer','\tSaveScreenshot(rgb_data, screenshotWidth, screenshotHeight, !padView);','\tif (std::getenv("KEEL_CEMU_OUTPUT")) KeelCemuFrame(rgb_data, screenshotWidth, screenshotHeight);\n\telse SaveScreenshot(rgb_data, screenshotWidth, screenshotHeight, !padView);')
sub('system','InputManager::instance().apply_game_profile();','if (!std::getenv("KEEL_CEMU_OUTPUT")) InputManager::instance().apply_game_profile();')
lines=subprocess.check_output(['ninja','-t','commands','CemuBin'],cwd=build,text=True).splitlines()
objs={}
for key,path in files.items():
 source=src/path;line=next((x for x in lines if ' -c '+str(source) in x),None)
 if not line:raise RuntimeError('missing command '+path)
 generated=proto/(key+'.cpp');generated.write_text(texts[key]);obj=proto/(key+'.o');dep=proto/(key+'.d')
 args=shlex.split(line)
 for flag,val in [('-o',str(obj)),('-MF',str(dep)),('-MT',str(obj))]:
  if flag in args:args[args.index(flag)+1]=val
 args[args.index('-c')+1]=str(generated);args += ['-I'+str(proto),'-I'+str(source.parent)]
 subprocess.run(args,cwd=build,check=True);objs[key]=obj
subprocess.run(['c++','-std=c++20','-O2','-fPIC','-c',str(proto/'egl.cpp'),'-o',str(proto/'egl.o')],check=True)
line=next(x for x in reversed(lines) if ' -o '+str(src/'bin/Cemu_release')+' ' in x)
line=line.split('&&',1)[1].rsplit('&&',1)[0] if line.startswith(': &&') else line
args=shlex.split(line)
args[args.index('src/CMakeFiles/CemuBin.dir/main.cpp.o')]=str(objs['main'])
args[args.index('-o')+1]=str(out)
idx=args.index('src/Cafe/libCemuCafe.a');args[idx:idx]=[str(objs['renderer']),str(objs['canvas']),str(objs['system']),str(proto/'egl.o')]
args.append('-lEGL')
subprocess.run(args,cwd=build,check=True)
