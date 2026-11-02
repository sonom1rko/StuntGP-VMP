#include "sgn/source_vehicle_draw_graph_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// C++ form of src/source_vehicle_draw_graph_x64.asm, in instruction order.
// Register values are binary64 (53-bit precision control); comparisons follow
// the FCOM/FNSTSW tests ("TEST AH,41h; JNZ" is taken for <=, = and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
const double detail_scale = std::bit_cast<float>(0x404ccccdu); // 3.2
const double detail_mid = std::bit_cast<float>(0x459c4000u);   // 5000
const double detail_far = std::bit_cast<float>(0x461c4000u);   // 10000
const double detail_close = std::bit_cast<float>(0x453b8000u); // 3000

std::uint32_t load_u32(const void *base, std::size_t offset) noexcept
{
    std::uint32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
void store_u32(void *base, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
} // namespace

std::uint32_t vehicle_detail_42b580(const void *point, const void *camera_position, const void *forward,
                                    const void *lens, const std::uint32_t *quality) noexcept
{
    const double dx = load_f32(point, 0) - load_f32(camera_position, 0);
    const double dy = load_f32(point, 4) - load_f32(camera_position, 4);
    const double dz = load_f32(point, 8) - load_f32(camera_position, 8);
    // (DZ*F8 + DY*F4) + DX*F0, then *3.2 and /lens, all on the stack.
    const double depth = (dz * load_f32(forward, 8) + dy * load_f32(forward, 4) + dx * load_f32(forward, 0)) *
                         detail_scale / load_f32(lens, 0);
    std::uint32_t level;
    if (depth > detail_mid)
        level = depth > detail_far ? 3 : 2;
    else
        level = depth > detail_close ? 1 : 0;
    const std::uint32_t q = *quality; // unsigned CMP/JNC
    if (q < 0x19)
        level += 2;
    else if (q < 0x32)
        ++level;
    return level > 3 ? 3 : level;
}

void vehicle_shadow_pose_41c44c(void *pose, const void *const *inputs) noexcept
{
    const void *position = inputs[0];
    store_u32(pose, 0, load_u32(position, 0));
    store_u32(pose, 4, load_u32(position, 4));
    store_u32(pose, 8, load_u32(position, 8));
    const void *forward = inputs[1];
    store_u32(pose, 12, load_u32(position, 12));
    store_u32(pose, 32, load_u32(forward, 0));
    store_u32(pose, 36, load_u32(forward, 4));
    store_u32(pose, 40, load_u32(forward, 8));
    const void *normal = inputs[2];
    store_u32(pose, 44, load_u32(forward, 12));
    store_u32(pose, 48, load_u32(normal, 0));
    std::uint32_t word = load_u32(normal, 4);
    double x = load_f32(pose, 32); // forward.X stays in ST0 across the next copies
    store_u32(pose, 52, word);
    word = load_u32(normal, 8);
    x += load_f32(pose, 0);
    store_u32(pose, 56, word);
    store_u32(pose, 60, load_u32(normal, 12));
    const void *scale = inputs[3];
    store_u32(pose, 16, load_u32(scale, 0)); // three fresh scale reads
    store_u32(pose, 20, load_u32(scale, 0));
    word = load_u32(scale, 0);
    store_f32(pose, 32, x);
    const double y = load_f32(pose, 36) + load_f32(pose, 4);
    store_u32(pose, 24, word);
    store_f32(pose, 36, y);
    store_f32(pose, 40, load_f32(pose, 40) + load_f32(pose, 8));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_vehicle_draw_graph.cpp declares.
extern "C" std::uint32_t sgn_source_vehicle_detail_42b580(const void *point, const void *camera_position,
                                                          const void *forward, const void *lens,
                                                          const std::uint32_t *quality) noexcept
{
    return sgn::retail::portable_x87::vehicle_detail_42b580(point, camera_position, forward, lens, quality);
}
extern "C" void sgn_source_vehicle_shadow_pose_41c44c(void *pose, const void *const *inputs) noexcept
{
    sgn::retail::portable_x87::vehicle_shadow_pose_41c44c(pose, inputs);
}
#endif
