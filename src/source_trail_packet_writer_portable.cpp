#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_trail_packet_writer_x64.asm (4344AD..43452D).
namespace sgn::retail::portable_x87
{
void trail_vertex_4344ad(const SourceTrailBillboardInputs *inputs, void *out) noexcept
{
    const void *p = inputs->trail, *r = inputs->rectangle, *m = inputs->matrix;
    const double a = load_f32(r, 0) * load_f32(p, 0x10), b = load_f32(p, 0x14) * load_f32(r, 4),
                 c = load_f32(r, 8) * load_f32(p, 0x18);
    const float x = round_f32(a * load_f32(m, 0x00) + c * load_f32(m, 0x20) + b * load_f32(m, 0x10)); // 4344F0
    const float y = round_f32(a * load_f32(m, 0x04) + c * load_f32(m, 0x24) + b * load_f32(m, 0x14)); // 434506
    const double z = c * load_f32(m, 0x28) + b * load_f32(m, 0x18) + a * load_f32(m, 0x08);
    store_f32(out, 0, double(x) + load_f32(p, 0));
    store_f32(out, 4, double(y) + load_f32(p, 4));
    store_f32(out, 8, z + load_f32(p, 8)); // destination W untouched
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_trail_vertex_4344ad(const SourceTrailBillboardInputs *inputs, void *out) noexcept
{
    sgn::retail::portable_x87::trail_vertex_4344ad(inputs, out);
}
#endif
