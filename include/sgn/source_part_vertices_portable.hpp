#pragma once

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_part_vertices_x64.asm,
// same arguments, offsets, operation order, roundings and store order. Numeric
// premise and NaN note: include/sgn/source_sprite_packet_portable.hpp.
namespace sgn::retail::portable_x87
{
// 429544..429650: model_view = actual 61C428 (4x4 floats), xyz = source XYZ,
// values = px/py/pz/offset/near, output = actual 32-byte vertex. Stores X, Y, Z
// at 0/4/8, camera Z at 28 and the clip mask halfword at 16 (upper half kept).
void part_vertex_clipped_429544(const float *model_view, const void *xyz, const float *values, void *output) noexcept;
// 429673..42971A: same arguments; stores camera Z at 28 BEFORE X, Y, Z.
void part_vertex_inside_429673(const float *model_view, const void *xyz, const float *values, void *output) noexcept;
} // namespace sgn::retail::portable_x87
