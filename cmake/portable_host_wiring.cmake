include_guard(GLOBAL)
# Porting macOS/Linux (Fase 1). Portable sources that the Windows runtime block
# adds to portable libraries (host_texture_upscale.cmake, host_profiler,
# source_track_collision.cmake). With that block active this file does nothing,
# so the Windows targets, their source order and link lines stay unchanged.
# Include from the root CMakeLists.txt after the `if(WIN32 AND SGN_BUILD_RUNTIME)` blocks.
if(WIN32 AND SGN_BUILD_RUNTIME)
  return()
endif()

# ld64 warns for every repeated static library; the repeats are the intended static cycles
# (race_session, spline resolution, material loading) that GNU ld needs. Silence only that.
if(APPLE)
  include(CheckLinkerFlag)
  check_linker_flag(CXX "LINKER:-no_warn_duplicate_libraries" SGN_LD64_NO_DUPLICATE_WARNING)
  if(SGN_LD64_NO_DUPLICATE_WARNING)
    target_link_options(project_options INTERFACE "LINKER:-no_warn_duplicate_libraries")
  endif()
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
# Texture conversion runs while the player scrolls the menus: unoptimised it costs about 130 ms per
# 1024x1024 texture (Fase 4.6). These files stay optimised in Debug too: without FMA contraction
# (-ffp-contract=off) -O0 and -O2 gave the same bytes on 192 conversions, on arm64 and x86-64.
if(NOT MSVC)
  set_source_files_properties(src/host_texture_upscale.cpp src/host_texture_processing.cpp src/host_parallel.cpp
                              src/host_texture_disk_cache.cpp PROPERTIES COMPILE_OPTIONS "-O2")
endif()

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

# race_session without the Windows runtime (porting step D). Its own sources include
# no Windows header; the audio owner is the no-output host of platform_audio_null.cpp
# (Fase 3 replaces it). Only the sources the portable targets reach are listed;
# the menu, renderer and MASM children of race_session stay Windows-only.
add_library(platform_audio STATIC src/platform_audio_null.cpp src/platform_audio_stream_null.cpp)
target_link_libraries(platform_audio PUBLIC pcm_wave retail_audio_startup)
add_library(race_session STATIC src/race_session.cpp src/race_session_platform.cpp src/race_session_lifecycle.cpp
                                src/race_session_vehicle_tick.cpp src/race_session_music.cpp
                                src/source_scene_reset_prefix.cpp src/source_rail_reset.cpp
                                src/source_track_splines.cpp src/source_track_collision.cpp)
target_link_libraries(race_session PUBLIC platform_audio)
foreach(dependency source_allocation_bank retail_pause_menu_rows retail_race_initialization retail_game_text
    retail_gameplay_configuration retail_track_normal_allocation retail_track_part_initialization retail_frontend_state
    retail_world_polygon_frame retail_world_sprite_model retail_level_curves retail_level_lighting retail_color_tables
    retail_viewport retail_world_globals retail_lighting scene_resources vehicle_trails retail_world_view_prefix
    retail_time_trial_lifecycle retail_normal_race_lifecycle retail_vehicle_tick_composition retail_model_matrices
    retail_trail_render track_part_animation retail_tick_clock retail_hud_lifetime contact_ai_stunts retail_ai_rival
    retail_audio_playback retail_audio_environment world_model_draw retail_camera_frame retail_camera_vehicle
    session_effect_resources source_world_span track_contact)
  target_link_libraries(race_session PUBLIC ${dependency})
endforeach()

# Owners held by RaceSessionPlatform. These .cmake files are already portable and
# only need race_session, so they are included as they are (with their tests).
include(cmake/source_boot_config.cmake)
include(cmake/source_frontend_resource_memory.cmake)
include(cmake/source_application_literals.cmake)
# Shared implementations that main_loader_integration.cmake and models_combined.cmake
# add to these two libraries on Windows (all portable).
target_sources(source_application_literals PRIVATE src/source_script_path_formatter.cpp
  src/source_music_volume_literal.cpp src/source_window_literals.cpp src/source_application_crt_error.cpp
  src/source_crt_os_error.cpp src/source_crt_os_error_table.cpp)
