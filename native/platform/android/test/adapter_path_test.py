#!/usr/bin/env python3
"""Configure creator and capture games with the same basename. No APK is built."""
import json
import os
from pathlib import Path
import subprocess
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: adapter_path_test.py NEW_OUTPUT_DIR (set ANDROID_HOME and KEEL_SDL_SOURCE)")
sdk = Path(os.environ["ANDROID_HOME"])
sdl = Path(os.environ["KEEL_SDL_SOURCE"])
android = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=False)
creator = out / "creator with spaces" / "plain_capture.android.cpp"
creator.parent.mkdir()
creator.write_text("// A creator's own Android glue.\n")
generated = out / "generated source"
generated.mkdir()
shaders = out / "text_shaders.inc"
shaders.write_text("")
cmake = sdk / "cmake/3.31.6/bin/cmake"
ninja = sdk / "cmake/3.31.6/bin/ninja"
toolchain = sdk / "ndk/28.2.13676358/build/cmake/android.toolchain.cmake"
adapter = android / "src/plain_capture.android.cpp"

for name, game, capture, success in (
    ("creator", creator, False, True),
    ("adapter-off", adapter, False, False),
    ("adapter-on", adapter, True, True),
):
    build = out / name
    cmd = [str(cmake), "-S", str(android), "-B", str(build), "-G", "Ninja",
           "-DCMAKE_MAKE_PROGRAM=" + str(ninja), "-DCMAKE_TOOLCHAIN_FILE=" + str(toolchain),
           "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_static",
           "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
           "-DKEEL_ANDROID_APP=game", "-DKEEL_ANDROID_GAME=" + str(game),
           "-DKEEL_GAME_SOURCE=" + str(generated), "-DKEEL_TEXT_SHADERS=" + str(shaders),
           "-DKEEL_SDL_SOURCE=" + str(sdl), "-DKEEL_MOBILE_CAPTURE=" + ("ON" if capture else "OFF")]
    run = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    (out / (name + ".log")).write_text(run.stdout)
    if (run.returncode == 0) != success:
        raise SystemExit(name + " gave rc " + str(run.returncode) + ": " + run.stdout[-2000:])
    if success:
        commands = json.loads((build / "compile_commands.json").read_text())
        shell = next(c["command"] for c in commands if c["file"].endswith("/android_main.cpp"))
        if ("KEEL_ANDROID_PLAIN_CAPTURE=1" in shell) != capture:
            raise SystemExit(name + " has the wrong capture adapter definition")
    elif "plain Android App adapter is capture-only" not in run.stdout:
        raise SystemExit(name + " did not report the adapter's capture-only requirement")
    print(name + ": passed")
