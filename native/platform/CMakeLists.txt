# keel_platform: saves, users, controllers, achievements, online, suspend and resume, as one interface. keel-save@1 lives here.
add_library(keel_platform STATIC src/platform.cpp src/save.cpp)
target_include_directories(keel_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/../gpu/include")

if(KEEL_BUILD_TESTS)
  add_executable(keel_platform_test test/platform_test.cpp)
  target_link_libraries(keel_platform_test PRIVATE keel_platform)
  # A pack's folder holds its keel_gpu backend and platform layer. This public file doesn't know what's in one.
  foreach(pack IN LISTS KEEL_TARGET_PACKS)
    get_filename_component(pack_name "${pack}" NAME)
    add_subdirectory("${pack}/native" "${CMAKE_CURRENT_BINARY_DIR}/pack-${pack_name}")
    target_sources(keel_platform_test PRIVATE $<TARGET_OBJECTS:keel_pack_${pack_name}>)
  endforeach()
endif()

# A phone's app, or the build machine's half of one: molten's iOS builder sets KEEL_APP_GLUE. A desktop's app also sets KEEL_APP_DESKTOP.
if(KEEL_APP_SHOT)
  add_subdirectory(shot)
elseif(KEEL_APP_GLUE AND KEEL_APP_DESKTOP AND NOT KEEL_APP_CAPTURE)
  add_subdirectory(desktop)
elseif(KEEL_APP_GLUE)
  add_subdirectory(ios)
endif()
