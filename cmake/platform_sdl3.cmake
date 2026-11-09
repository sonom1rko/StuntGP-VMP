include_guard(GLOBAL)
# NEW, iOS port: this file also builds the iOS app (CMAKE_SYSTEM_NAME iOS).
set(SGN_IOS OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(SGN_IOS ON)
endif()
# NEW, Android port: cross builds (iOS, Android) take the shaders of a macOS build, whose tools run on the Mac.
set(SGN_CROSS_SHADERS OFF)
if(SGN_IOS OR ANDROID)
  set(SGN_CROSS_SHADERS ON)
endif()
# Fase 3 (porting macOS/Linux): lo strato piattaforma su SDL3, solo fuori da Windows.
# La build Windows non include questo file: Win32, XAudio2 e DirectInput restano come sono.
# macOS: brew install sdl3. Linux: l'immagine tools/porting/linux-baseline.Dockerfile compila
# SDL3 3.4.18 dai sorgenti (archivio verificato con SHA-256).
# 3.2: time primitives (standard C++, no SDL) and SourceHostRebasedCounter without QPC.
add_library(sgn_platform_clock STATIC src/platform/clock.cpp src/platform/owner_queue.cpp
                                      src/source_host_counter_portable.cpp)
target_link_libraries(sgn_platform_clock PUBLIC project_options)
find_package(Threads REQUIRED)
target_link_libraries(sgn_platform_clock PUBLIC Threads::Threads)
if(BUILD_TESTING)
  add_executable(platform_clock_tests tests/platform_clock_tests.cpp)
  target_link_libraries(platform_clock_tests PRIVATE sgn_platform_clock)
  add_test(NAME platform_clock_contracts COMMAND platform_clock_tests)
endif()
# 3.3: software DirectSound (standard C++, no SDL); SDL3 only plays its output.
add_library(sgn_platform_soft_dsound STATIC src/platform/soft_dsound.cpp)
target_link_libraries(sgn_platform_soft_dsound PUBLIC project_options)
if(BUILD_TESTING)
  add_executable(platform_soft_dsound_tests tests/platform_soft_dsound_tests.cpp)
  target_link_libraries(platform_soft_dsound_tests PRIVATE sgn_platform_soft_dsound Threads::Threads)
  add_test(NAME platform_soft_dsound_contracts COMMAND platform_soft_dsound_tests)
endif()
# 3.3c: the portable core of the source music (the music files of source_music_runtime that
# include no Windows header) and its timer without WinMM (the timer thread posts, the owner
# thread pumps). The Windows build keeps source_music_runtime (main_audio_integration.cmake).
add_library(source_music_portable STATIC src/source_music_timer_dispatch_portable.cpp src/source_music_periodic.cpp
  src/source_music_initialization.cpp src/source_music_timer_entry_prefix.cpp src/source_music_wave_open.cpp
  src/source_music_levels.cpp src/source_music_open.cpp src/source_music_request.cpp src/source_music_calls.cpp
  src/source_music_buffer_size.cpp
  # 3.3c-3: the Windows-bound music files, NEW PORT forms (WAV reader on the portable MMIO, host
  # answers, runtime paths and clock) and the DirectSound music buffer on the software DirectSound.
  src/source_music_wave_portable.cpp src/source_music_host_portable.cpp src/source_music_runtime_portable.cpp
  src/source_music_buffer_directsound.cpp
  src/retail_pause_music.cpp) # set_music_words_45f8e0 (retail_pause_components.cmake is Windows-only)
target_link_libraries(source_music_portable PUBLIC race_session sgn_platform_clock source_music_buffer_size_portable
  sgn_platform_mmio sgn_platform_soft_dsound source_boot_config_native)
if(BUILD_TESTING)
  add_executable(source_music_timer_dispatch_portable_tests tests/source_music_timer_dispatch_portable_tests.cpp)
  target_link_libraries(source_music_timer_dispatch_portable_tests PRIVATE source_music_portable)
  add_test(NAME source_music_timer_dispatch_portable_contracts COMMAND source_music_timer_dispatch_portable_tests)
endif()
# 3.3c: read-only WinMM multimedia file I/O (RIFF chunks) for the source music reader.
add_library(sgn_platform_mmio STATIC src/platform/mmio.cpp)
target_link_libraries(sgn_platform_mmio PUBLIC project_options)
if(BUILD_TESTING)
  add_executable(platform_mmio_tests tests/platform_mmio_tests.cpp)
  target_link_libraries(platform_mmio_tests PRIVATE sgn_platform_mmio)
  add_test(NAME platform_mmio_contracts COMMAND platform_mmio_tests)
endif()

option(SGN_WITH_SDL3 "Strato piattaforma SDL3 fuori da Windows (Fase 3)" ON)
if(NOT SGN_WITH_SDL3)
  # No SDL3: WindowsAudioDevice is the no-output host of platform_audio_null.cpp.
  if(BUILD_TESTING)
    add_executable(platform_audio_null_tests tests/platform_audio_null_tests.cpp)
    target_link_libraries(platform_audio_null_tests PRIVATE source_audio_default_device_session)
    add_test(NAME platform_audio_null_contracts COMMAND platform_audio_null_tests)
  endif()
  return()
endif()
find_package(SDL3 3.4 CONFIG QUIET)
if(NOT SDL3_FOUND)
  message(FATAL_ERROR "SDL3 >= 3.4 non trovata. macOS: brew install sdl3; Linux: vedi "
                      "tools/porting/linux-baseline.Dockerfile. Per configurare senza lo strato "
                      "piattaforma: -DSGN_WITH_SDL3=OFF.")
endif()
add_library(sgn_platform_sdl3 STATIC src/platform/sdl3_runtime.cpp src/platform/win32_host.cpp)
target_link_libraries(sgn_platform_sdl3 PUBLIC project_options SDL3::SDL3 sgn_platform_clock)
if(BUILD_TESTING)
  add_executable(platform_sdl3_tests tests/platform_sdl3_tests.cpp)
  target_link_libraries(platform_sdl3_tests PRIVATE sgn_platform_sdl3)
  add_test(NAME platform_sdl3_contracts COMMAND platform_sdl3_tests)
endif()
# 3.3: the software DirectSound mixer played on the default SDL3 playback device.
add_library(sgn_platform_sdl3_audio STATIC src/platform/sdl3_audio_output.cpp)
target_link_libraries(sgn_platform_sdl3_audio PUBLIC sgn_platform_sdl3 sgn_platform_soft_dsound)
if(BUILD_TESTING)
  add_executable(platform_sdl3_audio_tests tests/platform_sdl3_audio_tests.cpp)
  target_link_libraries(platform_sdl3_audio_tests PRIVATE sgn_platform_sdl3_audio)
  add_test(NAME platform_sdl3_audio_contracts COMMAND platform_sdl3_audio_tests)
endif()
# 3.3b: WindowsAudioDevice's source DirectSound path on the software DirectSound, in place of
# the no-output host of platform_audio_null.cpp (portable_host_wiring.cmake).
set_property(TARGET platform_audio PROPERTY SOURCES src/platform_audio_portable.cpp src/platform_audio_stream_null.cpp)
target_link_libraries(platform_audio PUBLIC sgn_platform_sdl3_audio)
if(BUILD_TESTING)
  add_executable(platform_audio_portable_tests tests/platform_audio_portable_tests.cpp)
  target_link_libraries(platform_audio_portable_tests PRIVATE source_audio_default_device_session)
  add_test(NAME platform_audio_portable_contracts COMMAND platform_audio_portable_tests)
endif()
if(BUILD_TESTING)
  # 3.3c: the source music end to end on the software DirectSound and SDL's disk device.
  add_executable(source_music_portable_tests tests/source_music_portable_tests.cpp)
  target_link_libraries(source_music_portable_tests PRIVATE source_music_portable source_application_literals)
  add_test(NAME source_music_portable_contracts COMMAND source_music_portable_tests)
endif()
# 3.4: keyboard (GetKeyboardState) and joystick (DirectInput DIJOYSTATE) on SDL3, with the
# source's portable acquisition routines (their Windows libraries are in source_input.cmake).
add_library(sgn_platform_sdl3_input STATIC src/platform/sdl3_input.cpp src/menu_keyboard_acquisition.cpp
  src/menu_directinput_acquisition.cpp src/menu_input_producer.cpp)
target_link_libraries(sgn_platform_sdl3_input PUBLIC sgn_platform_sdl3)
if(SGN_IOS OR ANDROID)
  # NEW, iOS and Android ports: the on-screen touch controls (buttons, layouts, key state), read with the keyboard.
  target_sources(sgn_platform_sdl3_input PRIVATE src/platform/touch_controls.cpp)
endif()
if(SGN_IOS)
  # The iOS view (UIKit).
  target_sources(sgn_platform_sdl3_input PRIVATE src/platform/ios_touch_controls.mm)
  set_source_files_properties(src/platform/ios_touch_controls.mm PROPERTIES LANGUAGE CXX
    COMPILE_OPTIONS "-x;objective-c++;-fobjc-arc")
  target_link_libraries(sgn_platform_sdl3_input PUBLIC "-framework UIKit" "-framework QuartzCore")
endif()
if(BUILD_TESTING)
  add_executable(platform_sdl3_input_tests tests/platform_sdl3_input_tests.cpp)
  target_link_libraries(platform_sdl3_input_tests PRIVATE sgn_platform_sdl3_input)
  add_test(NAME platform_sdl3_input_contracts COMMAND platform_sdl3_input_tests)
endif()
# 3.5: the game window and its message loop: SDL events as the messages of the source window
# procedure 44E6D0 (source_application_window_messages.cpp, portable as it is), and the owner
# thread's posted work (OwnerQueue) run where Windows dispatches messages.
add_library(sgn_platform_sdl3_window STATIC src/platform/sdl3_window.cpp src/source_application_window_messages.cpp)
target_link_libraries(sgn_platform_sdl3_window PUBLIC sgn_platform_sdl3 sgn_platform_clock host_profiler)
if(BUILD_TESTING)
  add_executable(platform_sdl3_window_tests tests/platform_sdl3_window_tests.cpp)
  target_link_libraries(platform_sdl3_window_tests PRIVATE sgn_platform_sdl3_window)
  add_test(NAME platform_sdl3_window_contracts COMMAND platform_sdl3_window_tests)
endif()
# NEW, iOS port: Metal only (no Vulkan SDK on iOS). The shaders are the ones a macOS build generated
# (SGN_HOST_SHADER_DIR = <macOS build>/shaders): their tools run on the Mac, not on the iPhone.
if(SGN_CROSS_SHADERS)
  set(SGN_HOST_SHADER_DIR "" CACHE PATH "shaders/ of a macOS build of this tree (iOS or Android cross build)")
  if(NOT EXISTS "${SGN_HOST_SHADER_DIR}/sgn_polygon_vs_msl.h")
    message(FATAL_ERROR "Set SGN_HOST_SHADER_DIR to the shaders folder of a macOS build "
                        "(see tools/porting/build_ios.sh, build_android.sh).")
  endif()
endif()
# Fase 4.2: the Vulkan 1.3 rendering backend (docs/FASE4-PROPOSTA.md). macOS: brew install molten-vk
# vulkan-loader vulkan-headers; Linux images: libvulkan-dev and lavapipe (mesa-vulkan-drivers).
if(NOT SGN_IOS)
find_package(Vulkan 1.3 QUIET)
endif()
if(NOT Vulkan_FOUND AND NOT SGN_IOS)
  message(FATAL_ERROR "Vulkan >= 1.3 non trovato. macOS: brew install molten-vk vulkan-loader vulkan-headers; "
                      "Linux: vedi tools/porting/linux-baseline.Dockerfile.")
endif()
# Fase 4.4/4.7: one shader source. The HLSL lives in host_shader_text.hpp, shared with the D3D12 code;
# sgn_shader_text writes each variant and glslang's HLSL front end compiles it to SPIR-V.
if(SGN_CROSS_SHADERS)
  set(sgn_shader_dir ${SGN_HOST_SHADER_DIR})
  add_custom_target(sgn_polygon_shaders)
else()
find_program(SGN_GLSLANG NAMES glslangValidator glslang REQUIRED)
if(APPLE)
  find_program(SGN_SPIRV_CROSS NAMES spirv-cross REQUIRED) # brew install spirv-cross
endif()
set(sgn_shader_dir ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${sgn_shader_dir})
add_executable(sgn_shader_text tools/porting/shader_text.cpp)
target_link_libraries(sgn_shader_text PRIVATE project_options)
set(sgn_glslang_flags -V -D --hlsl-iomap --auto-map-locations --hlsl-offsets)
set(sgn_shader_headers)
# One compiled stage: variant, entry point, stage, C array name, extra glslang flags.
function(sgn_shader_stage variant entry stage array)
  get_property(written GLOBAL PROPERTY sgn_shader_texts)
  if(NOT variant IN_LIST written)
    set_property(GLOBAL APPEND PROPERTY sgn_shader_texts ${variant})
    add_custom_command(OUTPUT ${sgn_shader_dir}/${variant}.hlsl
      COMMAND sgn_shader_text ${variant} ${sgn_shader_dir}/${variant}.hlsl
      DEPENDS sgn_shader_text include/sgn/host_shader_text.hpp VERBATIM)
  endif()
  add_custom_command(OUTPUT ${sgn_shader_dir}/${array}.h
    COMMAND ${SGN_GLSLANG} ${sgn_glslang_flags} ${ARGN} -e ${entry} -S ${stage} --vn ${array}
            ${sgn_shader_dir}/${variant}.hlsl -o ${sgn_shader_dir}/${array}.h
    DEPENDS ${sgn_shader_dir}/${variant}.hlsl VERBATIM)
  list(APPEND sgn_shader_headers ${sgn_shader_dir}/${array}.h)
  if(APPLE)
    # Fase 4.7: the same SPIR-V to MSL. Binding numbers stay the indices of the Metal argument tables.
    add_custom_command(OUTPUT ${sgn_shader_dir}/${array}_msl.h
      COMMAND ${SGN_GLSLANG} ${sgn_glslang_flags} ${ARGN} -e ${entry} -S ${stage}
              ${sgn_shader_dir}/${variant}.hlsl -o ${sgn_shader_dir}/${array}.spv
      COMMAND ${SGN_SPIRV_CROSS} ${sgn_shader_dir}/${array}.spv --msl --msl-version 20400 --msl-decoration-binding
              --output ${sgn_shader_dir}/${array}.metal
      COMMAND sgn_shader_text --embed ${array}_msl ${sgn_shader_dir}/${array}.metal ${sgn_shader_dir}/${array}_msl.h
      DEPENDS ${sgn_shader_dir}/${variant}.hlsl VERBATIM)
    list(APPEND sgn_shader_headers ${sgn_shader_dir}/${array}_msl.h)
  endif()
  set(sgn_shader_headers ${sgn_shader_headers} PARENT_SCOPE)
endfunction()
sgn_shader_stage(polygon vs vert sgn_polygon_vs)
foreach(variant polygon polygon_a2c polygon_smooth polygon_a2c_smooth)
  sgn_shader_stage(${variant} ps frag sgn_${variant}_ps --shift-sampler-binding 2)
endforeach()
sgn_shader_stage(gamma vs vert sgn_gamma_vs)
foreach(variant gamma gamma_fxaa gamma_dither gamma_fxaa_dither)
  sgn_shader_stage(${variant} ps frag sgn_${variant}_ps --shift-UBO-binding 1 --shift-sampler-binding 2)
endforeach()
sgn_shader_stage(resolve ps frag sgn_resolve_ps)
foreach(entry reduce4 down up)
  sgn_shader_stage(post ${entry} frag sgn_post_${entry}_ps --shift-sampler-binding 2)
endforeach()
foreach(variant post_fxaa post_bloom post_fxaa_bloom)
  sgn_shader_stage(${variant} composite frag sgn_${variant}_ps --shift-sampler-binding 2)
endforeach()
add_custom_target(sgn_polygon_shaders DEPENDS ${sgn_shader_headers})
endif() # NOT SGN_CROSS_SHADERS: shader generation
if(NOT SGN_IOS)
add_library(sgn_render_vulkan STATIC src/render/vulkan_backend.cpp src/render/vma_implementation.cpp)
target_link_libraries(sgn_render_vulkan PUBLIC project_options sgn_platform_sdl3 Vulkan::Vulkan polygon_plan
  host_texture_upscale)
# Vendored Vulkan Memory Allocator 3.0.1 (MIT): third-party code, its warnings are not ours.
target_include_directories(sgn_render_vulkan SYSTEM PRIVATE third_party/vma)
target_include_directories(sgn_render_vulkan PRIVATE ${sgn_shader_dir})
add_dependencies(sgn_render_vulkan sgn_polygon_shaders)
set_source_files_properties(src/render/vma_implementation.cpp PROPERTIES COMPILE_OPTIONS "-w")
if(BUILD_TESTING)
  add_executable(render_vulkan_offscreen_tests tests/render_vulkan_offscreen_tests.cpp)
  target_link_libraries(render_vulkan_offscreen_tests PRIVATE sgn_render_vulkan)
  add_test(NAME render_vulkan_offscreen_contracts COMMAND render_vulkan_offscreen_tests)
  add_executable(render_vulkan_texture_tests tests/render_vulkan_texture_tests.cpp)
  target_link_libraries(render_vulkan_texture_tests PRIVATE sgn_render_vulkan)
  add_test(NAME render_vulkan_texture_contracts COMMAND render_vulkan_texture_tests)
  add_executable(render_vulkan_polygon_tests tests/render_vulkan_polygon_tests.cpp)
  target_link_libraries(render_vulkan_polygon_tests PRIVATE sgn_render_vulkan)
  add_test(NAME render_vulkan_polygon_contracts COMMAND render_vulkan_polygon_tests)
  add_executable(render_vulkan_surface_tests tests/render_vulkan_surface_tests.cpp)
  target_link_libraries(render_vulkan_surface_tests PRIVATE sgn_render_vulkan)
  add_test(NAME render_vulkan_surface_contracts COMMAND render_vulkan_surface_tests)
endif()
endif() # NOT SGN_IOS: Vulkan backend
# Fase 4.5: the Renderer of the source menu and the race on the backend, with the capture-side
# libraries it validates submissions with (on Windows they belong to the runtime block).
include(cmake/host_graphics.cmake)
add_library(sgn_renderer_portable STATIC src/renderer_portable.cpp src/host_frame_phase.cpp src/render/backend_select.cpp src/polygon_submission.cpp
  src/polygon_device_context.cpp src/host_texture_upscale_d3d12.cpp)
target_link_libraries(sgn_renderer_portable PUBLIC polygon_command_capture retail_device_setup
  host_graphics host_wide_layout host_texture_upscale)
if(SGN_IOS)
  target_compile_definitions(sgn_renderer_portable PRIVATE SGN_NO_VULKAN=1)
else()
  target_link_libraries(sgn_renderer_portable PUBLIC sgn_render_vulkan)
endif()
if(APPLE)
  # Fase 4.7: Metal beside Vulkan. Objective-C++ through the C++ rule, so the project's flags apply.
  add_library(sgn_render_metal STATIC src/render/metal_backend.mm)
  set_source_files_properties(src/render/metal_backend.mm PROPERTIES LANGUAGE CXX
    COMPILE_OPTIONS "-x;objective-c++;-fobjc-arc")
  target_link_libraries(sgn_render_metal PUBLIC project_options sgn_platform_sdl3 polygon_plan host_texture_upscale
    "-framework Metal" "-framework QuartzCore" "-framework Foundation")
  target_include_directories(sgn_render_metal PRIVATE ${sgn_shader_dir})
  add_dependencies(sgn_render_metal sgn_polygon_shaders)
  target_link_libraries(sgn_renderer_portable PUBLIC sgn_render_metal)
  if(BUILD_TESTING)
    # The same test sources and reference pixels as Vulkan, under Metal's debug layer.
    foreach(sgn_test polygon texture surface)
      add_executable(render_metal_${sgn_test}_tests tests/render_vulkan_${sgn_test}_tests.cpp tests/support/metal_as_vulkan.cpp)
      target_link_libraries(render_metal_${sgn_test}_tests PRIVATE sgn_render_metal)
      add_test(NAME render_metal_${sgn_test}_contracts COMMAND render_metal_${sgn_test}_tests)
      set_tests_properties(render_metal_${sgn_test}_contracts PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1")
    endforeach()
  endif()
endif()
if(BUILD_TESTING)
  add_executable(renderer_portable_tests tests/renderer_portable_tests.cpp)
  target_link_libraries(renderer_portable_tests PRIVATE sgn_renderer_portable)
  add_test(NAME renderer_portable_contracts COMMAND renderer_portable_tests)
endif()
if(NOT SGN_IOS)
# Hands-on check of the window backend (swapchain): build/sgn_vulkan_demo.
add_executable(sgn_vulkan_demo tools/porting/vulkan_demo.cpp)
target_link_libraries(sgn_vulkan_demo PRIVATE sgn_render_vulkan sgn_platform_sdl3_window)
# 3.6: hands-on check of the whole platform layer (window, 44E6D0 messages, keyboard, joystick,
# software DirectSound): build/sgn_platform_demo.
add_executable(sgn_platform_demo tools/porting/platform_demo.cpp)
target_link_libraries(sgn_platform_demo PRIVATE sgn_platform_sdl3_window sgn_platform_sdl3_input sgn_platform_sdl3_audio)
endif() # NOT SGN_IOS: desktop demos
if(NOT SGN_IOS)
if(BUILD_TESTING)
  # Starts and closes itself without a display (60 frames, SDL dummy video and audio).
  add_test(NAME platform_demo_smoke COMMAND sgn_platform_demo)
  set_tests_properties(platform_demo_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;SGN_DEMO_FRAMES=60" PASS_REGULAR_EXPRESSION "WM_QUIT: fine")
endif()
endif() # NOT SGN_IOS: platform demo
# Listening check, not a test: build/sgn_audio_demo plays on the default output device.
add_executable(sgn_audio_demo tools/porting/audio_demo.cpp)
target_link_libraries(sgn_audio_demo PRIVATE sgn_platform_sdl3_audio)
include(cmake/game_portable.cmake)
