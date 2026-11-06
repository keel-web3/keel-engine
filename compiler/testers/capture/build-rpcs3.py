#!/usr/bin/env python3
"""Link a capture-only frontend to the pinned RPCS3 interpreter build."""
import hashlib, os, pathlib, shlex, shutil, subprocess, sys, tempfile
if len(sys.argv) != 5:
 raise SystemExit('usage: build-rpcs3.py SOURCE BUILD OUTPUT FINAL_NAME')
src,build,out=map(lambda p:pathlib.Path(p).resolve(),sys.argv[1:4]); final_name=sys.argv[4]
if out.exists(): raise SystemExit('output already exists')
if not final_name or any(c in final_name for c in '/:$,'): raise SystemExit('unsupported RPCS3 output name')
digest=hashlib.sha256(); count=0
for name in ('rpcs3','Utilities','3rdparty','bin/Icons','bin/fonts','buildfiles','CMakeLists.txt'):
 root=src/name
 if not root.exists(): continue
 for f in ([root] if root.is_file() else sorted(x for x in root.rglob('*') if x.is_file() or x.is_symlink())):
  rel=f.relative_to(src).as_posix().encode(); digest.update(len(rel).to_bytes(4,'big')); digest.update(rel)
  data=(b'L'+os.readlink(f).encode()) if f.is_symlink() else b'F'+hashlib.sha256(f.read_bytes()).digest()
  digest.update(len(data).to_bytes(4,'big')); digest.update(data); count+=1
if count != 15074 or digest.hexdigest() != '42159bbde421937c4e627caa43488fc7bd15cc243cab57d63afd1ad40216ccdb':
 raise SystemExit('RPCS3 source or submodules do not match the pinned capture source')
cache=(build/'CMakeCache.txt').read_text().splitlines()
if f'CMAKE_HOME_DIRECTORY:INTERNAL={src}' not in cache or 'WITH_LLVM:BOOL=OFF' not in cache:
 raise SystemExit('RPCS3 build must belong to this source and use the interpreter')
