// NEW (not in the 2001 game): see include/sgn/lan_race_bridge.hpp.
#include "sgn/lan_race_bridge.hpp"
#include "sgn/lan_session.hpp"
#include "sgn/lan_activity.hpp"
#include "sgn/race_session.hpp"
#include "sgn/race_session_pause.hpp"
#include "sgn/race_session_scene.hpp"
#include "sgn/retail_scene_transition.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <type_traits>

namespace sgn::retail
{
namespace
{
// TickInput layout: 0 VehicleInput (10), 10 control kind (4), 14 steering
// sensitivity (4), 18 profile (13), 31 spare.
lan::TickInput pack(const RaceSessionState &s, unsigned vehicle)
{
    lan::TickInput t;
    const auto &input = s.vehicles.physics[vehicle].input;
    static_assert(sizeof input == 10);
    std::memcpy(t.bytes.data(), &input, 10);
    std::memcpy(t.bytes.data() + 10, &s.vehicles.race[vehicle].control_kind, 4);
    std::memcpy(t.bytes.data() + 14, &s.vehicles.parameters[vehicle].steering_sensitivity, 4);
    std::memcpy(t.bytes.data() + 18, s.source_input.vehicle_profiles[vehicle].data(), 13);
    return t;
}
struct Row
{
    VehicleInput previous{};
    bool started{};
};
std::array<Row, lan::max_players> rows;
void apply(RaceSessionState &s, unsigned vehicle, const lan::TickInput &t, Row &row)
{
    auto &physics = s.vehicles.physics[vehicle];
    VehicleInput input;
    std::memcpy(&input, t.bytes.data(), 10);
    // The previous controls are the ones this lockstep applied one step
    // before, not what the per-frame dispatch left (frames and steps differ).
    const auto &p = row.previous;
    auto &previous = s.vehicles.restart[vehicle].previous_input;
    previous.throttle = p.throttle;
    previous.brake = p.brake;
    previous.left = p.left;
    previous.right = p.right;
    previous.rear_lock = p.rear_lock;
    previous.steering_boost = p.steering_boost;
    previous.turbo = p.turbo;
    previous.auxiliary = p.auxiliary;
    physics.previous_shift = p.shift;
    physics.previous_stunt = p.stunt;
    physics.input = input;
    row.previous = input;
    if (t == lan::TickInput{})
        return; // the first steps carry no device state: keep the race defaults
    std::memcpy(&s.vehicles.race[vehicle].control_kind, t.bytes.data() + 10, 4);
    std::memcpy(&s.vehicles.parameters[vehicle].steering_sensitivity, t.bytes.data() + 14, 4);
    std::memcpy(s.source_input.vehicle_profiles[vehicle].data(), t.bytes.data() + 18, 13);
}
std::uint64_t race_hash(const RaceSessionState &s, std::uint32_t random)
{
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const void *p, std::size_t n) {
        const auto *b = static_cast<const unsigned char *>(p);
        for (std::size_t i = 0; i < n; ++i)
        {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    for (const auto &v : s.vehicles.physics)
    {
        mix(&v.position, sizeof v.position);
        mix(&v.orientation, sizeof v.orientation);
        mix(&v.velocity, sizeof v.velocity);
        mix(&v.rpm, sizeof v.rpm);
    }
    mix(&random, sizeof random);
    return h;
}
// Diagnostic only (SGN_LAN_TRACE=file): one line per step with a hash of each
// per-vehicle state array, to find the first state two PCs disagree on.
void trace_step(const RaceSessionState &s, std::uint32_t tick, std::uint32_t random)
{
    static std::FILE *out = [] {
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996) // getenv/fopen: a diagnostic path read once, on the owner thread
#endif
        const char *path = std::getenv("SGN_LAN_TRACE");
        return path ? std::fopen(path, "w") : nullptr;
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    }();
    if (!out)
        return;
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    std::fprintf(out, "%u ms=%.1f r=%08x sim=%u", tick,
                 std::chrono::duration<double, std::milli>(clock::now() - start).count(), random, s.simulation_tick);
    const auto hash = [&](const char *name, const auto &value) {
        if constexpr (std::is_trivially_copyable_v<std::decay_t<decltype(value)>>)
        {
            std::uint64_t h = 1469598103934665603ull;
            const auto *b = reinterpret_cast<const unsigned char *>(&value);
            for (std::size_t i = 0; i < sizeof value; ++i)
            {
                h ^= b[i];
                h *= 1099511628211ull;
            }
            std::fprintf(out, " %s=%08x", name, unsigned(h));
        }
    };
    hash("physics", s.vehicles.physics);
    hash("race", s.vehicles.race);
    hash("contact", s.vehicles.contact);
    hash("drivers", s.vehicles.drivers);
    hash("ai", s.vehicles.ai);
    hash("ai_stunts", s.vehicles.ai_stunts);
    hash("history", s.vehicles.history);
    hash("load", s.vehicles.load);
    hash("air", s.vehicles.air);
    hash("trails", s.vehicles.trails);
    hash("trail_inputs", s.vehicles.trail_inputs);
    hash("anchors", s.vehicles.anchors);
    hash("strips", s.vehicles.strips);
    hash("audio", s.vehicles.audio);
    hash("camera_settings", s.vehicles.camera_settings);
    hash("rail", s.vehicles.rail);
    hash("restart", s.vehicles.restart);
    hash("segments", s.vehicles.segments);
    hash("tick", s.vehicles.tick);
    hash("model_effects", s.vehicles.model_effects);
    hash("particles", s.vehicles.particles);
    hash("skid_rings", s.vehicles.skid_rings);
    hash("route_assist", s.vehicles.route_assist);
    hash("shadows", s.vehicles.shadows);
    hash("progression", s.vehicles.progression);
    hash("startup", s.vehicles.startup);
    hash("presentation", s.vehicles.presentation);
    hash("wheels", s.vehicles.wheels);
    // The skid marks' ground geometry alone (x, y, z of every segment; the W
    // lanes are the original's opaque payload) and their pool position.
    {
        std::uint64_t h = 1469598103934665603ull;
        const auto mix = [&](const void *p, std::size_t n) {
            const auto *b = static_cast<const unsigned char *>(p);
            for (std::size_t i = 0; i < n; ++i)
            {
                h ^= b[i];
                h *= 1099511628211ull;
            }
        };
        for (const auto &car : s.vehicles.skid_rings)
            for (const auto &ring : car.items)
                for (const auto &segment : ring.segments)
                    for (const auto *v : {&segment.start, &segment.end, &segment.step})
                    {
                        mix(&v->x, 4);
                        mix(&v->y, 4);
                        mix(&v->z, 4);
                    }
        std::fprintf(out, " skid_xyz=%08x", unsigned(h));
        h = 1469598103934665603ull;
        for (const auto &car : s.vehicles.skid_rings)
            for (const auto &ring : car.items)
                for (const auto &segment : ring.segments)
                    mix(&segment.first_vertex, 4);
        std::fprintf(out, " skid_vertex=%08x", unsigned(h));
    }
    std::fprintf(out, "\n");
    std::fflush(out);
}
} // namespace
void lan_poll_menu_frame()
{
    if (lan::close_requested)
    {
        lan::close_requested = false;
        lan::session().stop();
    }
    lan::session().poll();
}
void lan_capture_local_controls(RaceSessionState &s)
{
    auto &lan = lan::session();
    if (!lan.race_active())
        return;
    auto controls = pack(s, lan.vehicle(lan.local_row()));
    if (session_pause_gate_view(s).frame_pause == 1u)
        std::fill_n(controls.bytes.begin(), sizeof(VehicleInput), std::uint8_t{0}); // menu keys do not drive
    lan.set_latest_local(controls);
}
bool lan_step_must_wait(RaceSessionState &s)
{
    auto &lan = lan::session();
    if (!lan.race_active())
        return false;
    lan.poll();
    if (lan.role() == lan::Role::client && lan.host_left())
    {
        // The host closed the game: leave the race as the pause menu's EXIT
        // does (445350 marker, 441E20 request, which ignores a repeat while
        // pending); the race ends without points.
        s.options.transient = 1;
        auto transition = scene_transition_world(s);
        auto result = scene_race_result_world(s);
        request_scene_transition(transition, result);
    }
    if (session_pause_gate_view(s).other_gate == 1u)
        return false; // the step only runs the pause gate
    return !lan.ready();
}
bool lan_step_catches_up(RaceSessionState &s)
{
    auto &lan = lan::session();
    if (!lan.race_active() || !lan.behind() || session_pause_gate_view(s).other_gate == 1u)
        return false;
    lan.poll();
    return lan.ready();
}
bool lan_runs_while_paused(RaceSessionState &s)
{
    const auto gate = session_pause_gate_view(s);
    return lan::session().race_active() && gate.frame_pause == 1u && gate.other_gate != 1u;
}
namespace
{
std::optional<unsigned> local_controller(const RaceSessionState &s)
{
    auto &lan = lan::session();
    if (!lan.race_active())
        return std::nullopt;
    const auto vehicle = lan.vehicle(lan.local_row());
    for (unsigned i = 0; i < s.controls.controllers.size(); ++i)
        if (s.controls.controllers[i].active == 1 && s.controls.controllers[i].vehicle == vehicle)
            return i;
    return std::nullopt;
}
} // namespace
void lan_keep_local_view(RaceSessionState &s)
{
    if (s.split_setting != 0)
        return; // not the single LAN view
    if (const auto i = local_controller(s))
        s.controls.current = *i;
}
void lan_apply_step(RaceSessionState &s, VehicleRandom &random)
{
    auto &lan = lan::session();
    if (!lan.race_active())
        return;
    const auto tick = lan.next_tick();
    if (tick == 0)
    {
        // The step counter also runs in menus and loading, in real time, and
        // stunt timing reads its absolute value: both PCs start from the same.
        random.state = lan.seed();
        s.simulation_tick = lan::Session::start_tick;
        rows = {};
    }
    const auto inputs = lan.consume();
    for (unsigned row = 0; row < lan.rows(); ++row)
        apply(s, lan.vehicle(row), inputs[row], rows[row]);
    trace_step(s, tick, random.state);
    if (tick != 0 && tick % 60u == 0)
        lan.report_hash(tick, race_hash(s, random.state));
}
// Every per-car state the drawing writes (4181B3 413E10 model detail, 4181BE
// 414350 model pose, shadows, effects), except the trails and skid marks the
// drawing accumulates from frame to frame.
#define SGN_LAN_GUARDED(X)                                                                                             \
    X(physics) X(presentation) X(particles) X(rail) X(model_effects) X(anchors) X(segments) X(wheels) X(shadows)
struct LanDrawGuard::Saved
{
#define SGN_LAN_FIELD(name) decltype(VehicleStorage::name) name;
    SGN_LAN_GUARDED(SGN_LAN_FIELD)
#undef SGN_LAN_FIELD
    std::uint32_t random{}, split{}, current{};
};
LanDrawGuard::LanDrawGuard(RaceSessionState &s, VehicleRandom &random) : state_(s), random_(random)
{
    if (!lan::session().race_active())
        return;
    saved_ = new Saved;
#define SGN_LAN_SAVE(name) saved_->name = s.vehicles.name;
    SGN_LAN_GUARDED(SGN_LAN_SAVE)
#undef SGN_LAN_SAVE
    saved_->random = random.state;
    saved_->split = s.split_setting;
    saved_->current = s.controls.current;
    if (const auto i = local_controller(s))
    {
        s.split_setting = 0; // one full-screen view (442640 split 0 keeps the current controller)
        s.controls.current = *i;
    }
}
LanDrawGuard::~LanDrawGuard()
{
    if (!saved_)
        return;
#define SGN_LAN_RESTORE(name) state_.vehicles.name = saved_->name;
    SGN_LAN_GUARDED(SGN_LAN_RESTORE)
#undef SGN_LAN_RESTORE
    random_.state = saved_->random;
    state_.split_setting = saved_->split;
    state_.controls.current = saved_->current;
    delete saved_;
}
#undef SGN_LAN_GUARDED
} // namespace sgn::retail
