#include "sgn/host_frame_phase.hpp"
#include "sgn/host_graphics_settings.hpp"
#include "sgn/polygon_d3d12.hpp"
#include <array>
#include <optional>
#include <variant>

// NEW HOST (R28) frame phase markers; see the header. Host bookkeeping only:
// no source owner is read or written here.
namespace sgn::host_frame_phase
{
namespace
{
class PhaseCommand final : public PolygonGpuCommand
{
    Marker marker_;

  public:
    explicit PhaseCommand(Marker marker) noexcept : marker_(marker) {}
    Marker marker() const noexcept
    {
        return marker_;
    }
    void record(const PolygonGpuRecordContext &context) const override
    {
        if (auto *recorder = active_recorder())
            recorder->record_marker(marker_, context);
    }
};
struct Capture
{
    void *owner{};
    Inserter insert{};
    bool wanted{};
    bool settings_known{};
    std::uint64_t settings_revision{};
    bool settings_wanted{};
    MarkerRecorder *recorder{};
    // One immutable command per marker kind, shared by every frame.
    std::array<std::shared_ptr<const PhaseCommand>, 4> commands;
};
Capture &capture() noexcept
{
    static Capture state; // owner thread only
    return state;
}
bool post_effects_wanted(Capture &c) noexcept
{
    const auto revision = host_graphics::revision();
    if (!c.settings_known || revision != c.settings_revision)
    {
        const auto settings = host_graphics::current();
        c.settings_revision = revision;
        c.settings_known = true;
        c.settings_wanted = settings.bloom || settings.post_anti_aliasing == host_graphics::PostAntiAliasing::fxaa;
    }
    return c.settings_wanted;
}
void insert(Capture &c, Marker marker) noexcept
{
    try
    {
        auto &command = c.commands[static_cast<std::size_t>(marker)];
        if (!command)
            command = std::make_shared<const PhaseCommand>(marker);
        c.insert(c.owner, command);
    }
    catch (...)
    {
        // No marker: the renderer finds no complete split and keeps the single pass.
    }
}
bool additive(const PolygonDeviceState &state) noexcept
{
    // D3D7 ALPHABLENDENABLE (27), SRCBLEND (19), DESTBLEND (20): ONE/ONE or SRCALPHA/ONE.
    const auto &r = state.render;
    return r[27] == 1u && r[20] == 2u && (r[19] == 2u || r[19] == 5u);
}
void emit_state(CapturedPolygonFrame &out, PolygonDeviceState &emitted, const PolygonDeviceState &current)
{
    for (std::uint32_t state = 0; state < current.render.size(); ++state)
    {
        // ZWRITEENABLE (14) off: the re-drawn lights never change the frame's depth.
        const auto wanted = state == 14 ? std::optional<std::uint32_t>(0u) : current.render[state];
        if (wanted && emitted.render[state] != wanted)
        {
            out.commands.push_back(CapturedRenderState{state, *wanted});
            emitted.render[state] = wanted;
        }
    }
    for (std::uint32_t stage = 0; stage < 2; ++stage)
    {
        for (std::uint32_t state = 0; state < 32; ++state)
        {
            const auto &wanted = current.stage[stage][state];
            if (wanted && emitted.stage[stage][state] != wanted)
            {
                out.commands.push_back(CapturedTextureStageState{stage, state, *wanted});
                emitted.stage[stage][state] = wanted;
            }
        }
        const auto &token = current.texture[stage];
        if (token && emitted.texture[stage] != token)
        {
            out.commands.push_back(CapturedTexture{stage, *token});
            emitted.texture[stage] = token;
        }
    }
}
} // namespace

void begin_capture(void *owner, Inserter inserter) noexcept
{
    auto &c = capture();
    c.owner = owner;
    c.insert = inserter;
    c.wanted = owner && inserter && post_effects_wanted(c);
}
void end_capture() noexcept
{
    auto &c = capture();
    c.owner = nullptr;
    c.insert = nullptr;
    c.wanted = false;
}
void region_changed(host_presentation::Region from, host_presentation::Region to) noexcept
{
    auto &c = capture();
    if (!c.wanted || from == to)
        return;
    using host_presentation::Region;
    if (from == Region::world3d)
        insert(c, Marker::world_end);
    else if (from == Region::screen3d)
        insert(c, Marker::screen_end);
    if (to == Region::world3d)
        insert(c, Marker::world_begin);
    else if (to == Region::screen3d)
        insert(c, Marker::screen_begin);
}

std::optional<Marker> marker_of(const PolygonGpuInsertion &insertion) noexcept
{
    if (insertion.draw)
        return std::nullopt;
    if (const auto *phase = dynamic_cast<const PhaseCommand *>(insertion.command.get()))
        return phase->marker();
    return std::nullopt;
}
bool has_foreign_insertions(const CapturedPolygonFrame &frame) noexcept
{
    for (const auto &insertion : frame.gpu_insertions)
        if (!marker_of(insertion))
            return true;
    return false;
}

LightDraws scan_phases(const CapturedPolygonFrame &frame, const PolygonDeviceState &initial, bool bloom,
                       bool &light_region, unsigned &world_ends)
{
    LightDraws result;
    auto &out = result.frame;
    auto &sources = result.sources; // NEW HOST (R33)
    std::optional<PolygonDeviceState> current, emitted;
    if (bloom)
    {
        current = initial;
        emitted = initial;
    }
    bool dirty = true;
    std::size_t next = 0;
    const auto markers_before = [&](std::size_t index) {
        for (; next < frame.gpu_insertions.size() && frame.gpu_insertions[next].before_command <= index; ++next)
        {
            const auto marker = host_frame_phase::marker_of(frame.gpu_insertions[next]);
            if (!marker)
                continue;
            world_ends += *marker == Marker::world_end ? 1u : 0u;
            light_region = *marker == Marker::world_begin || *marker == Marker::screen_begin;
        }
    };
    if (!bloom)
    {
        markers_before(frame.commands.size());
        return result;
    }
    for (std::size_t index = 0; index < frame.commands.size(); ++index)
    {
        markers_before(index);
        const auto &command = frame.commands[index];
        if (const auto *render = std::get_if<CapturedRenderState>(&command))
        {
            if (render->state < current->render.size())
                current->render[render->state] = render->value;
            dirty = true;
        }
        else if (const auto *stage = std::get_if<CapturedTextureStageState>(&command))
        {
            if (stage->stage < 2 && stage->state < 32)
                current->stage[stage->stage][stage->state] = stage->value;
            dirty = true;
        }
        else if (const auto *bound = std::get_if<CapturedTexture>(&command))
        {
            if (bound->stage < 2)
                current->texture[bound->stage] = bound->token;
            dirty = true;
        }
        else if (light_region && additive(*current))
        {
            const auto &draw = std::get<CapturedPolygonDraw>(command);
            if (!out)
            {
                out = std::make_shared<CapturedPolygonFrame>();
                out->source_tick = frame.source_tick;
                out->resource_epoch = frame.resource_epoch;
            }
            if (dirty)
                emit_state(*out, *emitted, *current);
            dirty = false;
            out->commands.push_back(draw);
            sources.push_back(&draw);
            out->payload_bytes +=
                draw.vertices.size() * sizeof(draw.vertices[0]) + draw.indices.size() * sizeof(draw.indices[0]);
        }
    }
    markers_before(frame.commands.size());
    return result;
}
void set_active_recorder(MarkerRecorder *recorder) noexcept
{
    capture().recorder = recorder;
}
MarkerRecorder *active_recorder() noexcept
{
    return capture().recorder;
}
} // namespace sgn::host_frame_phase
