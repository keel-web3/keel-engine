import hashlib, os, pathlib, shlex, shutil, subprocess, sys, tempfile
if len(sys.argv) != 5:
 raise SystemExit('usage: build-cemu.py SOURCE BUILD OUTPUT FINAL_NAME')
src,build,out=map(lambda p:pathlib.Path(p).resolve(),sys.argv[1:4])
final_name=sys.argv[4]
if not final_name or "/" in final_name or ":" in final_name or "$" in final_name or "," in final_name: raise SystemExit("unsupported Cemu output name")
if out.exists(): raise SystemExit('output already exists')
# This digest covers the pinned v2.6 source, its four pinned submodules and build scripts.
digest=hashlib.sha256(); count=0
for name in ('src','dependencies','cmake','CMakeLists.txt','vcpkg.json'):
 root=src/name
 if not root.exists(): continue
 for f in ([root] if root.is_file() else sorted(x for x in root.rglob('*') if x.is_file())):
  if f.is_symlink(): raise SystemExit('Cemu source must not contain symlinks')
  rel=f.relative_to(src).as_posix().encode(); digest.update(len(rel).to_bytes(4,'big')); digest.update(rel); digest.update(hashlib.sha256(f.read_bytes()).digest()); count+=1
if count != 1661 or digest.hexdigest() != '41538fdff2456d0cf667302cf347c162c895331843ab59abd4ec1bc8373cfc70':
 raise SystemExit('Cemu v2.6 source or submodules do not match the pinned capture source')
cache=(build/'CMakeCache.txt').read_text()
if f'CMAKE_HOME_DIRECTORY:INTERNAL={src}' not in cache.splitlines(): raise SystemExit('Cemu build belongs to a different source directory')
with tempfile.TemporaryDirectory(prefix='keel-cemu-',dir=out.parent) as temp:
 proto=pathlib.Path(temp)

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
 sub('renderer','\tconst sint32 pixelDataSize = screenshotWidth * screenshotHeight * 3;', '\tif (std::getenv("KEEL_CEMU_OUTPUT") && (screenshotWidth < 1 || screenshotHeight < 1 || screenshotWidth > 2048 || screenshotHeight > 2048)) std::_Exit(2);\n\tconst sint32 pixelDataSize = screenshotWidth * screenshotHeight * 3;')
 sub('renderer','\tSaveScreenshot(rgb_data, screenshotWidth, screenshotHeight, !padView);','\tif (std::getenv("KEEL_CEMU_OUTPUT")) KeelCemuFrame(rgb_data, screenshotWidth, screenshotHeight);\n\telse SaveScreenshot(rgb_data, screenshotWidth, screenshotHeight, !padView);')
 sub('system','InputManager::instance().apply_game_profile();','if (!std::getenv("KEEL_CEMU_OUTPUT")) InputManager::instance().apply_game_profile();')
 lines=subprocess.check_output(['ninja','-t','commands','CemuBin'],cwd=build,text=True).splitlines()
 objs={}
 for key,path in files.items():
  source=src/path
  line=next((x for x in lines if '-c' in shlex.split(x) and str(source) in shlex.split(x)),None)
  if not line:raise RuntimeError('missing command '+path)
  generated=proto/(key+'.cpp');generated.write_text(texts[key]);obj=proto/(key+'.o');dep=proto/(key+'.d')
  args=shlex.split(line)
  for flag,val in [('-o',str(obj)),('-MF',str(dep)),('-MT',str(obj))]:
   if flag in args:args[args.index(flag)+1]=val
  args[args.index('-c')+1]=str(generated);args += ['-I'+str(proto),'-I'+str(source.parent)]
  subprocess.run(args,cwd=build,check=True);objs[key]=obj
 subprocess.run(['c++','-std=c++20','-O2','-fPIC','-c',str(proto/'egl.cpp'),'-o',str(proto/'egl.o')],check=True)
 link_lines=(x.split('&&',1)[1].rsplit('&&',1)[0] if x.startswith(': &&') else x for x in reversed(lines))
 args=next(shlex.split(x) for x in link_lines if '-o' in shlex.split(x) and str(src/'bin/Cemu_release') in shlex.split(x))
 args[args.index('src/CMakeFiles/CemuBin.dir/main.cpp.o')]=str(objs['main'])
 args[args.index('-o')+1]=str(out)
 idx=args.index('src/Cafe/libCemuCafe.a');args[idx:idx]=[str(objs['renderer']),str(objs['canvas']),str(objs['system']),str(proto/'egl.o')]
 # Keep the build's library search paths for linking and dependency discovery,
 # while the published executable uses only its adjacent runtime bundle.
 library_dirs=[]
 for i,arg in enumerate(args):
  if arg == '-L': library_dirs.append(args[i+1])
  elif arg.startswith('-L'): library_dirs.append(arg[2:])
  elif arg.startswith('-Wl,-rpath,'): library_dirs.extend(arg[len('-Wl,-rpath,'):].split(':'))
  elif pathlib.Path(arg).is_absolute() and '.so' in pathlib.Path(arg).name: library_dirs.append(str(pathlib.Path(arg).parent))
 library_dirs=list(dict.fromkeys(p for p in library_dirs if p and pathlib.Path(p).is_dir()))
 args = [a for a in args if not a.startswith('-Wl,-rpath,')]
 args += ['-Wl,--disable-new-dtags', '-Wl,-rpath,$ORIGIN/'+final_name+'.libs', '-lEGL']
 if library_dirs: args.append('-Wl,-rpath-link,'+':'.join(library_dirs))
 subprocess.run(args,cwd=build,check=True)
 # Bundle only non-system shared libraries from the existing capture build.
 libs=out.parent/(final_name+'.libs'); libs.mkdir()
 dependency_env=os.environ.copy()
 dependency_env['LD_LIBRARY_PATH']=':'.join(library_dirs)
 found=subprocess.check_output(['ldd',str(out)],text=True,env=dependency_env)
 if 'not found' in found: raise SystemExit('Cemu runtime dependency missing: '+found)
 for line in found.splitlines():
  fields=line.split()
  if len(fields)<3 or fields[1] != '=>': continue
  name=fields[0]; path=pathlib.Path(fields[2]); resolved=path.resolve()
  if not path.is_file() or any(resolved.is_relative_to(pathlib.Path(base)) for base in ('/usr/lib','/lib','/lib64')): continue
  if '/' in name or path.stat().st_size > 128*1024*1024: raise SystemExit('invalid Cemu runtime dependency')
  shutil.copyfile(path,libs/name)
