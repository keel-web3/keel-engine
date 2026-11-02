# A pack's native side. The target's name is the folder's: keel_pack_<folder>. It holds a keel_gpu backend and a platform layer.
get_filename_component(pack_folder "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(pack_name "${pack_folder}" NAME)
add_library(keel_pack_${pack_name} OBJECT standin.cpp)
target_link_libraries(keel_pack_${pack_name} PRIVATE keel_platform)
