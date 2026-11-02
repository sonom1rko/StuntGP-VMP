include_guard(GLOBAL)
# Porting macOS/Linux (Fase 2): one switch between the MASM x64 sources and their
# portable C++ translations. The assembly stays the Windows x64 MSVC build; every
# other build links the C++ form, which exports the same extern "C" symbols.
if(WIN32 AND MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "ARM")
  set(SGN_SOURCE_X64_ASM ON)
else()
  set(SGN_SOURCE_X64_ASM OFF)
endif()

# Translations are built everywhere, so Windows can compare them with the assembly.
add_library(source_sprite_packet_portable STATIC src/source_sprite_packet_portable.cpp)
target_link_libraries(source_sprite_packet_portable PUBLIC project_options)
if(NOT SGN_SOURCE_X64_ASM)
  target_compile_definitions(source_sprite_packet_portable PRIVATE SGN_PORTABLE_SOURCE_X64_ASM)
endif()

if(BUILD_TESTING)
  # Differential test: C++ translation vs. the .asm text run by tests/support/x87_asm_interpreter.hpp,
  # and on Windows x64 also vs. the real assembly.
  add_executable(source_sprite_packet_portable_tests tests/source_sprite_packet_portable_tests.cpp)
  target_link_libraries(source_sprite_packet_portable_tests PRIVATE source_sprite_packet_portable)
  if(SGN_SOURCE_X64_ASM)
    target_sources(source_sprite_packet_portable_tests PRIVATE src/source_sprite_packet_x64.asm)
    target_compile_definitions(source_sprite_packet_portable_tests PRIVATE SGN_TEST_SOURCE_ASM)
  endif()
  add_test(NAME source_sprite_packet_portable_contracts
           COMMAND source_sprite_packet_portable_tests "${CMAKE_SOURCE_DIR}/src/source_sprite_packet_x64.asm")
endif()
