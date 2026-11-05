#!/usr/bin/env python3
"""Exercise capture's source inventory in disposable trees with different paths."""
import pathlib
import shutil
import subprocess
import tempfile

identity = pathlib.Path(__file__).resolve().parents[2] / 'capture_identity.cmake'

with tempfile.TemporaryDirectory(prefix='keel capture identity ') as directory:
    root = pathlib.Path(directory)
    first = root / 'first checkout'
    files = {
        'engine/native/gpu/src/renderer.cpp': b'// renderer\n',
        'engine/native/gpu/src/generated/gles_text.inc': b'// checked-in shader\n',
        'engine/native/gpu/src/generated/shaders.inc': b'// more checked-in shaders\n',
        'engine/native/gpu/assets/texture.unusual': b'\x00\x01engine asset\xff',
        'engine/native/keel/manifest/core.json': b'{"kind":"core"}',
        'engine/compiler/src/emitter.cpp': b'// emitter\n',
        'engine/compiler/src/catalog.def': b'// catalog\n',
        'private/native/space/src/game_view.cpp': b'// game view\n',
        'private/native/space/assets/texture.unknown': b'\x00private asset\xff',
        'private/native/rictus/gpu/src/generated/house.inc': b'// checked-in house\n',
        'private/native/rictus/vectors/placement-schema.kbin': b'\x00\x7f\xff',
        'private/plugin.json': b'{"native":true}',
        'pack/native/render.cpp': b'// pack\n',
        'pack/native/resources/model.blob': b'\x03pack asset\x04',
        'space host/game.app.cpp': b'// glue\n',
        'space host/assets/texture.blob': b'\x00glue asset\xff',
        'unusual source/mesh.blob': b'\x01extra asset\x02',
    }
    for name, content in files.items():
        path = first / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    cmake = first / 'engine/native/platform/capture_identity.cmake'
    cmake.parent.mkdir(parents=True)
    shutil.copyfile(identity, cmake)
    second = root / 'second checkout'
    shutil.copytree(first, second)
    project = root / 'project'
    project.mkdir()
    (project / 'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.20)
project(capture_identity_test NONE)
set(KEEL_PRIVATE_DIR "${CHECKOUT}/private")
set(KEEL_APP_GLUE "${CHECKOUT}/space host/game.app.cpp")
set(KEEL_TARGET_PACKS "${CHECKOUT}/pack")
if(DEFINED TEST_EXTRAS)
  set(KEEL_CAPTURE_SOURCE_INPUTS "${TEST_EXTRAS}")
else()
  set(KEEL_CAPTURE_SOURCE_INPUTS "mesh=${CHECKOUT}/unusual source/mesh.blob")
endif()
include("${CHECKOUT}/engine/native/platform/capture_identity.cmake")
keel_capture_source_identity(digest)
file(WRITE "${CMAKE_BINARY_DIR}/identity.txt" "${digest}")
''')

    def fingerprint(checkout):
        build = root / ('configure ' + checkout.name)
        result = subprocess.run(['cmake', '-S', str(project), '-B', str(build), '-DCHECKOUT=' + str(checkout)],
                                capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        return (build / 'identity.txt').read_text()

    baseline = fingerprint(first)
    assert len(baseline) == 64 and fingerprint(second) == baseline
    junk = [
        'engine/native/build/CMakeFiles/renderer.cpp',
        'engine/native/build-release/CMakeCache.txt',
        'engine/native/Build-Debug/generated.cpp',
        'engine/native/gpu/build-release/also.cpp',
        'engine/native/gpu/src/CMakeFiles/generated.cpp',
        'engine/native/gpu/src/Release/generated.cpp',
        'engine/native/gpu/src/cache/stale.cpp',
        'engine/native/gpu/src/CACHE/stale.cpp',
        'engine/native/gpu/src/renderer.o',
        'engine/native/gpu/src/renderer.OBJ',
        'engine/native/gpu/src/compile_commands.json',
        'engine/native/gpu/src/CMakeCache.txt',
        'engine/native/gpu/src/generated/other.inc',
        'engine/compiler/src/__pycache__/stale.py',
        'engine/compiler/src/build-old/new.cpp',
        'private/native/space/target/render.cpp',
        'private/native/space/assets/texture.obj',
        'private/native/space/generated/cache.cpp',
        'space host/build/app.cpp',
        'space host/__pycache__/app.py',
        'space host/app.pdb',
        'pack/native/node_modules/plugin.cpp',
    ]
    for name in junk:
        path = first / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'artifact')
    (first / 'engine/native/build/loop').symlink_to('.', target_is_directory=True)
    assert fingerprint(first) == baseline, 'a build, object, cache or unlisted generated file changed the identity'

    for name in files:
        path = first / name
        original = path.read_bytes()
        path.write_bytes(original + b'\x00changed')
        assert fingerprint(first) != baseline, 'source or inventoried data was not covered: ' + name
        path.write_bytes(original)
    assert fingerprint(first) == baseline
    for name, entries in [
        ('missing', 'mesh=' + str(first / 'unusual source/missing.blob')),
        ('duplicate', 'mesh=' + str(first / 'unusual source/mesh.blob') + ';mesh=' + str(first / 'unusual source/mesh.blob')),
    ]:
        result = subprocess.run(['cmake', '-S', str(project), '-B', str(root / ('invalid ' + name)),
                                 '-DCHECKOUT=' + str(first), '-DTEST_EXTRAS=' + entries], capture_output=True, text=True)
        assert result.returncode != 0 and 'capture source input' in result.stderr
    print('capture source identity ignores build/cache files, follows source and binary data, and is path independent:', baseline)
