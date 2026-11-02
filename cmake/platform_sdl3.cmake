include_guard(GLOBAL)
# Fase 3 (porting macOS/Linux): lo strato piattaforma su SDL3, solo fuori da Windows.
# La build Windows non include questo file: Win32, XAudio2 e DirectInput restano come sono.
# macOS: brew install sdl3. Linux: l'immagine tools/porting/linux-baseline.Dockerfile compila
# SDL3 3.4.18 dai sorgenti (archivio verificato con SHA-256).
# 3.2: time primitives (standard C++, no SDL) and SourceHostRebasedCounter without QPC.
add_library(sgn_platform_clock STATIC src/platform/clock.cpp src/source_host_counter_portable.cpp)
target_link_libraries(sgn_platform_clock PUBLIC project_options)
find_package(Threads REQUIRED)
target_link_libraries(sgn_platform_clock PUBLIC Threads::Threads)
if(BUILD_TESTING)
  add_executable(platform_clock_tests tests/platform_clock_tests.cpp)
  target_link_libraries(platform_clock_tests PRIVATE sgn_platform_clock)
  add_test(NAME platform_clock_contracts COMMAND platform_clock_tests)
endif()

option(SGN_WITH_SDL3 "Strato piattaforma SDL3 fuori da Windows (Fase 3)" ON)
if(NOT SGN_WITH_SDL3)
  return()
endif()
find_package(SDL3 3.4 CONFIG QUIET)
if(NOT SDL3_FOUND)
  message(FATAL_ERROR "SDL3 >= 3.4 non trovata. macOS: brew install sdl3; Linux: vedi "
                      "tools/porting/linux-baseline.Dockerfile. Per configurare senza lo strato "
                      "piattaforma: -DSGN_WITH_SDL3=OFF.")
endif()
add_library(sgn_platform_sdl3 STATIC src/platform/sdl3_runtime.cpp)
target_link_libraries(sgn_platform_sdl3 PUBLIC project_options SDL3::SDL3)
if(BUILD_TESTING)
  add_executable(platform_sdl3_tests tests/platform_sdl3_tests.cpp)
  target_link_libraries(platform_sdl3_tests PRIVATE sgn_platform_sdl3)
  add_test(NAME platform_sdl3_contracts COMMAND platform_sdl3_tests)
endif()
