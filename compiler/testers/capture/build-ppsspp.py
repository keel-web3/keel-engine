#!/usr/bin/env python3
"""Link a versioned opt-in host against the existing pinned PPSSPP build, without changing it."""
import os
import pathlib
import shlex
import subprocess
import sys
import tempfile

if len(sys.argv) != 4:
    raise SystemExit('usage: build-ppsspp.py PPSSPP_SOURCE PPSSPP_BUILD OUTPUT')
src, build, out = map(lambda p: pathlib.Path(p).resolve(), sys.argv[1:])
if out.exists(): raise SystemExit('output exists')
here = pathlib.Path(__file__).resolve().parent
commit = subprocess.check_output(['git', '-C', str(src), 'rev-parse', 'HEAD'], text=True).strip()
if commit != 'fa50bb1976065c4f8b1b47af227d367fe9771555':
    raise SystemExit('PPSSPP v1.20.4 commit fa50bb1976065c4f8b1b47af227d367fe9771555 required')
source = (src / 'headless/Headless.cpp').read_text()
if subprocess.check_output(['git', '-C', str(src), 'status', '--porcelain', '--', 'headless/Headless.cpp'], text=True).strip():
    raise SystemExit('PPSSPP Headless.cpp is modified')
start = 'bool RunAutoTest(HeadlessHost *headlessHost, CoreParameter &coreParameter, const AutoTestOptions &opt) {'
loop = '\tbool passed = true;\n\tdouble deadline = time_now_d() + opt.timeout;'
next_frame = '\t\tif (coreState == CORE_NEXTFRAME) {\n\t\t\tcoreState = CORE_RUNNING_CPU;'
main = 'int main(int argc, const char* argv[])\n{'
for marker in (start, loop, next_frame, main):
    if source.count(marker) != 1:
        raise SystemExit('pinned headless source layout differs')
if source.count('coreParameter.fastForward = true;') != 1:
    raise SystemExit('pinned fast-forward setting differs')
source = source.replace('coreParameter.fastForward = true;', 'coreParameter.fastForward = false;')
source = source.replace('if (!PSP_IsInited()) {', 'if (!PSP_IsInited()) {\n\t\tfprintf(stderr, "keel-psp: init failed: %s\\n", error_string.c_str());')
source = source.replace('bool passed = RunAutoTest(headlessHost, coreParameter, testOptions);', 'bool passed = RunAutoTest(headlessHost, coreParameter, testOptions); if (!passed && !testOptions.compare) failedTests.push_back(coreParameter.fileToStart.ToString());')
assets = '\tPath nextPath = exePath;'
if source.count(assets) != 1: raise SystemExit('pinned assets setup differs')
source = source.replace(assets, '\tconst char *keelMemstick = getenv("KEEL_PSP_MEMSTICK");\n\tif (!keelMemstick || !*keelMemstick) return 1;\n\tg_Config.memStickDirectory = Path(keelMemstick);\n\tFile::CreateDir(g_Config.memStickDirectory);\n\tCreateSysDirectories();\n\tconst char *keelAssets = getenv("KEEL_PSP_ASSETS");\n\tif (keelAssets && *keelAssets) {\n\t\tg_Config.flash0Directory = Path(keelAssets) / "flash0";\n\t\tg_VFS.Register("", new DirectoryReader(Path(keelAssets)));\n\t}\n' + assets)
source = source.replace(start, '#include "ppsspp_capture.inc"\n\n' + start)
source = source.replace(loop, '''\tbool passed = true;
\tKeelPspCapture keel;
\tif (!keel.start() || coreParameter.gpuCore != GPUCORE_SOFTWARE) {
\t\tfprintf(stderr, "keel-psp: invalid capture request or non-software renderer\\n");
\t\tPSP_Shutdown(true); return false;
\t}
\tdouble deadline = time_now_d() + opt.timeout;''')
source = source.replace(next_frame, '''\t\tif (coreState == CORE_NEXTFRAME) {
\t\t\tif (!keel.ready()) { coreState = CORE_RUNNING_CPU; headlessHost->SwapBuffers(); continue; }
\t\t\tif (!keel.capture()) { passed = false; Core_Stop(); break; }
\t\t\t++keel.frame;
\t\t\tif (keel.next == keel.frames.size()) { Core_Stop(); break; }
\t\t\tif (!keel.setPad()) { fprintf(stderr, "keel-psp: controller tape ended\\n"); passed = false; Core_Stop(); break; }
\t\t\tcoreState = CORE_RUNNING_CPU;''')
source = source.replace(main, main + '\n\tif (argc == 2 && std::string(argv[1]) == "--keel-capture-version") { puts("keel-ppsspp-capture@2"); return 0; }')
commands = subprocess.check_output(['ninja', '-t', 'commands', 'PPSSPPHeadless'], cwd=build, text=True).splitlines()
compile_line = next((x for x in commands if ' -o CMakeFiles/PPSSPPHeadless.dir/headless/Headless.cpp.o ' in x), None)
link_line = next((x for x in reversed(commands) if ' -o PPSSPPHeadless ' in x), None)
if not compile_line or not link_line:
    raise SystemExit('existing PPSSPP build does not expose headless compile/link commands')
with tempfile.TemporaryDirectory(prefix='keel-ppsspp-', dir=out.parent) as work:
    work = pathlib.Path(work)
    generated, obj, dep = work / 'Headless.cpp', work / 'Headless.o', work / 'Headless.d'
    generated.write_text(source)
    args = shlex.split(compile_line)
    while args and pathlib.Path(args[0]).name != 'c++': args.pop(0)
    if not args: raise SystemExit('unsupported compiler command')
    for flag, replacement in [('-o', str(obj)), ('-MF', str(dep)), ('-MT', str(obj))]:
        if flag in args: args[args.index(flag) + 1] = replacement
    args[args.index('-c') + 1] = str(generated)
    args += ['-I' + str(here), '-I' + str(src / 'headless')]
    subprocess.run(args, cwd=build, check=True)
    line = link_line.split('&&', 1)[1].rsplit('&&', 1)[0] if link_line.startswith(': &&') else link_line
    args = shlex.split(line)
    old = 'CMakeFiles/PPSSPPHeadless.dir/headless/Headless.cpp.o'
    args[args.index(old)] = str(obj)
    args[args.index('-o') + 1] = str(out)
    subprocess.run(args, cwd=build, check=True)
