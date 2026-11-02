include_guard(GLOBAL)
# Porting macOS/Linux (Fase 1). Portable sources that the Windows runtime block
# adds to portable libraries (host_texture_upscale.cmake, host_profiler,
# source_track_collision.cmake). With that block active this file does nothing,
# so the Windows targets, their source order and link lines stay unchanged.
# Include from the root CMakeLists.txt after the `if(WIN32 AND SGN_BUILD_RUNTIME)` blocks.
if(WIN32 AND SGN_BUILD_RUNTIME)
  return()
endif()

# assets.cpp records load stages (host_texture_upscale.cmake adds this on Windows).
target_sources(retail_assets PRIVATE src/host_load_timeline.cpp)

# host_profile scopes in portable libraries; the frame trace has no DXGI backend here.
add_library(host_profiler STATIC src/host_profiler.cpp src/host_frame_trace_null.cpp)
target_link_libraries(host_profiler PUBLIC project_options)
if(NOT MSVC)
  find_package(Threads REQUIRED)
  target_link_libraries(host_profiler PUBLIC Threads::Threads)
endif()
foreach(consumer source_allocation_bank retail_world_material_loading)
  target_link_libraries(${consumer} PUBLIC host_profiler)
endforeach()

# track_contact.cpp reads SourcePmdTrackView (source_track_collision.cmake declares it on Windows).
target_link_libraries(track_contact PUBLIC source_pmd_model)

# source_world_span: portable, already named by retail_world_polygon_frame and the
# R26 test wiring; models_combined.cmake defines it on Windows (same declarations).
add_library(source_world_span STATIC src/source_world_span.cpp)
target_link_libraries(source_world_span PUBLIC source_allocation_bank)
target_link_libraries(retail_world_polygons PUBLIC source_world_span)

# Material loading (retail_world_material_loading and retail_world_materials) uses
# these portable libraries; on Windows host_texture_upscale.cmake, models_combined.cmake
# and session_effect_resources.cmake declare them with the same dependencies.
add_library(host_texture_upscale STATIC src/host_texture_upscale.cpp src/host_parallel.cpp
                                        src/host_texture_disk_cache.cpp src/host_texture_processing.cpp)
target_link_libraries(host_texture_upscale PUBLIC project_options)
if(NOT MSVC)
  target_link_libraries(host_texture_upscale PUBLIC Threads::Threads)
endif()
target_link_libraries(retail_world_material_loading PUBLIC host_texture_upscale)

add_library(borrowed_material_name STATIC src/borrowed_material_name.cpp)
target_link_libraries(borrowed_material_name PUBLIC source_pmd_model)
target_link_libraries(retail_world_materials PUBLIC borrowed_material_name)

add_library(source_pmd_material_loading STATIC src/source_pmd_material_base.cpp src/source_pmd_material_loading.cpp)
target_link_libraries(source_pmd_material_loading PUBLIC source_pmd_model scene_resources retail_world_material_loading)
# retail_world_material_loading.cpp reads SourcePmdMaterialNames: an intended static-library
# cycle (CMake repeats cyclic static libraries; the MSVC linker resolves it without the declaration).
target_link_libraries(retail_world_material_loading PUBLIC source_pmd_material_loading)

add_library(session_effect_resources STATIC src/session_effect_resources.cpp)
target_link_libraries(session_effect_resources PUBLIC effect_particle_sprites effect_particle_lifetime retail_world_sprite_model)
target_link_libraries(retail_world_material_loading PUBLIC session_effect_resources)