target_sources(source_boot_config PRIVATE src/source_archive_release.cpp)
# source_input.cmake also holds the Win32 keyboard/DirectInput libraries; only its storage is portable.
add_library(source_input_storage STATIC src/source_input_storage.cpp src/host_controls.cpp)
target_link_libraries(source_input_storage PUBLIC project_options)
target_link_libraries(race_session PUBLIC source_input_storage)
# No Win32 window on this host yet (Fase 3.5): it refuses explicitly. WinMM timer periods have a
# portable answer (source_music_period_portable.cpp, Fase 3.3c).
add_library(window_input_owner STATIC src/window_input_owner_unavailable.cpp)
target_link_libraries(window_input_owner PUBLIC project_options)
target_link_libraries(race_session PUBLIC window_input_owner)
target_sources(race_session PRIVATE src/source_music_period_owner.cpp src/source_music_period_portable.cpp)

# native_tick_splines.cmake: spline resolution on the platform's live world, and
# the decoded file form used by tests (same declarations as on Windows).
add_library(track_spline_resolution STATIC src/spline_resolution.cpp)
target_link_libraries(track_spline_resolution PUBLIC race_session source_pmd_spline)
target_link_libraries(race_session PUBLIC track_spline_resolution)
add_library(decoded_track_splines STATIC src/decoded_track_splines.cpp)
target_link_libraries(decoded_track_splines PUBLIC contact_rail retail_ai_automatic retail_spline)
target_link_libraries(contact_rail PUBLIC track_spline_resolution retail_spline)
target_link_libraries(retail_ai_automatic PUBLIC track_spline_resolution)
target_link_libraries(retail_vehicle_tick PUBLIC track_spline_resolution retail_ai_automatic)
foreach(sgn_spline_test contact_rail_oracle vehicle_ai_automatic_oracle vehicle_ai_automatic_tests)
  target_link_libraries(${sgn_spline_test} PRIVATE decoded_track_splines)
endforeach()

# Recovered DirectSound stages on the no-output host. source_audio_enumeration.cmake is
# portable (its native parts are WIN32-only); source_audio_default_device.cmake returns
# outside the Windows runtime, so its two libraries are declared here the same way.
include(cmake/source_audio_enumeration.cmake)
add_library(source_audio_default_device STATIC src/source_audio_default_device.cpp)
target_link_libraries(source_audio_default_device PUBLIC platform_audio source_audio_enumeration)
add_library(source_audio_default_device_session STATIC src/source_audio_default_device_session.cpp)
target_link_libraries(source_audio_default_device_session PUBLIC race_session source_audio_default_device)
# platform_audio_null_contracts tests platform_audio_null.cpp: it is registered in
# platform_sdl3.cmake, in the builds that use that host (-DSGN_WITH_SDL3=OFF).

# World frame consumers (Fase 2). source_reconstruction_prefix.cmake, source_world_lighting,
# host_presentation.cmake and the perf R19/R33 files declare these on Windows; the same
# declarations here, without src/source_track_vertices_x64.asm and src/source_part_vertices_x64.asm,
# which only the SGN_WORLD_X87_REFERENCE diagnostic build calls (detail/world_vertex_kernels.hpp
# is the default form, tested by world_vertex_kernels_x87_contracts).
add_library(source_world_track_view STATIC src/source_world_track_view.cpp src/source_world_track_vertices.cpp)
target_link_libraries(source_world_track_view PUBLIC world_model_draw retail_camera_transform retail_world_polygon_frame
  retail_world_local_camera retail_world_spatial_producer host_profiler host_texture_upscale)
