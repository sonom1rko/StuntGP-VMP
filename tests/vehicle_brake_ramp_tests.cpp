#include "sgn/vehicle.hpp"
#include <iostream>
#include <string>

// NEW (porting): PORT-FIX-017. After the start countdown brake_ramp is far above the 128 entries of the
// digital brake curve; the first brake on the ground reads the last entry instead of past the table.
// Below 128 every value is the original's.
namespace
{
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
} // namespace

int main()
{
    using namespace sgn::retail;
    VehicleParameters p{};
    for (unsigned i = 0; i < p.digital_brake.size(); ++i)
        p.digital_brake[i] = float(i);
    p.brake_acceleration = 1.0f;
    p.brake_bias = 0.5f;
    const auto braked = [&](std::int32_t ramp) {
        VehicleState s{};
        s.contact_counter = 1;
        s.gear = 1;
        s.input.brake = 1;
        s.brake_ramp = ramp;
        for (auto &wheel : s.wheels)
            wheel.speed = 1000.0f; // rolling: the force is not cancelled by a stop
        try
        {
            digital_brake(p, s);
        }
        catch (const std::exception &e)
        {
            require(false, "ramp " + std::to_string(ramp) + ": " + e.what());
        }
        return s;
    };
    // The countdown left 1000: the last entry, then the ramp is back in range.
    auto s = braked(1000);
    require(s.brake_ramp == 127, "the ramp is clamped as before: " + std::to_string(s.brake_ramp));
    require(s.wheels[0].acceleration == -63.5f, "the last entry: " + std::to_string(s.wheels[0].acceleration));
    require(s.control_flags[3] == 1, "braking is reported");
    // Inside the table nothing changes.
    s = braked(60);
    require(s.brake_ramp == 66 && s.wheels[0].acceleration == -30.0f, "entry 60 as the original");
    s = braked(127);
    require(s.brake_ramp == 127 && s.wheels[0].acceleration == -63.5f, "entry 127 as the original");
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
