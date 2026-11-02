#include "sgn/source_sprite_packet_portable.hpp"
#include <cstdint>
#include <cstring>

// Line comments name the x87 instruction of src/source_sprite_packet_x64.asm
// that each operation reproduces. x87 values are binary64 (53-bit precision
// control, see the header); every FSTP DWORD is an explicit float conversion.
namespace sgn::retail::portable_x87
{
namespace
{
double f32(const void *base, std::size_t offset) noexcept // FLD DWORD PTR [base+offset]
{
    float value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
void store_f32(void *base, std::size_t offset, double value) noexcept // FSTP DWORD PTR [base+offset]
{
    const auto rounded = static_cast<float>(value);
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &rounded, sizeof rounded);
}
const void *pointer(const void *inputs, std::size_t index) noexcept // MOV r64,QWORD PTR [r10+8*index]
{
    const void *value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(inputs) + 8 * index, sizeof value);
    return value;
}
} // namespace
void sprite_cross_43462f(const void *forward, const void *up, void *right) noexcept
{
    // RCX=forward, RDX=up, R8=right. FSUBP ST(1),ST(0): ST(1) - ST(0).
    store_f32(right, 0, f32(forward, 8) * f32(up, 4) - f32(forward, 4) * f32(up, 8));
    store_f32(right, 4, f32(forward, 0) * f32(up, 8) - f32(up, 0) * f32(forward, 8));
    store_f32(right, 8, f32(up, 0) * f32(forward, 4) - f32(forward, 0) * f32(up, 4));
}
void sprite_vertex_4346cd(const void *inputs, void *output) noexcept
{
    const void *sprite = pointer(inputs, 0);    // RCX
    const void *rectangle = pointer(inputs, 1); // RDX
    const void *right = pointer(inputs, 2);     // R8
    const void *up = pointer(inputs, 3);        // R9
    const void *forward = pointer(inputs, 4);   // RAX
    // Three scaled rectangle terms, kept on the stack as A (ST2), B (ST1), C (ST0).
    const double a = f32(rectangle, 0) * f32(sprite, 40);
    const double b = f32(sprite, 44) * f32(rectangle, 4);
    const double c = f32(rectangle, 8) * f32(sprite, 48);
    // [RSP] and [RSP+4]: X and Y leave the stack as floats.
    const double x = static_cast<float>(f32(forward, 0) * c + f32(up, 0) * b + f32(right, 0) * a);
    const double y = static_cast<float>(f32(forward, 4) * c + f32(right, 4) * a + f32(up, 4) * b);
    // Z stays in ST0 at register precision: (A*R2 + F2*C) + U2*B, then FSTP ST(0) twice.
    const double z = a * f32(right, 8) + f32(forward, 8) * c + f32(up, 8) * b;
    const void *matrix = pointer(inputs, 5); // R8 reloaded
    // [RSP+8] and [RSP+12]: rotated X and Y as floats; the third row stays in ST0.
    const double p0 = static_cast<float>(z * f32(matrix, 32) + y * f32(matrix, 16) + x * f32(matrix, 0));
    const double p1 = static_cast<float>(x * f32(matrix, 4) + z * f32(matrix, 36) + y * f32(matrix, 20));
    const double p2 = x * f32(matrix, 8) + z * f32(matrix, 40) + y * f32(matrix, 24);
    store_f32(output, 0, p0 + f32(sprite, 24));
    store_f32(output, 4, p1 + f32(sprite, 28));
    store_f32(output, 8, p2 + f32(sprite, 32));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the same extern "C" entry points the assembly exports,
// declared with the types source_sprite_packet_writer.cpp uses.
struct SourceSpriteVertexInputs;
extern "C" void sgn_source_sprite_cross_43462f(const void *forward, const void *up, void *right) noexcept
{
    sgn::retail::portable_x87::sprite_cross_43462f(forward, up, right);
}
extern "C" void sgn_source_sprite_vertex_4346cd(const SourceSpriteVertexInputs *inputs, void *output) noexcept
{
    sgn::retail::portable_x87::sprite_vertex_4346cd(inputs, output);
}
#endif
