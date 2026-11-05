#include "sgn/source_world_lighting_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <initializer_list>

// C++ form of src/source_world_lighting_x64.asm, in instruction order: every
// memory read and write happens in the same sequence as in the assembly.
// Register values are binary64 (53-bit precision control); FST/FSTP DWORD round
// to binary32, values kept on the x87 stack (also after FST) are not rounded.
// Branches follow the FCOM C3/C2/C0 tests: "TEST AH,41h; JZ" is taken only for an
// ordered greater-than, "TEST AH,1; JZ" only for ordered greater-or-equal, so
// every NaN takes the other branch, exactly like the written C++ comparisons.
namespace sgn::retail::portable_x87
{
namespace
{
// .const section, as bit patterns.
const double light_one = std::bit_cast<float>(0x3f800000u);
const double light_radius = std::bit_cast<float>(0x43fa0000u);      // 500
const double light_far_radius = std::bit_cast<float>(0x459c4000u);  // 5000
const double light_scale = std::bit_cast<float>(0x437f0000u);       // 255
const double light_half_scale = std::bit_cast<float>(0x443f4000u);  // 765
const double light_half = std::bit_cast<float>(0x3f000000u);        // 0.5
const double fade_delta = std::bit_cast<float>(0x3e4ccccdu);
const double fade_zero = std::bit_cast<float>(0x00000000u);
const double fade_current_down = std::bit_cast<float>(0xbd4ccccdu);
const double fade_current_threshold = std::bit_cast<float>(0x40400000u); // 3
const double fade_blend_up = std::bit_cast<float>(0x3bf5c28fu);
const double fade_blend_down = std::bit_cast<float>(0x3d4ccccdu);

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
void store_float(void *base, std::size_t offset, float value) noexcept // MOV of an already spilled float
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
// light_dot macro: (L28*V8 + L24*V4) + L20*V0, kept in ST0.
double light_dot(const void *light, const void *vector) noexcept
{
    return load_f32(light, 0x28) * load_f32(vector, 8) + load_f32(light, 0x24) * load_f32(vector, 4) +
           load_f32(light, 0x20) * load_f32(vector, 0);
}
} // namespace

std::uint32_t light_visibility_42d9e7(void *light, const void *const *bundle) noexcept
{
    const void *camera = bundle[0];
    const float relative_x = round_f32(load_f32(light, 0x10) - load_f32(camera, 0)); // [RSP]
    const double relative_y = load_f32(light, 0x14) - load_f32(camera, 4);
    store_float(light, 0x20, relative_x);
    const float spilled_y = round_f32(relative_y); // [RSP+4]
    const double relative_z = load_f32(light, 0x18) - load_f32(camera, 8);
    store_float(light, 0x24, spilled_y);
    const float spilled_z = round_f32(relative_z); // [RSP+8]
    if (load_u32(light, 4) != 0)
    {
        // Point light: strength below 1 (or NaN) uses 1.0 for the 500-unit radius.
        const bool strength_at_least_one = load_f32(light, 8) >= light_one; // FCOMP; TEST AH,1; JZ
        store_float(light, 0x28, spilled_z);
        const double strength = strength_at_least_one ? load_f32(light, 8) : light_one;
        const float radius = round_f32(strength * light_radius); // [RSP+12]
        std::uint32_t visible = 1;
        if (light_dot(light, bundle[1]) > load_f32(bundle[3], 0))
            visible = 0;
        else
        {
            const auto *plane = static_cast<const std::uint8_t *>(bundle[2]);
            for (unsigned i = 0; i < 4; ++i, plane += 16)
                if (light_dot(light, plane) > radius)
                {
                    visible = 0;
                    break;
                }
        }
        store_u32(light, 0x84, load_u32(light, 0x50) == 3 ? visible : 0); // CMOVE
        return visible;
    }
    // Directional light: always returns 1; +84h records inclusion.
    store_float(light, 0x28, spilled_z);
    std::uint32_t included = 0;
    if (load_u32(light, 0x50) == 3)
    {
        const double dot = light_dot(light, bundle[1]);
        if (!(dot > load_f32(bundle[3], 0)) && dot >= load_f32(bundle[4], 0))
        {
            included = 1;
            const auto *plane = static_cast<const std::uint8_t *>(bundle[2]);
            for (unsigned i = 0; i < 4; ++i, plane += 16)
                if (light_dot(light, plane) > light_far_radius)
                {
                    included = 0;
                    break;
                }
        }
    }
    store_u32(light, 0x84, included);
    return 1;
}

void light_rotation_44fb00(const float *samples, float *rotation) noexcept
{
    // FLD order cx, cy, cz, sx, sy, sz; sz is spilled to [RSP+16] (exact) first.
    const double cx = load_f32(samples, 0), cy = load_f32(samples, 4), cz = load_f32(samples, 8);
    const double sx = load_f32(samples, 12), sy = load_f32(samples, 16), sz = load_f32(samples, 20);
    for (const std::size_t offset : {0x0cu, 0x1cu, 0x2cu, 0x30u, 0x34u, 0x38u})
        store_u32(rotation, offset, 0);
    store_f32(rotation, 0x00, cz * cy);
    store_u32(rotation, 0x3c, 0x3f800000u);
    store_f32(rotation, 0x04, sz * cy);
    store_f32(rotation, 0x08, -sy);
    const double sy_sx = sy * sx;
    store_f32(rotation, 0x10, sy_sx * cz - sz * cx);
    store_f32(rotation, 0x14, sy_sx * sz + cz * cx);
    store_f32(rotation, 0x18, sx * cy);
    const double sy_cx = sy * cx;
    store_f32(rotation, 0x20, sz * sx + sy_cx * cz);
    store_f32(rotation, 0x24, sy_cx * sz - sx * cz);
    store_f32(rotation, 0x28, cy * cx);
}

void light_rotate_44eb8f(float *direction, const float *rotation) noexcept
{
    // The three inputs stay on the x87 stack across the in-place stores.
    const double x = load_f32(direction, 0), y = load_f32(direction, 4), z = load_f32(direction, 8);
    store_f32(direction, 0, load_f32(rotation, 32) * z + load_f32(rotation, 16) * y + load_f32(rotation, 0) * x);
    store_f32(direction, 4, load_f32(rotation, 36) * z + load_f32(rotation, 20) * y + load_f32(rotation, 4) * x);
    store_f32(direction, 8, load_f32(rotation, 40) * z + load_f32(rotation, 24) * y + load_f32(rotation, 8) * x);
}

void model_light_basis_44efd0(float *destination, const float *outer, const float *part) noexcept
{
    const void *o = outer, *p = part;
    for (const std::size_t row : {0u, 16u, 32u})
    {
        store_f32(destination, row + 0,
                  load_f32(p, 32) * load_f32(o, row + 8) + load_f32(o, row + 4) * load_f32(p, 16) +
                      load_f32(p, 0) * load_f32(o, row + 0));
        store_f32(destination, row + 4,
                  load_f32(o, row + 4) * load_f32(p, 20) + load_f32(p, 4) * load_f32(o, row + 0) +
                      load_f32(o, row + 8) * load_f32(p, 36));
        store_f32(destination, row + 8,
                  load_f32(o, row + 4) * load_f32(p, 24) + load_f32(p, 8) * load_f32(o, row + 0) +
                      load_f32(o, row + 8) * load_f32(p, 40));
    }
}

void model_light_camera_42b406(const float *camera, float *scaled) noexcept
{
    for (const std::size_t offset : {0u, 4u, 8u})
        store_f32(scaled, offset, load_f32(camera, offset) * light_scale);
}

void model_light_position_42b462(const void *part, const void *outer, float *output, std::uint32_t *offset) noexcept
{
    store_f32(output, 0, load_f32(part, 0) + load_f32(outer, 0));
    store_f32(output, 4, load_f32(part, 4) + load_f32(outer, 4));
    const double z = load_f32(part, 8) + load_f32(outer, 8);
    store_u32(offset, 0, 0); // reset before the last Z spill
    store_f32(output, 8, z);
}

void model_light_record_42b499(void *light, void *prepared, const float *rotation, const float *camera_position,
                               std::uint32_t *offset) noexcept
{
    const void *r = rotation, *cp = camera_position;
    const double a = load_f32(light, 0x30) * light_scale, b = load_f32(light, 0x34) * light_scale,
                 c = load_f32(light, 0x38) * light_scale;
    const double ar0 = a * load_f32(r, 0x00), cr8 = c * load_f32(r, 0x20);
    store_u32(offset, 0, load_u32(offset, 0) + 0x24); // 42B4BD, before the first output
    store_f32(prepared, 0, ar0 + cr8 + b * load_f32(r, 0x10));
    store_f32(prepared, 4, a * load_f32(r, 0x04) + c * load_f32(r, 0x24) + b * load_f32(r, 0x14));
    store_f32(prepared, 8, a * load_f32(r, 0x08) + c * load_f32(r, 0x28) + b * load_f32(r, 0x18));
    store_f32(light, 0x20, load_f32(light, 0x10) - load_f32(cp, 12));
    store_f32(light, 0x24, load_f32(light, 0x14) - load_f32(cp, 16));
    store_f32(light, 0x28, load_f32(light, 0x18) - load_f32(cp, 20));
    const double q0 = load_f32(cp, 0) + load_f32(prepared, 0);        // stays in ST0
    const float q1 = round_f32(load_f32(cp, 4) + load_f32(prepared, 4)); // [RSP+16]
    const float q2 = round_f32(load_f32(cp, 8) + load_f32(prepared, 8)); // [RSP+20]
    const double s0 = q0 * light_half_scale;
    const float s1 = round_f32(q1 * light_half_scale);
    const float s2 = round_f32(q2 * light_half_scale);
    store_f32(prepared, 16, s0 * light_half);
    store_f32(prepared, 20, s1 * light_half);
    store_f32(prepared, 24, s2 * light_half);
}

std::uint32_t light_fade_42d88f(void *fields, std::uint32_t forced) noexcept
{
    if (forced != 0)
    {
        store_u32(fields, 4, 0x3f800000u);
        store_u32(fields, 0, 0x3f800000u);
        return 0x3f800000u;
    }
    const double difference = load_f32(fields, 0) - load_f32(fields, 4);
    if (std::fabs(difference) > fade_delta)
    {
        const double step = difference > fade_zero ? light_half : fade_current_down;
        store_f32(fields, 4, load_f32(fields, 4) + step);
    }
    const bool above_threshold = load_f32(fields, 4) > fade_current_threshold;
    if (above_threshold)
    {
        const double blend = load_f32(fields, 8) + fade_blend_up; // FST keeps it unrounded
        store_f32(fields, 8, blend);
        if (blend > light_one)
            store_u32(fields, 8, 0x3f800000u);
    }
    else
    {
        const double blend = load_f32(fields, 8) - fade_blend_down;
        store_f32(fields, 8, blend);
        if (!(blend >= fade_zero))
            store_u32(fields, 8, 0);
    }
    return bits_f32(round_f32(load_f32(fields, 4) - load_f32(fields, 8)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points that source_world_lighting.cpp and
// source_world_frame_consumers.cpp declare (dot/ftol/point: detail/world_vertex_kernels.hpp).
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_source_light_fade_42d88f(void *fields, std::uint32_t forced) noexcept
{
    return px::light_fade_42d88f(fields, forced);
}
extern "C" std::uint32_t sgn_source_light_visibility_42d9e7(void *light, const void *const *bundle) noexcept
{
    return px::light_visibility_42d9e7(light, bundle);
}
extern "C" void sgn_source_light_rotation_44fb00(const float *samples, float *rotation) noexcept
{
    px::light_rotation_44fb00(samples, rotation);
}
extern "C" void sgn_source_light_rotate_44eb8f(float *direction, const float *rotation) noexcept
{
    px::light_rotate_44eb8f(direction, rotation);
}
extern "C" void sgn_source_model_light_basis_44efd0(float *destination, const float *outer, const float *part) noexcept
{
    px::model_light_basis_44efd0(destination, outer, part);
}
extern "C" void sgn_source_model_light_camera_42b406(const float *camera, float *scaled) noexcept
{
    px::model_light_camera_42b406(camera, scaled);
}
extern "C" void sgn_source_model_light_position_42b462(const void *part, const void *outer, float *output,
                                                       std::uint32_t *offset) noexcept
{
    px::model_light_position_42b462(part, outer, output, offset);
}
extern "C" void sgn_source_model_light_record_42b499(void *light, void *prepared, const float *rotation,
                                                     const float *camera_position, std::uint32_t *offset) noexcept
{
    px::model_light_record_42b499(light, prepared, rotation, camera_position, offset);
}
#endif
