#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_config_x64.asm (4349A2/434AC2 store,
// 40A1DD..40A28F engine curve).
namespace sgn::retail::portable_x87
{
void vehicle_store_4349a2(const std::uint64_t *value, float *out) noexcept
{
    *out = round_f32(std::bit_cast<double>(*value));
}
void config_engine_40a1d0(const float *max_rpm, const float *limit, const float *max_torque, const float *curve,
                          float *out, float *scale) noexcept
{
    const double inverse128 = std::bit_cast<float>(0x3c000000u), rpm_radians = std::bit_cast<float>(0x3dd67750u),
                 horsepower = std::bit_cast<float>(0x3aafb322u);
    double running = 0.0; // ST(1): maximum of the curve so far, compared but never stored
    for (unsigned i = 0; i < 128; ++i)
    {
        const double rpm = double(i) * double(*max_rpm) * inverse128; // FILD QWORD counter
        const double power = rpm * rpm_radians * double(curve[i]) * horsepower;
        const float stored = round_f32(power); // FST [RSP+8], FSTP output
        out[i] = stored;
        if (rpm > double(*limit)) // TEST AH,41h; JZ next: ordered >
            continue;
        if (double(stored) > double(*scale)) // the comparison reloads the binary32 power
            std::memcpy(scale, &stored, sizeof stored);
        if (!(running >= double(curve[i]))) // C0: < and unordered
            running = curve[i];
    }
    *scale = round_f32(double(*max_torque) * double(*scale));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_source_vehicle_store_4349a2(const std::uint64_t *value, float *out)
{
    px::vehicle_store_4349a2(value, out);
}
extern "C" void sgn_source_config_engine_40a1d0(const float *max_rpm, const float *limit, const float *max_torque,
                                                const float *curve, float *out, float *scale)
{
    px::config_engine_40a1d0(max_rpm, limit, max_torque, curve, out, scale);
}
#endif
