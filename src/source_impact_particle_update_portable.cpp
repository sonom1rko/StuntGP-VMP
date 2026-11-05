#include "sgn/source_impact_particle_update_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_impact_particle_update_x64.asm,
// in instruction order: same arguments, offsets, branch conditions, operation order,
// roundings and store order. Register values are binary64 (53-bit precision control, see
// include/sgn/source_sprite_packet_portable.hpp); FST/FSTP DWORD round to binary32.
namespace sgn::retail::portable_x87
{
namespace
{
const double impact_one = std::bit_cast<float>(0x3f800000u);
const double impact_two = std::bit_cast<float>(0x40000000u);
const double impact_three = std::bit_cast<float>(0x40400000u);
const double impact_gravity_limit = std::bit_cast<float>(0x46d9038eu);
const double impact_random_scale = std::bit_cast<float>(0x38000100u);
const double impact_depth_scale = std::bit_cast<float>(0x42000000u); // 32

void store_u32(void *base, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
// impact_random_42f1c0: 463289 advances and publishes the shared generator word before the
// FILD of the signed sample; the product stays on the stack.
double random_42f1c0(std::uint32_t &state, double amplitude) noexcept
{
    state = state * 0x343fdu + 0x269ec3u;
    const auto sample = static_cast<std::int32_t>((state >> 16) & 0x7fffu) - 0x3fff;
    return double(sample) * amplitude * impact_random_scale;
}
} // namespace

void impact_move_415f5a(void *position, const void *velocity) noexcept
{
    store_f32(position, 0, load_f32(velocity, 0) + load_f32(position, 0));
    store_f32(position, 4, load_f32(velocity, 4) + load_f32(position, 4));
    store_f32(position, 8, load_f32(velocity, 8) + load_f32(position, 8));
}

void impact_gravity_401d70(void *velocity, const void *gravity) noexcept
{
    const double x = load_f32(velocity, 0), y = load_f32(velocity, 4), z = load_f32(velocity, 8);
    if (x * x + y * y + z * z > impact_gravity_limit) // TEST AH,41h; JZ done: ordered greater
        return;
    const double gx = load_f32(gravity, 0) * impact_one;             // stays in ST0
    const float gy = round_f32(load_f32(gravity, 4) * impact_one);   // [RSP]
    const float gz = round_f32(load_f32(gravity, 8) * impact_one);   // [RSP+4]
    store_f32(velocity, 0, gx + load_f32(velocity, 0));
    store_f32(velocity, 4, double(gy) + load_f32(velocity, 4));
    store_f32(velocity, 8, double(gz) + load_f32(velocity, 8));
}

void impact_decay_415f82(void *velocity, const float *decay) noexcept
{
    store_f32(velocity, 0, double(*decay) * load_f32(velocity, 0)); // decay reloaded for each lane
    store_f32(velocity, 4, double(*decay) * load_f32(velocity, 4));
    store_f32(velocity, 8, double(*decay) * load_f32(velocity, 8));
}

void impact_jitter_415fa5(void *particle, std::uint32_t *random) noexcept
{
    store_f32(particle, 0x18, random_42f1c0(*random, impact_three) * load_f32(particle, 0x438) + load_f32(particle, 0x18));
    store_f32(particle, 0x1c,
              std::fabs(random_42f1c0(*random, impact_two)) * load_f32(particle, 0x438) + load_f32(particle, 0x1c));
    store_f32(particle, 0x20, random_42f1c0(*random, impact_three) * load_f32(particle, 0x438) + load_f32(particle, 0x20));
}

void impact_length_415ebd(const void *motion, const std::uint32_t *velocity_w, std::uint32_t *payload,
                          float *travel_limit) noexcept
{
    const double zz = load_f32(motion, 8) * load_f32(motion, 8);
    const double yy = load_f32(motion, 4) * load_f32(motion, 4);
    *payload = *velocity_w; // the W copy happens between the products
    const double sum = zz + yy + load_f32(motion, 0) * load_f32(motion, 0);
    *travel_limit = round_f32(std::sqrt(sum));
}

void impact_reflect_421c30(void *motion, const void *normal) noexcept
{
    const double dot = load_f32(normal, 8) * load_f32(motion, 8) + load_f32(normal, 4) * load_f32(motion, 4) +
                       load_f32(normal, 0) * load_f32(motion, 0);
    const double scale = impact_two - (impact_one - impact_one); // restitution 1: exactly 2
    const double twice = dot * scale;
    const float push_x = round_f32(load_f32(normal, 0) * twice); // [RSP]
    const float push_y = round_f32(load_f32(normal, 4) * twice); // [RSP+4]
    const double push_z = twice * load_f32(normal, 8);           // stays in ST0
    store_f32(motion, 0, load_f32(motion, 0) - double(push_x));
    store_f32(motion, 4, load_f32(motion, 4) - double(push_y));
    store_f32(motion, 8, load_f32(motion, 8) - push_z);
}

std::uint32_t impact_project_41e410(const void *position, void *output,
                                    const detail::SourceImpactProjectionOwners *owners) noexcept
{
    const void *p = position, *m = owners->world_view;
    const double x = load_f32(p, 4) * load_f32(m, 0x10) + load_f32(p, 8) * load_f32(m, 0x20) +
                     load_f32(m, 0x00) * load_f32(p, 0) + load_f32(m, 0x30);
    const float y = round_f32(load_f32(p, 4) * load_f32(m, 0x14) + load_f32(p, 8) * load_f32(m, 0x24) +
                              load_f32(m, 0x04) * load_f32(p, 0) + load_f32(m, 0x34)); // [RSP] 41E463
    const double z = load_f32(p, 4) * load_f32(m, 0x18) + load_f32(p, 8) * load_f32(m, 0x28) +
                     load_f32(m, 0x08) * load_f32(p, 0) + load_f32(m, 0x38);
    const float spilled_z = round_f32(z);   // [RSP+4] 41E48A
    if (!(z >= double(*owners->near_plane))) // TEST AH,1; JZ visible: the unrounded depth
        return 0;
    const void *projection = owners->projection, *viewport = owners->viewport;
    const double clip_x = x * load_f32(projection, 0);                           // stays in ST0
    const float clip_y = round_f32(load_f32(projection, 0x14) * double(y));      // [RSP+8] 41E4B6
    const float inverse = round_f32(impact_one / (double(spilled_z) + impact_one)); // [RSP+12] 41E4C8
    const double screen_x = clip_x * (load_f32(viewport, 0x18) * double(inverse)) + load_f32(viewport, 0x10);
    const float screen_y = round_f32(load_f32(viewport, 0x1c) * double(inverse) * double(clip_y) +
                                     load_f32(viewport, 0x14)); // 41E4EE, spilled before the X store
    store_f32(output, 0, screen_x);
    store_u32(output, 4, bits_f32(screen_y));
    store_f32(output, 8, double(inverse) * impact_depth_scale);
    return 1;
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_impact_particle_update.cpp declares,
// with the same parameter types.
namespace px = sgn::retail::portable_x87;
using sgn::Vec3;
using sgn::retail::contact::Vector4;
extern "C" void sgn_source_impact_move_415f5a(Vector4 *position, const Vector4 *velocity) noexcept
{
    px::impact_move_415f5a(position, velocity);
}
extern "C" void sgn_source_impact_gravity_401d70(Vector4 *velocity, const Vec3 *gravity) noexcept
{
    px::impact_gravity_401d70(velocity, gravity);
}
extern "C" void sgn_source_impact_decay_415f82(Vector4 *velocity, const float *decay) noexcept
{
    px::impact_decay_415f82(velocity, decay);
}
extern "C" void sgn_source_impact_jitter_415fa5(sgn::retail::contact::effects::ImpactParticle *particle,
                                                std::uint32_t *random) noexcept
{
    px::impact_jitter_415fa5(particle, random);
}
extern "C" void sgn_source_impact_length_415ebd(const Vec3 *motion, const std::uint32_t *velocity_w,
                                                std::uint32_t *payload, float *travel_limit) noexcept
{
    px::impact_length_415ebd(motion, velocity_w, payload, travel_limit);
}
extern "C" void sgn_source_impact_reflect_421c30(Vec3 *motion, const Vector4 *normal) noexcept
{
    px::impact_reflect_421c30(motion, normal);
}
extern "C" std::uint32_t sgn_source_impact_project_41e410(const Vector4 *position, std::uint32_t *output,
                                                          const sgn::retail::detail::SourceImpactProjectionOwners *owners) noexcept
{
    return px::impact_project_41e410(position, output, owners);
}
#endif
