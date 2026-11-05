#!/usr/bin/env python3
"""Link a capture-only headless frontend to an installed Azahar 2126.2 build."""
import pathlib, shlex, subprocess, sys, tempfile
if len(sys.argv) != 4: raise SystemExit('usage: build-azahar.py SOURCE BUILD OUTPUT')
src, build, out = map(lambda s: pathlib.Path(s).resolve(), sys.argv[1:])
if out.exists(): raise SystemExit('output exists')
if (src/'GIT-COMMIT').read_text().strip() != '219d743a1e698101fe1ab8bef43e6563126c3c27' or (src/'GIT-TAG').read_text().strip() != '2126.2': raise SystemExit('Azahar 2126.2 pinned source required')
here = pathlib.Path(__file__).resolve().parent
lines = subprocess.check_output(['ninja','-t','commands','citra_meta'],cwd=build,text=True).splitlines()
compile_line = next((x for x in lines if ' -c '+str(src/'src/citra_meta/main.cpp') in x),None)
link_line = next((x for x in reversed(lines) if ' -o bin/Release/azahar ' in x),None)
if not compile_line or not link_line: raise SystemExit('existing Azahar Ninja build commands unavailable')
with tempfile.TemporaryDirectory(prefix='keel-azahar-',dir=out.parent) as temp:
    temp = pathlib.Path(temp); obj = temp/'main.o'; dep = temp/'main.d'
    args = shlex.split(compile_line)
    for flag,value in [('-o',str(obj)),('-MF',str(dep)),('-MT',str(obj))]:
        if flag in args: args[args.index(flag)+1] = value
    args[args.index('-c')+1] = str(here/'azahar_capture.cpp')
    args += ['-I'+str(src/'externals/dds-ktx')]
    subprocess.run(args,cwd=build,check=True)
    line = link_line.split('&&',1)[1].rsplit('&&',1)[0] if link_line.startswith(': &&') else link_line
    args = shlex.split(line)
    args[args.index('src/citra_meta/CMakeFiles/citra_meta.dir/main.cpp.o')] = str(obj)
    args[args.index('-o')+1] = str(out)
    subprocess.run(args,cwd=build,check=True)
