include_guard(GLOBAL)
# Porting macOS/Linux (Fase 2): one switch between the MASM x64 sources and their
# portable C++ translations. The assembly stays the Windows x64 MSVC build; every
# other build links the C++ form, which exports the same extern "C" symbols.
if(WIN32 AND MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "ARM")
  set(SGN_SOURCE_X64_ASM ON)
else()
  set(SGN_SOURCE_X64_ASM OFF)
endif()

# sgn_x87_portable(<name>): library <name>_portable from src/<name>_portable.cpp,
# built everywhere so Windows can compare it with the assembly. Without MASM it
# also defines the extern "C" entry points of src/<name>_x64.asm. The
# differential test tests/<name>_portable_tests.cpp runs against the .asm text
# (tests/support/x87_asm_interpreter.hpp) and, on Windows x64, the real assembly.
function(sgn_x87_portable name)
  add_library(${name}_portable STATIC src/${name}_portable.cpp)
  target_link_libraries(${name}_portable PUBLIC project_options)
  if(NOT SGN_SOURCE_X64_ASM)
    target_compile_definitions(${name}_portable PRIVATE SGN_PORTABLE_SOURCE_X64_ASM)
  endif()
  if(BUILD_TESTING)
    add_executable(${name}_portable_tests tests/${name}_portable_tests.cpp)
    target_link_libraries(${name}_portable_tests PRIVATE ${name}_portable)
    if(SGN_SOURCE_X64_ASM)
      target_sources(${name}_portable_tests PRIVATE src/${name}_x64.asm)
      target_compile_definitions(${name}_portable_tests PRIVATE SGN_TEST_SOURCE_ASM)
    endif()
    add_test(NAME ${name}_portable_contracts COMMAND ${name}_portable_tests "${CMAKE_SOURCE_DIR}/src/${name}_x64.asm")
  endif()
endfunction()

sgn_x87_portable(source_sprite_packet)

# The R19 world leaves (include/sgn/detail/world_vertex_kernels.hpp) already replace
# source_part_vertices / source_track_vertices and the dot/ftol/point lighting leaves in
# the default build; their .asm stay as the SGN_WORLD_X87_REFERENCE reference. Test the
# header against that reference instead of adding a second translation.
if(BUILD_TESTING)
  add_executable(world_vertex_kernels_x87_tests tests/world_vertex_kernels_x87_tests.cpp)
  target_link_libraries(world_vertex_kernels_x87_tests PRIVATE project_options)
  add_test(NAME world_vertex_kernels_x87_contracts COMMAND world_vertex_kernels_x87_tests
           "${CMAKE_SOURCE_DIR}/src/source_part_vertices_x64.asm" "${CMAKE_SOURCE_DIR}/src/source_track_vertices_x64.asm"
           "${CMAKE_SOURCE_DIR}/src/source_world_lighting_x64.asm")
endif()
sgn_x87_portable(source_world_lighting)
sgn_x87_portable(source_vehicle_draw_graph)
sgn_x87_portable(source_vehicle_strip_producer)
sgn_x87_portable(source_race_scene_small_children)
sgn_x87_portable(source_vehicle_update_dispatch)
sgn_x87_portable(source_impact_particle_update)
sgn_x87_portable(source_race_hud_draw)
sgn_x87_portable(source_ring_x87)
sgn_x87_portable(source_race_ring_render)
sgn_x87_portable(source_vehicle_draw_presentation)
sgn_x87_portable(source_menu_option_fild)
sgn_x87_portable(source_catalog_draw)
foreach(name source_camera_store source_gameplay_scale source_application_clock source_arcade_score source_select_team
             source_unlock_draw source_campaign_score source_model_strength source_core_race_demo
             source_vehicle_bootstrap source_native_crt_fpu source_scene_uv source_trail_packet_writer
             source_race_config source_menu_fill source_race_view_stage source_level_settings source_replay_normalize
             source_scene_lights source_music_buffer_size source_world_submission source_modify
             source_cold_vehicle_state source_texture_motion source_audio_region source_race_lifecycle
             source_score_popup_update)
  sgn_x87_portable(${name})
endforeach()
# 42CCEC/42CECC admission reads the x87 state, which without MASM is the RingX87 software unit.
target_link_libraries(source_level_settings_portable PUBLIC source_ring_x87_portable)
# Without MASM the x87 control word read/written by source_numeric is the RingX87 software unit's.
# Its test runs on the interpreter only (the Windows build keeps source_numeric_win64).
if(NOT SGN_SOURCE_X64_ASM)
  sgn_x87_portable(source_numeric)
  target_link_libraries(source_numeric_portable PUBLIC source_ring_x87_portable)
endif()

# Decision A (docs/PORTING-STATUS.md): x87 transcendentals become correctly rounded binary64
# functions from third_party/core-math (MIT, unmodified subset). GCC/Clang only, so it is
# built only where the MASM sources are not used.
if(NOT SGN_SOURCE_X64_ASM)
  enable_language(C)
  add_library(core_math STATIC third_party/core-math/binary64/pow/pow.c third_party/core-math/binary64/sin/sin.c
                               third_party/core-math/binary64/cos/cos.c)
  set_target_properties(core_math PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
  target_include_directories(core_math PRIVATE third_party/core-math/binary64/pow)
  target_compile_options(core_math PRIVATE -ffp-contract=off -W -Wall) # upstream warning set
  target_link_libraries(core_math PUBLIC m)
  # 462BB0 POW: its x87 core is replaced by cr_pow, so this translation exists only here
  # (the Windows MSVC build keeps the assembly and does not build CORE-MATH).
  sgn_x87_portable(source_scene_crt_power)
  target_link_libraries(source_scene_crt_power_portable PUBLIC core_math)
  # Menu leaves with FSIN/FCOS (x87_sin/x87_cos over CORE-MATH): same reason.
  foreach(name source_menu_widget_y source_title_y source_language_draw source_records_draw source_bmp_splash
               source_selection_draw source_enter_name)
    sgn_x87_portable(${name})
    target_link_libraries(${name}_portable PUBLIC core_math)
  endforeach()
  if(BUILD_TESTING)
    add_executable(core_math_tests tests/core_math_tests.cpp)
    target_link_libraries(core_math_tests PRIVATE project_options core_math)
    add_test(NAME core_math_contracts COMMAND core_math_tests)
  endif()
endif()