here=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='keel-rpcs3-',dir=out.parent) as temp:
 tmp=pathlib.Path(temp); (tmp/'rpcs3_capture.inc').write_bytes((here/'rpcs3_egl.inc').read_bytes())
 files={'main':'rpcs3/main.cpp','headless':'rpcs3/headless_application.cpp','present':'rpcs3/Emu/RSX/GL/GLPresent.cpp','system':'rpcs3/Emu/System.cpp'}
 texts={k:(src/p).read_text() for k,p in files.items()}
 def change(k,a,b):
  if texts[k].count(a)!=1: raise RuntimeError('unexpected RPCS3 source marker '+repr(a))
  texts[k]=texts[k].replace(a,b,1)
 change('main','int main(int argc, char** argv)\n{','int main(int argc, char** argv)\n{\n if (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { std::puts("keel-rpcs3-capture@1"); return 0; }')
 change('headless','#include <clocale>','#include <clocale>\n#include "rpcs3_capture.inc"')
 change('headless','\t\tcase video_renderer::opengl:\n\t\tcase video_renderer::vulkan:', '\t\tcase video_renderer::opengl:\n\t\t\tif (std::getenv("KEEL_RPCS3_OUT")) { g_fxo->init<rsx::thread, named_thread<GLGSRender>>(ar); break; }\n\t\t\t[[fallthrough]];\n\t\tcase video_renderer::vulkan:')
 change('headless','g_emu_callbacks.get_gs_frame = []() -> std::unique_ptr<GSFrameBase>\n\t{', 'g_emu_callbacks.get_gs_frame = []() -> std::unique_ptr<GSFrameBase>\n\t{\n        if (std::getenv("KEEL_RPCS3_OUT")) return std::make_unique<KeelCaptureFrame>();')
 change('present','if (user_asked_for_screenshot || (g_recording_mode != recording_mode::stopped && m_frame->can_consume_frame()))','if (std::getenv("KEEL_RPCS3_OUT") || user_asked_for_screenshot || (g_recording_mode != recording_mode::stopped && m_frame->can_consume_frame()))')
 change('system','\t\tif (g_cfg.video.renderer != video_renderer::null)', '\t\tif (!std::getenv("KEEL_RPCS3_OUT") && g_cfg.video.renderer != video_renderer::null)')
 lines=subprocess.check_output(['ninja','-t','commands','rpcs3'],cwd=build,text=True).splitlines(); objects={}
 for name,path in files.items():
  source=src/path
  line=next((x for x in lines if '-c' in shlex.split(x) and str(source) in shlex.split(x)),None)
  if not line: raise SystemExit('missing RPCS3 build command '+path)
  args=shlex.split(line); obj=tmp/(name+'.o'); generated=tmp/(name+'.cpp'); generated.write_text(texts[name])
  for flag,value in [('-o',str(obj)),('-MF',str(tmp/(name+'.d'))),('-MT',str(obj))]:
   if flag in args:args[args.index(flag)+1]=value
  args[args.index('-c')+1]=str(generated);args.extend(['-I'+str(source.parent),'-I'+str(tmp)])
  subprocess.run(args,cwd=build,check=True);objects[name]=obj
 line=next(x for x in reversed(lines) if ' -o bin/rpcs3 ' in x)
 line=line.split('&&')[1] if line.startswith(': &&') else line; args=shlex.split(line)
 args[args.index('rpcs3/CMakeFiles/rpcs3.dir/main.cpp.o')]=str(objects['main'])
 args[args.index('-o')+1]=str(out); i=args.index('rpcs3/librpcs3_lib.a')
 args[i:i]=[str(objects[n]) for n in ('headless','present','system')]
 # Reuse the pinned build's search paths without retaining them in the
 # published binary or relying on the caller's library environment.
 library_dirs=[]
 for i,arg in enumerate(args):
  if arg == '-L': library_dirs.append(args[i+1])
  elif arg.startswith('-L'): library_dirs.append(arg[2:])
  elif arg.startswith('-Wl,-rpath,'): library_dirs.extend(arg[len('-Wl,-rpath,'):].split(':'))
  elif pathlib.Path(arg).is_absolute() and '.so' in pathlib.Path(arg).name: library_dirs.append(str(pathlib.Path(arg).parent))
 for line in cache:
  if line.startswith(('CMAKE_PREFIX_PATH:', 'CMAKE_LIBRARY_PATH:')):
   for path in line.split('=',1)[1].split(';'):
    if path: library_dirs.extend((path,str(pathlib.Path(path)/'lib')))
 library_dirs=list(dict.fromkeys(p for p in library_dirs if p and pathlib.Path(p).is_dir()))
 args=[a for a in args if not a.startswith('-Wl,-rpath,')]
 args[1:1]=['-L'+p for p in library_dirs]
 args += ['-Wl,--disable-new-dtags','-Wl,-rpath,$ORIGIN/'+final_name+'.libs','3rdparty/ffmpeg/lib/libavutil.a','-lEGL']
 if library_dirs: args.append('-Wl,-rpath-link,'+':'.join(library_dirs))
 subprocess.run(args,cwd=build,check=True)
 libs=out.parent/(final_name+'.libs');libs.mkdir()
 dependency_env=os.environ.copy();dependency_env['LD_LIBRARY_PATH']=':'.join(library_dirs)
 result=subprocess.check_output(['ldd',str(out)],text=True,env=dependency_env)
 if 'not found' in result:raise SystemExit('RPCS3 runtime dependency missing: '+result)
 for line in result.splitlines():
  fields=line.split()
  if len(fields)<3 or fields[1]!='=>':continue
  name=fields[0];path=pathlib.Path(fields[2]);real=path.resolve()
  if not path.is_file() or any(real.is_relative_to(pathlib.Path(base)) for base in ('/usr/lib','/lib','/lib64')):continue
  if '/' in name or path.stat().st_size>256*1024*1024:raise SystemExit('invalid RPCS3 runtime dependency')
  shutil.copyfile(path,libs/name)
 resources=out.parent/(final_name+'.resources');resources.mkdir()
 for name in ('Icons','fonts'):shutil.copytree(src/'bin'/name,resources/name,symlinks=False)