add_library(source_world_spatial_emission STATIC src/source_world_spatial_emission.cpp)
target_link_libraries(source_world_spatial_emission PUBLIC retail_world_polygon_frame retail_world_spatial_producer)
add_library(source_track_geometry_animation STATIC src/source_track_geometry_animation.cpp)
target_link_libraries(source_track_geometry_animation PUBLIC model_resources contact_particle_allocator retail_camera)
target_link_libraries(source_world_track_view PUBLIC source_world_spatial_emission source_track_geometry_animation)

add_library(host_presentation STATIC src/host_presentation_tags.cpp)
target_link_libraries(host_presentation PUBLIC project_options race_session)

add_library(source_world_lighting STATIC src/source_world_lighting.cpp)
target_link_libraries(source_world_lighting PUBLIC race_session retail_lighting source_world_lighting_portable)

add_library(source_world_frame_consumers STATIC src/source_world_frame_consumers.cpp)
target_link_libraries(source_world_frame_consumers PUBLIC world_model_draw retail_world_polygon_frame
  retail_world_model_visibility retail_world_model_producer source_world_span source_world_track_view
  source_world_lighting host_presentation host_texture_upscale)
target_link_libraries(retail_world_background_models PUBLIC source_world_frame_consumers)
target_link_libraries(retail_world_sprite_producer PUBLIC source_world_frame_consumers)

# GPU world mode switch and the track-frame hook (gpu_world.cmake) and the widescreen
# race view (wide_3d.cmake): portable host code that the world frame reaches. The
# D3D12 GPU world submission stays Windows-only; without it the mode stays cpu_reference.
add_library(gpu_world_mode STATIC src/gpu_world_mode.cpp)
target_link_libraries(gpu_world_mode PUBLIC project_options)
target_sources(source_world_track_view PRIVATE src/gpu_world_track.cpp)
target_link_libraries(source_world_track_view PUBLIC gpu_world_mode)
add_library(host_wide_layout STATIC src/host_wide_layout.cpp)
target_link_libraries(host_wide_layout PUBLIC project_options retail_viewport)
target_link_libraries(race_session PUBLIC host_wide_layout)
target_link_libraries(host_presentation PUBLIC host_wide_layout)
target_sources(race_session PRIVATE src/host_wide_race_view.cpp)

# race_session children whose assembly has a verified C++ form (Fase 2; tests
# <name>_portable_contracts). Same sources as on Windows, translation instead of MASM.
target_sources(race_session PRIVATE src/source_vehicle_draw_graph.cpp src/source_vehicle_strip_producer.cpp
                                    src/source_race_scene_small_children.cpp src/source_scene_crt_power.cpp
                                    src/source_vehicle_update_dispatch.cpp src/source_impact_particle_update.cpp
                                    src/source_race_hud_draw.cpp src/source_race_ring_render.cpp
                                    src/source_vehicle_draw_presentation.cpp)
target_link_libraries(race_session PUBLIC source_vehicle_draw_graph_portable source_vehicle_strip_producer_portable
                                          source_race_scene_small_children_portable source_scene_crt_power_portable
                                          source_vehicle_update_dispatch_portable source_impact_particle_update_portable
                                          source_race_hud_draw_portable source_race_ring_render_portable
                                          source_vehicle_draw_presentation_portable)

# source_race_ring_render.cmake on Windows: the host x87 transport of the ring/screen receivers.
# Here the RingX87 leaves come from the software unit of source_ring_x87_portable.
add_library(source_ring_transport STATIC src/source_screen_transport.cpp)
target_link_libraries(source_ring_transport PUBLIC project_options source_allocation_bank source_ring_x87_portable)
foreach(receiver race_session retail_screen_polygons retail_screen_polygon_submission retail_lighting retail_trail_packets)
  if(TARGET ${receiver})
    target_link_libraries(${receiver} PRIVATE source_ring_transport)
  endif()
endforeach()
