#include "sgn/source_part_vertices_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"

// C++ form of src/source_part_vertices_x64.asm, in instruction order: every
// memory read and write happens in the same sequence as in the assembly.
// Register values are binary64 (53-bit precision control); FST/FSTP DWORD
// round to binary32, values only kept on the x87 stack are not rounded.
namespace sgn::retail::portable_x87
{
void part_vertex_clipped_429544(const float *model_view, const void *xyz, const float *values, void *output) noexcept
{
    const void *m = model_view, *v = xyz, *p = values;
    // [RSP] X and [RSP+4] Y spill as floats; camera Z stays in ST0.
    const float x = round_f32(load_f32(m, 0) * load_f32(v, 0) + load_f32(m, 16) * load_f32(v, 4) +
                              load_f32(m, 32) * load_f32(v, 8) + load_f32(m, 48));
    const float y = round_f32(load_f32(m, 4) * load_f32(v, 0) + load_f32(m, 20) * load_f32(v, 4) +
                              load_f32(m, 36) * load_f32(v, 8) + load_f32(m, 52));
    const double z = load_f32(m, 8) * load_f32(v, 0) + load_f32(m, 24) * load_f32(v, 4) +
                     load_f32(m, 40) * load_f32(v, 8) + load_f32(m, 56);
    const double projected_x = load_f32(p, 0) * x; // FST [R9]: stored rounded, kept unrounded
    store_f32(output, 0, projected_x);
    const float projected_y = round_f32(load_f32(p, 4) * y); // FST [RSP+8], FSTP [R9+4]
    store_f32(output, 4, projected_y);
    const double projected_z = load_f32(p, 8) * z + load_f32(p, 12); // FST [R9+8]
    store_f32(output, 8, projected_z);
    const float near_minus_z = round_f32(load_f32(p, 16) - projected_z);          // [RSP+12]
    const float negative_z = round_f32(-z);                                       // FCHS, FST [RSP+16]
    const float left = round_f32(-z - projected_x);                               // [RSP+20]
    const float right = round_f32(projected_x - z);                               // [RSP+24]
    const float bottom = round_f32(static_cast<double>(negative_z) - projected_y); // [RSP+28]
    const float top = round_f32(static_cast<double>(projected_y) - z);            // [RSP+32]
    // 42963D: camera Z to +28 before the mask is completed.
    std::uint32_t mask = (bits_f32(top) >> 26 & 32) | (bits_f32(bottom) >> 27 & 16);
    mask |= bits_f32(right) >> 28 & 8;
    mask |= bits_f32(left) >> 29 & 4;
    store_f32(output, 28, z);
    mask |= bits_f32(near_minus_z) >> 31;
    mask |= 2; // OR AL,2
    store_u16(output, 16, static_cast<std::uint16_t>(mask)); // 42964C: upper halfword retained
}
void part_vertex_inside_429673(const float *model_view, const void *xyz, const float *values, void *output) noexcept
{
    const void *m = model_view, *v = xyz, *p = values;
    // X stays in ST0; the Y and Z column sums start with the second term.
    const double x = load_f32(m, 16) * load_f32(v, 4) + load_f32(m, 32) * load_f32(v, 8) +
                     load_f32(m, 0) * load_f32(v, 0) + load_f32(m, 48);
    const float y = round_f32(load_f32(m, 20) * load_f32(v, 4) + load_f32(m, 36) * load_f32(v, 8) +
                              load_f32(m, 4) * load_f32(v, 0) + load_f32(m, 52)); // [RSP]
    const double z = load_f32(m, 24) * load_f32(v, 4) + load_f32(m, 40) * load_f32(v, 8) +
                     load_f32(m, 8) * load_f32(v, 0) + load_f32(m, 56);
    const float spilled_z = round_f32(z); // FST [RSP+4]
    store_f32(output, 28, z);             // W before XYZ
    store_f32(output, 0, load_f32(p, 0) * x);
    store_f32(output, 4, load_f32(p, 4) * y);
    store_f32(output, 8, load_f32(p, 8) * spilled_z + load_f32(p, 12));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_world_frame_consumers.cpp declares.
extern "C" void sgn_source_part_vertex_clipped_429544(const float *model_view, const void *xyz, const float *values,
                                                      void *output) noexcept
{
    sgn::retail::portable_x87::part_vertex_clipped_429544(model_view, xyz, values, output);
}
extern "C" void sgn_source_part_vertex_inside_429673(const float *model_view, const void *xyz, const float *values,
                                                     void *output) noexcept
{
    sgn::retail::portable_x87::part_vertex_inside_429673(model_view, xyz, values, output);
}
#endif
