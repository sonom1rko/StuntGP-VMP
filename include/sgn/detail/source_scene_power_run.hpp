#pragma once
#include "sgn/source_race_scene_small_children.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

// The 462BB0 POW call record shared by src/source_scene_crt_power.cpp and the two
// implementations of sgn_scene_crt_power_462bb0: src/source_scene_crt_power_x64.asm
// (Windows x64) and src/source_scene_crt_power_portable.cpp (porting macOS/Linux).
// Moved here from source_scene_crt_power.cpp so that both declare the same type.
namespace sgn::retail::detail
{
struct SourceScenePowerRun
{
    const SourceScenePowerArguments *input;
    const std::uint32_t *actual_bypass_636528;
    SourceSceneExtended80 output;
    std::uint16_t source_status;
    std::uint32_t source_frontier, required_child;
    std::uint16_t source_saved_control, source_temporary_control;
    std::uint32_t result_classification;
    std::uint64_t argument_base, argument_exponent, result_spill;
    // Actual4661D0 locals: _exception{type,name,arg1,arg2,retval}32 bytes.
    // Published only on a reached46620B boundary, never zero-filled as a result.
    std::array<std::uint32_t, 8> error_record;
};
static_assert(offsetof(SourceScenePowerRun, output) == 16 && offsetof(SourceScenePowerRun, source_status) == 26);
static_assert(offsetof(SourceScenePowerRun, source_frontier) == 28 && offsetof(SourceScenePowerRun, required_child) == 32);
static_assert(offsetof(SourceScenePowerRun, source_saved_control) == 36 &&
              offsetof(SourceScenePowerRun, source_temporary_control) == 38);
static_assert(offsetof(SourceScenePowerRun, result_classification) == 40 &&
              offsetof(SourceScenePowerRun, argument_base) == 48);
static_assert(offsetof(SourceScenePowerRun, argument_exponent) == 56 &&
              offsetof(SourceScenePowerRun, result_spill) == 64);
static_assert(offsetof(SourceScenePowerRun, error_record) == 72);
} // namespace sgn::retail::detail

// 0: result in output; 1: transport not admitted; 2: special operand path not implemented;
// 3: underflow/overflow classification; 4: precision exception continuation required.
extern "C" std::uint32_t sgn_scene_crt_power_462bb0(sgn::retail::detail::SourceScenePowerRun *);
namespace sgn::retail::portable_x87
{
// The same call without MASM (src/source_scene_crt_power_portable.cpp; GCC/Clang, CORE-MATH).
std::uint32_t scene_crt_power_462bb0(detail::SourceScenePowerRun *run) noexcept;
} // namespace sgn::retail::portable_x87
