add_executable(em2dx_compile_world compile_world.cpp)
target_link_libraries(em2dx_compile_world PRIVATE d3dcompiler)
set(world_source "${PROJECT_SOURCE_DIR}/shaders/em2dx_pbr_toon.hlsl")
set(world_code "${CMAKE_CURRENT_BINARY_DIR}/world_bytecode.inc")
add_custom_command(OUTPUT "${world_code}"
    COMMAND em2dx_compile_world "${world_source}" "${world_code}"
    DEPENDS em2dx_compile_world "${world_source}" VERBATIM)
add_executable(em2dx_render64 "${world_code}" world_shader.cpp main.cpp shm_transport.cpp swapchain.cpp live_renderer.cpp transition_test.cpp shader_audit.cpp)
target_include_directories(em2dx_render64 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(em2dx_render64 PRIVATE d3d12 dxgi d3dcompiler user32 kernel32)

# Offline only. This fixture runner is never installed with the game.
add_executable(em2dx_warp_programs warp_programs.cpp)
target_link_libraries(em2dx_warp_programs PRIVATE d3d12 dxgi d3dcompiler kernel32)
