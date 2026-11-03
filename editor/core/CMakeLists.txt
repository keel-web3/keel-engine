# KEEL Editor Core and CLI. [private]
cmake_minimum_required(VERSION 3.20)
project(keel_core CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
  set(PLATFORM_SRC src/platform_win.cpp)
else()
  set(PLATFORM_SRC src/platform_posix.cpp)
endif()

add_library(keel_core_lib STATIC
  src/json.cpp src/sha256.cpp src/engine.cpp src/fastdata.cpp src/server.cpp src/client.cpp ${PLATFORM_SRC})
target_include_directories(keel_core_lib PUBLIC src)
if(MSVC)
  target_compile_options(keel_core_lib PUBLIC /W3 /utf-8)
  target_compile_definitions(keel_core_lib PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(keel_core_lib PRIVATE -Wall -Wextra)
endif()
if(WIN32)
  target_link_libraries(keel_core_lib PUBLIC ws2_32 bcrypt advapi32 psapi)
endif()

add_executable(keel-core src/main.cpp)
target_link_libraries(keel-core PRIVATE keel_core_lib)
add_executable(keel src/cli.cpp)
target_link_libraries(keel PRIVATE keel_core_lib)

enable_testing()
add_executable(test_engine test/test_engine.cpp)
target_link_libraries(test_engine PRIVATE keel_core_lib)
add_executable(test_e2e test/test_e2e.cpp)
target_link_libraries(test_e2e PRIVATE keel_core_lib)

foreach(c json_sha digest_order paths branch_after_undo own_ops_only conflict conflict_prefix group_undo redo
          roundtrip_1000 torn_log torn_batch restart_keeps_history external_edit debounce table ring)
  add_test(NAME engine.${c} COMMAND test_engine ${c})
endforeach()
foreach(c digest_two_clients broadcast bad_token hello_required second_core_refused stale_takeover
          crash_recovery core_json_private rpc_1000 cli_end_to_end)
  add_test(NAME e2e.${c} COMMAND test_e2e ${c} $<TARGET_FILE:keel-core> $<TARGET_FILE:keel>
           ${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/orbit-run)
endforeach()
