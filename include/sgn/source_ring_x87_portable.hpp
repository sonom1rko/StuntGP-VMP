#pragma once
#include "sgn/source_ring_x87.hpp"
#include <array>
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): the x87 unit that RingX87 drives, in software, for builds
// without MASM (src/source_ring_x87_portable.cpp). One state per thread, shared by every
// RingX87 of that thread exactly as the host unit is (a RingX87 inside a publish()..recapture()
// window sees the values the outer one left on the stack).
//
// Modelled: eight physical registers holding binary64 values (53-bit precision control, see
// include/sgn/source_sprite_packet_portable.hpp), TOP, the valid/empty tags, the control word,
// C0/C2/C3. Masked stack faults behave as on the x87 (overflow and empty operands give the QNaN
// indefinite, FISTP gives the integer indefinite). NaN results follow the x87 rules: an invalid
// operation gives the indefinite 0xFFF8000000000000, a NaN operand propagates quieted, and of two
// NaNs the one with the larger significand wins (on equal significands the destination: not
// verified on hardware, decision B).
// Not modelled: the sticky exception flags, SF, ES and B (read as 0) and C1 (read as 0). No
// caller reads them: they test C0/C3 only, and on Windows those flags also collect what any other
// x87 code of the process left there.
// NEW boundary: a control word with precision other than 53 bits or an unmasked exception, and a
// rounding store or arithmetic outside round-to-nearest, stop the process (std::abort); the only
// control words the callers load are the captured one and that word with RC=chop around FISTP.
namespace sgn::retail::portable_x87
{
struct RingX87State
{
    std::array<double, 8> physical{};
    std::uint8_t valid = 0; // bit k: physical register k is not empty
    std::uint8_t top = 0;
    std::uint16_t control = 0x027f; // Windows x64 thread default, the same as 429510 sets
    bool c0 = false, c2 = false, c3 = false;
};
std::uint64_t ring_x87_op(RingX87Op code, std::uint64_t slot) noexcept; // same QWORD as the sgn_ring_x87n_* leaf
RingX87State &ring_x87_state() noexcept;                                // this thread's unit (tests)
} // namespace sgn::retail::portable_x87
