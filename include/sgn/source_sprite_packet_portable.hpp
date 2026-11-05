#pragma once

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_sprite_packet_x64.asm.
// Same pointer arguments, byte offsets, operation order, roundings and stores.
//
// Numeric premise: the source runs these x87 sequences with the precision
// control set to 53 bits and round-to-nearest (429510, also the Windows x64
// thread default). Under that control word every x87 operation on float
// operands rounds exactly like an IEEE binary64 operation (float products and
// sums stay far inside the binary64 exponent range), and FSTP DWORD rounds like
// a binary64 -> binary32 conversion. So binary64 here is bit-exact for every
// non-NaN result. A generated NaN (inf*0, inf-inf) is a NaN in both, but its
// sign/payload follows the host: x87 indefinite 0xFFC00000 vs. AArch64 default
// NaN 0x7FC00000. Requires -ffp-contract=off (no fused multiply-add).
namespace sgn::retail::portable_x87
{
// 43462F: right = forward x up, as the source orders it. XYZ stores only.
void sprite_cross_43462f(const void *forward, const void *up, void *right) noexcept;
// 4346CD..4347B4: inputs = six borrowed pointers (sprite, rectangle, right,
// up, forward, camera matrix); output XYZ only, W untouched.
void sprite_vertex_4346cd(const void *inputs, void *output) noexcept;
} // namespace sgn::retail::portable_x87
