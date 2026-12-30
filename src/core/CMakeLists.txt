add_executable(em2dx_compile_fragments compile_fragments.cpp)
target_link_libraries(em2dx_compile_fragments PRIVATE d3dcompiler)
set(fragment_source "${CMAKE_CURRENT_SOURCE_DIR}/../fixes/fragment_shaders.hpp")
set(fragment_code "${CMAKE_CURRENT_BINARY_DIR}/fragment_bytecode.inc")
add_custom_command(OUTPUT "${fragment_code}"
    COMMAND em2dx_compile_fragments "${fragment_source}" "${fragment_code}"
    DEPENDS em2dx_compile_fragments "${fragment_source}" VERBATIM)
add_library(em2dx_lib STATIC
    "${fragment_code}"
    flight_recorder.cpp
    memory_pools.cpp
    pattern_scan.cpp
    ngp_state.cpp
    settings.cpp
    hook.cpp
    live_hooks.cpp
    delta_vfs.cpp
    mod_manifest.cpp
    save_sidecar.cpp
    config_override.cpp
    dct_reader.cpp
    pak_reader.cpp
    ../fixes/igc_guard.cpp
    ../fixes/gremlin_names.cpp
    ../fixes/ngp_tv_hook.cpp
    ../fixes/dx9_bridge.cpp
    ../fixes/gamebryo_scene.cpp
    ../fixes/local_coop.cpp
    ../costumes/costume_registry.cpp
    ../ui/options.cpp
    ../timing/frame_timing.cpp
    ../render64/shm_transport.cpp
    ../editor/editor_model.cpp
    ../net/net_session.cpp
    ../net/pin_service.cpp
)
target_include_directories(em2dx_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(em2dx_lib PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ../../third_party/gns/include)
target_link_libraries(em2dx_lib PUBLIC kernel32 user32 gdi32 dbghelp advapi32 d3dcompiler)

target_link_libraries(em2dx_lib PUBLIC windowscodecs ole32 winhttp crypt32 bcrypt shell32)
enable_language(RC)
configure_file(title.rc.in "${CMAKE_CURRENT_BINARY_DIR}/title.rc" @ONLY)
add_library(em2dx SHARED em2dx_main.cpp "${CMAKE_CURRENT_BINARY_DIR}/title.rc")
target_link_libraries(em2dx PRIVATE em2dx_lib)

