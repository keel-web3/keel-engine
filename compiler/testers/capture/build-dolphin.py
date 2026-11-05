#!/usr/bin/env python3
"""Build a capture-only Dolphin host from the installed pinned Ninja build."""
import pathlib, shlex, subprocess, sys, tempfile
if len(sys.argv) != 4: raise SystemExit('usage: build-dolphin.py SOURCE BUILD OUTPUT')
src, build, out = map(lambda x: pathlib.Path(x).resolve(), sys.argv[1:])
if out.exists(): raise SystemExit('output exists')
if subprocess.check_output(['git','-C',str(src),'rev-parse','HEAD'],text=True).strip() != 'f84df02055ab9610feec48e65648cac5a3c098fa': raise SystemExit('pinned Dolphin 2609 source required')
here = pathlib.Path(__file__).resolve().parent
files = {'vi':'Source/Core/Core/HW/VideoInterface.cpp', 'main':'Source/Core/DolphinNoGUI/MainNoGUI.cpp', 'swmain':'Source/Core/VideoBackends/Software/SWmain.cpp', 'gfx':'Source/Core/VideoBackends/Software/SWGfx.cpp', 'core':'Source/Core/Core/Core.cpp', 'pad':'Source/Core/Core/HW/SI/SI_DeviceGCController.cpp'}
if subprocess.check_output(['git','-C',str(src),'status','--porcelain','--',*[path for key,path in files.items() if key != 'core']],text=True).strip(): raise SystemExit('Dolphin capture source files are modified')
texts = {key:(subprocess.check_output(['git','-C',str(src),'show','HEAD:'+path],text=True) if key == 'core' else (src/path).read_text()) for key,path in files.items()}
def replace(key,old,new):
    if texts[key].count(old) != 1: raise SystemExit('unexpected Dolphin source layout: '+key)
    texts[key] = texts[key].replace(old,new,1)
replace('pad','namespace SerialInterface\n{','u16 KeelDolphinButtons();\n\nnamespace SerialInterface\n{')
replace('pad','  HandleMoviePadStatus(m_system.GetMovie(), m_device_number, &pad_status);','  HandleMoviePadStatus(m_system.GetMovie(), m_device_number, &pad_status);\n  if (std::getenv("KEEL_DOLPHIN_PADS") && m_device_number == 0) {\n    pad_status.button = KeelDolphinButtons();\n    pad_status.analogA = (pad_status.button & PAD_BUTTON_A) ? 255 : 0;\n    pad_status.analogB = (pad_status.button & PAD_BUTTON_B) ? 255 : 0;\n    pad_status.isConnected = true;\n  }')
replace('vi','namespace VideoInterface\n{','#include "dolphin_capture.inc"\n\nnamespace VideoInterface\n{')
replace('vi','  LogField(field, xfbAddr);','  LogField(field, xfbAddr);\n  KeelCaptureXfb(m_system, xfbAddr, fbWidth, fbStride, fbHeight);')
replace('main','int main(const int argc, char* argv[])\n{','int main(const int argc, char* argv[])\n{\n  if (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-dolphin-capture@2"); return 0; }')
replace('swmain','  std::unique_ptr<SWOGLWindow> window = SWOGLWindow::Create(wsi);\n  if (!window)\n    return false;', '  std::unique_ptr<SWOGLWindow> window;\n  if (!std::getenv("KEEL_DOLPHIN_OUT")) {\n    window = SWOGLWindow::Create(wsi);\n    if (!window) return false;\n  }')
replace('gfx','  return m_window->IsHeadless();','  return !m_window || m_window->IsHeadless();')
replace('gfx','  // Look for framebuffer resizes','  if (!m_window) return true;\n  // Look for framebuffer resizes')
replace('gfx','  GLContext* context = m_window->GetContext();\n  return {std::max', '  if (!m_window) return {640, 480, 1.0f, AbstractTextureFormat::RGBA8};\n  GLContext* context = m_window->GetContext();\n  return {std::max')
commands = subprocess.check_output(['ninja','-t','commands','dolphin-nogui'],cwd=build,text=True).splitlines()
link = next((x for x in reversed(commands) if ' -o Binaries/dolphin-emu-nogui ' in x),None)
if not link: raise SystemExit('built Dolphin headless link command unavailable')
with tempfile.TemporaryDirectory(prefix='keel-dolphin-',dir=out.parent) as tmp:
    tmp=pathlib.Path(tmp); objects={}
    for key,path in files.items():
        source=src/path; line=next((x for x in commands if ' -c '+str(source) in x),None)
        if not line: raise SystemExit('built Dolphin compile command unavailable: '+path)
        generated=tmp/source.name; generated.write_text(texts[key]); obj=tmp/(key+'.o'); dep=tmp/(key+'.d')
        args=shlex.split(line)
        while args and pathlib.Path(args[0]).name != 'c++': args.pop(0)
        if not args: raise SystemExit('unsupported compiler command')
        for flag,value in [('-o',str(obj)),('-MF',str(dep)),('-MT',str(obj))]:
            if flag in args: args[args.index(flag)+1]=value
        args[args.index('-c')+1]=str(generated); args += ['-I'+str(here)]
        subprocess.run(args,cwd=build,check=True); objects[key]=obj
    line=link.split('&&',1)[1].rsplit('&&',1)[0] if link.startswith(': &&') else link
    args=shlex.split(line)
    args[args.index('Source/Core/DolphinNoGUI/CMakeFiles/dolphin-nogui.dir/MainNoGUI.cpp.o')]=str(objects['main'])
    at=args.index('Source/Core/Core/libcore.a')
    args[at:at]=[str(objects['vi']),str(objects['core']),str(objects['pad'])]
    at=args.index('Source/Core/VideoBackends/Software/libvideosoftware.a')
    args[at:at]=[str(objects['swmain']),str(objects['gfx'])]
    args[args.index('-o')+1]=str(out)
    subprocess.run(args,cwd=build,check=True)
