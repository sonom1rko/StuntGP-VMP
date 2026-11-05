#include "sgn/host_frame_phase.hpp"
#include "sgn/host_graphics_settings.hpp"
#include "sgn/host_wide_layout.hpp"
#include "sgn/polygon_device_context.hpp"
#include "sgn/polygon_submission.hpp"
#include "sgn/render/vulkan_backend.hpp"
#include "sgn/renderer.hpp"
#include "sgn/retail_viewport.hpp"
#include <bit>
#include <cstdlib>
#include <iostream>
#include <string>

// NEW (porting macOS/Linux, Fase 4.5): Renderer on the Vulkan backend, with the rules renderer.cpp
// gives the polygon surface roles. Frames come from a real PolygonDeviceContext capture, so they
// pass the same submission validation as the game's: staging does not show anything, flip
// exchanges front and back, present shows the front unchanged and false with none, a transient
// frame leaves the roles alone, resizing drops them, restoration publishes both or none, a bad
// submission changes nothing. Textures: the upload's facts, recovery and consistency, generated
// identities, token lookup in the segment's own bank, owners that outlive their last use, a texture
// of another renderer. The offscreen backend stands for the window: what it shows is read back.
namespace
{
using namespace sgn;
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
using Rgba = std::array<int, 4>;
std::uint32_t f(float v)
{
    return std::bit_cast<std::uint32_t>(v);
}
retail::PolygonSubmissionVertex vertex(float x, float y, std::uint32_t diffuse, float u = 0, float v = 0)
{
    retail::PolygonSubmissionVertex out;
    out.words = {f(x), f(y), f(0.5f), f(1.0f), diffuse, 0, f(u), f(v), f(u), f(v)};
    return out;
}
PolygonDeviceState base()
{
    PolygonDeviceState s;
    for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
             {4, 1}, {8, 3}, {9, 2}, {28, 0}, {41, 0}, {22, 1}, {7, 0}, {14, 0}, {23, 4}, {27, 0},
             {19, 2}, {20, 1}, {15, 0}, {24, 0}, {25, 8}, {29, 0}})
        s.render[i] = v;
    for (unsigned stage = 0; stage < 2; ++stage)
        for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
                 {1, 1}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {11, 0}, {13, 3}, {14, 3}, {16, 1}, {17, 1}, {18, 1}})
            s.stage[stage][i] = v;
    s.texture[0] = s.texture[1] = 0;
    return s;
}
constexpr std::uint32_t size = 32;
constexpr std::uint32_t red = 0xFFFF0000u, green = 0xFF00FF00u, blue = 0xFF0000FFu, white = 0xFFFFFFFFu;
const PolygonDeviceCaptureLimits limits{{1000, 1u << 20}, 1000};

// A device context and the banks of its frames, as a session has them.
struct Source
{
    PolygonDeviceContext context{base()};
    std::shared_ptr<const PolygonGpuTextures> bank = std::make_shared<PolygonGpuTextures>(PolygonGpuTextures{1, {}});
    std::uint64_t tick{};
    retail::ViewportState viewport(std::uint32_t logical = size)
    {
        retail::ViewportState v{};
        v.full_width = std::int32_t(logical);
        v.full_height = std::int32_t(logical);
        return v;
    }
    // A race frame: `views` 3D views, each a quad on the left, then a 2D quad on the right. The phase
    // markers appear as in the game, while a post effect is on.
    ImmutablePolygonSubmission race(std::uint32_t world, std::uint32_t overlay, unsigned views = 1, bool light = false,
                                    bool overlay_light = false)
    {
        using host_presentation::Region;
        const auto initial = context.snapshot();
        ++tick;
        context.begin_capture(tick, bank->epoch, limits);
        require(context.begin_scene() == 0, "begin scene");
        host_frame_phase::begin_capture(&context, [](void *owner, std::shared_ptr<const PolygonGpuCommand> command) {
            static_cast<PolygonDeviceContext *>(owner)->insert_gpu_command(std::move(command));
        });
        const auto half = [&](float x0, float x1, std::uint32_t colour) {
            const std::array vertices{vertex(x0 - 0.5f, -0.5f, colour, 0, 0), vertex(x1 - 0.5f, -0.5f, colour, 1, 0),
                                      vertex(x0 - 0.5f, 31.5f, colour, 0, 1), vertex(x1 - 0.5f, 31.5f, colour, 1, 1)};
            require(context.draw(5, 0x2c4, vertices, 0x1c, viewport()) == 0, "draw");
        };
        const auto additive = [&](float x0, float x1) {
            require(context.set_render_state(27, 1) == 0 && context.set_render_state(19, 2) == 0 &&
                        context.set_render_state(20, 2) == 0,
                    "additive state");
            half(x0, x1, 0xFF404040u);
            require(context.set_render_state(27, 0) == 0 && context.set_render_state(20, 1) == 0, "state back");
        };
        for (unsigned view = 0; view < views; ++view)
        {
            host_frame_phase::region_changed(Region::overlay2d, Region::world3d);
            half(0, 16, world);
            if (light)
                additive(4, 12);
            host_frame_phase::region_changed(Region::world3d, Region::overlay2d);
        }
        half(16, 32, overlay);
        if (overlay_light)
            additive(20, 28);
        host_frame_phase::end_capture();
        require(context.end_scene() == 0, "end scene");
        auto frame = context.seal_capture();
        auto out = std::make_shared<CapturedPolygonSubmission>();
        out->device = context.identity();
        out->source_tick = tick;
        out->initial = initial;
        out->final = frame->final;
        out->commands = frame->polygon_commands->commands.size();
        out->payload_bytes = frame->polygon_commands->payload_bytes;
        out->events = frame->events.size();
        out->segments.push_back({frame, bank});
        return out;
    }
    // One segment: a full-canvas quad of a colour, textured with `token` when nonzero.
    ImmutablePolygonSubmission quad(std::uint32_t colour, std::uint32_t token = 0, std::uint32_t logical = size)
    {
        const auto initial = context.snapshot();
        ++tick;
        context.begin_capture(tick, bank->epoch, limits);
        require(context.begin_scene() == 0, "begin scene");
        if (token)
        {
            require(context.set_texture(0, token) == 0, "texture");
            require(context.set_texture_stage_state(0, 1, 2) == 0, "stage colour op: select arg1");
            require(context.set_texture_stage_state(0, 2, 2) == 0, "stage colour arg1: texture");
        }
        const float e = float(logical) - 0.5f;
        const std::array vertices{vertex(-0.5f, -0.5f, colour, 0, 0), vertex(e, -0.5f, colour, 1, 0),
                                  vertex(-0.5f, e, colour, 0, 1), vertex(e, e, colour, 1, 1)};
        require(context.draw(5, 0x2c4, vertices, 0x1c, viewport(logical)) == 0, "draw");
        if (token)
        {
            require(context.set_texture(0, 0) == 0, "texture off");
            require(context.set_texture_stage_state(0, 1, 1) == 0, "stage off");
        }
        require(context.end_scene() == 0, "end scene");
        auto frame = context.seal_capture();
        auto out = std::make_shared<CapturedPolygonSubmission>();
        out->device = context.identity();
        out->source_tick = tick;
        out->initial = initial;
        out->final = frame->final;
        out->commands = frame->polygon_commands->commands.size();
        out->payload_bytes = frame->polygon_commands->payload_bytes;
        out->events = frame->events.size();
        out->segments.push_back({frame, bank});
        return out;
    }
};
// The offscreen backend with a count of what the renderer creates and destroys.
class Counting final : public render::IOffscreenRenderBackend
{
    std::unique_ptr<render::IOffscreenRenderBackend> real_;
    bool frame_{};

  public:
    explicit Counting(std::unique_ptr<render::IOffscreenRenderBackend> real) : real_(std::move(real)) {}
    int surfaces_created{}, textures_destroyed{};
    std::string passes; // since it was cleared: d a canvas draw, F finish_world with x FXAA, its lights
    bool destroyed_in_a_frame{};
    render::RenderBackendInfo info() const override
    {
        return real_->info();
    }
    bool begin_frame(render::RenderExtent e, render::RenderColor c) override
    {
        return real_->begin_frame(e, c);
    }
    void end_frame() override
    {
        real_->end_frame();
    }
    render::RenderTexture upload_texture(std::uint32_t w, std::uint32_t h, std::span<const std::uint16_t> p,
                                         const PolygonTextureProfile &profile) override
    {
        return real_->upload_texture(w, h, p, profile);
    }
    render::RenderTextureFacts texture_facts(render::RenderTexture t) const override
    {
        return real_->texture_facts(t);
    }
    void destroy_texture(render::RenderTexture t) override
    {
        ++textures_destroyed;
        destroyed_in_a_frame = destroyed_in_a_frame || frame_;
        real_->destroy_texture(t);
    }
    void draw(const PolygonFramePlan &p, const std::function<render::RenderTexture(std::uint32_t)> &t,
              const PolygonRasterQuality &q) override
    {
        real_->draw(p, t, q);
    }
    void draw_on_canvas(const PolygonFramePlan &p, const PolygonCanvas &c,
                        const std::function<render::RenderTexture(std::uint32_t)> &t,
                        const PolygonRasterQuality &q) override
    {
        passes += 'd';
        real_->draw_on_canvas(p, c, t, q);
    }
    void expect_world_end(bool lights) override
    {
        real_->expect_world_end(lights);
    }
    void finish_world(bool fxaa, std::span<const render::RenderLights> lights, const PolygonCanvas &c,
                      const PolygonRasterQuality &q) override
    {
        passes += 'F';
        passes += fxaa ? 'x' : '-';
        passes += std::to_string(lights.size());
        real_->finish_world(fxaa, lights, c, q);
    }
    render::RenderExtent display_extent() const override
    {
        return real_->display_extent();
    }
    render::RenderSurface create_surface(render::RenderExtent e) override
    {
        ++surfaces_created;
        return real_->create_surface(e);
    }
    void destroy_surface(render::RenderSurface s) override
    {
        real_->destroy_surface(s);
    }
    bool begin_gamma_frame(render::RenderSurface s, render::RenderExtent e) override
    {
        frame_ = real_->begin_gamma_frame(s, e);
        return frame_;
    }
    void end_gamma_frame(const SdrGammaRamp &r) override
    {
        frame_ = false;
        real_->end_gamma_frame(r);
    }
    std::uint32_t apply_quality(const render::RenderQuality &q) override
    {
        return real_->apply_quality(q);
    }
    bool present_surface(render::RenderSurface s) override
    {
        return real_->present_surface(s);
    }
    std::vector<std::uint8_t> read_back() const override
    {
        return real_->read_back();
    }
    render::RenderExtent read_back_extent() const override
    {
        return real_->read_back_extent();
    }
    std::vector<std::uint8_t> read_texture(render::RenderTexture t, std::uint32_t level) override
    {
        return real_->read_texture(t, level);
    }
    std::size_t prepare_sampler(const PolygonSamplerDesc &d) override
    {
        return real_->prepare_sampler(d);
    }
};
struct Shown
{
    render::IOffscreenRenderBackend &backend;
    Rgba at(std::uint32_t x, std::uint32_t y) const
    {
        const auto pixels = backend.read_back();
        const auto width = backend.read_back_extent().width;
        const auto *p = pixels.data() + (std::size_t(y) * width + x) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
};
std::string text(Rgba c)
{
    return std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]);
}
void expect(const Shown &shown, Rgba wanted, const std::string &what, std::uint32_t x = 16, std::uint32_t y = 16)
{
    const auto got = shown.at(x, y);
    require(got == wanted, what + ": got " + text(got) + ", wanted " + text(wanted));
}
template <class Call> bool throws(Call call)
{
    try
    {
        call();
    }
    catch (const std::exception &)
    {
        return true;
    }
    return false;
}
} // namespace

int main()
{
    try
    {
        setenv("VK_LAYER_VALIDATE_SYNC", "1", 1);
        render::VulkanOptions vulkan;
        vulkan.validation = true;
        const auto identity = identity_sdr_gamma();
        auto make = [&](Counting *&raw, RenderOptions options = {}) {
            auto backend = std::make_unique<Counting>(render::make_vulkan_offscreen_backend(vulkan));
            raw = backend.get();
            // The display of the offscreen backend is the size of its last frame.
            if (backend->begin_frame({size, size}, {0, 0, 0, 1}))
                backend->end_frame();
            return std::make_unique<Renderer>(std::move(backend), HWND{}, options);
        };
        Counting *raw{};
        auto renderer = make(raw);
        require(render::vulkan_validation_active(), "validation layer active");
        Shown screen{*raw};
        Source source;

        // Device facts the host's admission reads.
        {
            const auto info = renderer->device_info();
            require(!info.adapter.description.empty() && info.feature_level >= 0xb000 && info.color_target_present &&
                        info.depth_target_present,
                    "device facts");
            require((info.a1rgb5_support & 0x220u) == 0x220u && (info.rgba8_support & 0x4000u) &&
                        (info.depth32_support & 0x10000u),
                    "format support words");
            require(renderer->host_state().targets_ready && renderer->stats().width == size, "host state");
            // R20: the source's views are widened for the target this renderer reports.
            require(host_wide::current().output_width == size && host_wide::current().output_height == size,
                    "the layout follows the renderer's target");
        }
        // Roles.
        {
            require(!renderer->polygon_surface_roles().active, "no roles at the start");
            require(throws([&] { (void)renderer->present_polygon_front(); }), "refresh before surface mode");
            require(renderer->flip_polygon_surfaces() == PolygonSurfaceFlip::empty_front, "first flip: empty front");
            require(!renderer->present_polygon_front(), "nothing to present");

            const auto first = source.quad(red), second = source.quad(green), third = source.quad(blue);
            const auto id1 = renderer->stage_polygon_back(*first, identity);
            auto roles = renderer->polygon_surface_roles();
            require(roles.active && roles.back_image == id1 && id1 != 0 && roles.front_image == 0, "staged back");
            require(!renderer->present_polygon_front(), "staging shows nothing");
            require(renderer->flip_polygon_surfaces() == PolygonSurfaceFlip::completed_front, "flip");
            roles = renderer->polygon_surface_roles();
            require(roles.front_image == id1 && roles.back_image == 0, "flip exchanges the owners");
            require(renderer->present_polygon_front(), "present the front");
            expect(screen, {255, 0, 0, 255}, "front shown");

            const auto id2 = renderer->stage_polygon_back(*second, identity);
            require(id2 > id1, "identities grow");
            require(renderer->present_polygon_front(), "front again");
            expect(screen, {255, 0, 0, 255}, "the staged back does not reach the screen");
            renderer->flip_polygon_surfaces();
            renderer->present_polygon_front();
            expect(screen, {0, 255, 0, 255}, "the new front");
            renderer->flip_polygon_surfaces();
            renderer->present_polygon_front();
            expect(screen, {255, 0, 0, 255}, "the old front came back as it was");

            // A transient frame goes straight to the screen, roles untouched.
            roles = renderer->polygon_surface_roles();
            renderer->present_polygon_submission_transient(*third, identity, false);
            expect(screen, {0, 0, 255, 255}, "transient frame");
            const auto after = renderer->polygon_surface_roles();
            require(after.front_image == roles.front_image && after.back_image == roles.back_image, "transient keeps roles");
            renderer->present_polygon_front();
            expect(screen, {255, 0, 0, 255}, "front after a transient frame");

            // The ramp of a stage is baked in; restage replaces the front in place.
            auto dark = identity;
            for (auto &entry : dark)
                entry /= 2;
            const auto staged = renderer->restage_polygon_front(*third, dark, false);
            require(renderer->polygon_surface_roles().front_image == staged, "restaged front");
            renderer->present_polygon_front();
            expect(screen, {0, 0, 127, 255}, "gamma of the restaged image"); // 32767 of 65535 is 127.498
            require(renderer->stats().presents >= 5 && renderer->stats().draws == 1, "stats");

            // The flip's rhythm reuses its images: front, back and the one being drawn.
            for (int i = 0; i < 30; ++i)
            {
                (void)renderer->stage_polygon_back(*(i % 2 ? first : second), identity);
                (void)renderer->stage_polygon_back(*third, identity); // a back replaced before its flip
                renderer->flip_polygon_surfaces();
                renderer->present_polygon_front();
            }
            require(raw->surfaces_created <= 3, "images are reused: " + std::to_string(raw->surfaces_created));
        }
        // A rejected submission changes nothing.
        {
            const auto good = source.quad(green);
            const auto before = renderer->polygon_surface_roles();
            auto wrong = std::make_shared<CapturedPolygonSubmission>(*good);
            wrong->commands += 1;
            require(throws([&] { (void)renderer->stage_polygon_back(*wrong, identity); }), "bad counts refused");
            const auto after = renderer->polygon_surface_roles();
            require(after.front_image == before.front_image && after.back_image == before.back_image, "roles unchanged");
            const auto id = renderer->stage_polygon_back(*good, identity);
            require(id != 0, "the renderer still works");
            const auto unknown = source.quad(white, 99);
            require(throws([&] { (void)renderer->stage_polygon_back(*unknown, identity); }), "unknown token refused");
            require(renderer->polygon_surface_roles().back_image == id, "back unchanged after the refusal");
        }
        // Fitted frames: a retained logical canvas in a larger target.
        {
            const auto small = source.quad(red, 0, 16);
            require(throws([&] { (void)renderer->stage_polygon_back(*small, identity); }), "exact admission refuses it");
            host_wide::set_original_4x3(true);
            const auto id = renderer->stage_polygon_back_fitted(*small, identity);
            renderer->flip_polygon_surfaces();
            renderer->present_polygon_front();
            expect(screen, {255, 0, 0, 255}, "fitted canvas fills a square target", 30, 30);
            require(id != 0, "fitted identity");
            renderer->present_polygon_submission_transient(*small, identity, true);
            expect(screen, {255, 0, 0, 255}, "fitted transient frame", 30, 30);
        }
        // Resizing drops the roles; restoration rebuilds both.
        {
            const auto front = source.quad(red), back = source.quad(green);
            renderer->resize(size, size);
            require(renderer->polygon_surface_roles().front_image != 0, "the same size keeps the roles");
            require(throws([&] { (void)renderer->restore_polygon_surfaces(front.get(), identity, nullptr, identity); }),
                    "restoration needs empty roles");
            renderer->resize(size / 2, size / 2);
            auto roles = renderer->polygon_surface_roles();
            require(roles.front_image == 0 && roles.back_image == 0 && roles.width == size / 2, "a new size drops them");
            require(host_wide::current().output_width == size / 2, "the layout follows a new size");
            roles = renderer->restore_polygon_surfaces(front.get(), identity, back.get(), identity);
            require(roles.front_image != 0 && roles.back_image != 0, "both restored");
            renderer->present_polygon_front();
            expect(screen, {255, 0, 0, 255}, "restored front on the smaller target", 8, 8);
            require(raw->read_back_extent() == render::RenderExtent{size / 2, size / 2}, "restored at the new size");
            renderer->flip_polygon_surfaces();
            renderer->present_polygon_front();
            expect(screen, {0, 255, 0, 255}, "restored back", 8, 8);
            renderer->resize(size, size);
            // Restoration publishes both or none.
            auto wrong = std::make_shared<CapturedPolygonSubmission>(*back);
            wrong->commands += 1;
            require(throws([&] { (void)renderer->restore_polygon_surfaces(front.get(), identity, wrong.get(), identity); }),
                    "a bad back recipe");
            roles = renderer->polygon_surface_roles();
            require(roles.front_image == 0 && roles.back_image == 0, "neither published");
            roles = renderer->restore_polygon_surfaces(nullptr, identity, back.get(), identity);
            require(roles.front_image == 0 && roles.back_image != 0, "a back alone");
        }
        // Textures.
        {
            const std::uint32_t w = 4, h = 4;
            const std::vector<std::uint16_t> magenta(w * h, 0xFC1F);
            auto texture = renderer->upload_polygon_texture(7, w, h, magenta);
            require(texture.token == 7 && texture.resource != nullptr && texture.scale == 1, "uploaded");
            require(texture.recovery && texture.recovery->words == magenta && texture.recovery->width == w, "recovery");
            require(polygon_texture_consistent(texture), "consistent");
            auto recovery_of = [](std::uint32_t rw, std::uint32_t rh) {
                auto pixels = std::make_shared<PolygonTexturePixels>();
                pixels->width = rw;
                pixels->height = rh;
                return pixels;
            };
            auto bad = texture;
            bad.format = polygon_profile_format(PolygonTextureProfile{true});
            bad.profile.high_precision = true;
            require(!polygon_texture_consistent(bad), "a wide format on a 16-bit resource");
            bad = texture;
            bad.profile.high_precision = true;
            require(!polygon_texture_consistent(bad), "a format against its profile");
            bad = texture;
            bad.scale = 2;
            bad.recovery = recovery_of(w / 2, h / 2);
            require(!polygon_texture_consistent(bad), "a scale above the profile's limit, extent right");
            bad.profile.upscale = 2;
            require(polygon_texture_consistent(bad), "the same with the limit that allows it");
            bad.scale = 3;
            bad.profile.upscale = 4;
            require(!polygon_texture_consistent(bad), "a scale that does not exist");
            bad = texture;
            bad.recovery = recovery_of(w * 2, h);
            require(!polygon_texture_consistent(bad), "another width");
            bad = texture;
            bad.recovery = recovery_of(w, h * 2);
            require(!polygon_texture_consistent(bad), "another height");
            bad = texture;
            bad.recovery = {};
            require(!polygon_texture_consistent(bad), "no recovery");
            bad = {}; // no owner of this texture stays behind here
            renderer->require_polygon_texture_owner(texture);
            require(throws([&] { renderer->require_polygon_texture_owner(PolygonGpuTexture{}); }), "no resource");

            source.bank = std::make_shared<PolygonGpuTextures>(PolygonGpuTextures{1, {texture}});
            texture = {}; // the bank is the last owner
            auto textured = source.quad(white, 7);
            renderer->present_polygon_submission_transient(*textured, identity, false);
            expect(screen, {255, 0, 255, 255}, "the texture of the token");

            const auto generated = renderer->generate_polygon_textures(11, 12, 8);
            require(generated.size() == 2 && generated[0].token == 11 && generated[1].token == 12, "two identities");
            require(generated[0].resource.Get() != generated[1].resource.Get(), "two resources");
            require(generated[0].recovery == generated[1].recovery && generated[0].recovery->width == 8 &&
                        generated[0].recovery->words.size() == 64,
                    "shared recovery");
            require(!generated[0].profile.high_precision && polygon_texture_consistent(generated[0]), "16-bit, consistent");
            require(renderer->generate_polygon_textures(13, 13, 8).size() == 1, "one identity");
            require(throws([&] { (void)renderer->generate_polygon_textures(0, 1, 8); }), "token zero");

            // A replacement is a new owner of a new resource; the old one goes when its owner does.
            const std::vector<std::uint16_t> cyan(w * h, 0x83FF);
            const auto profile = source.bank->entries[0].profile;
            auto replacement = renderer->upload_polygon_texture(7, w, h, cyan, profile);
            require(replacement.profile == profile, "the identity keeps its profile");
            auto next = std::make_shared<PolygonGpuTextures>(*source.bank);
            renderer->retire_polygon_texture(next->entries[0].resource);
            next->entries[0] = replacement;
            source.bank = next;
            replacement = {};
            const auto again = source.quad(white, 7);
            renderer->present_polygon_submission_transient(*again, identity, false);
            expect(screen, {0, 255, 255, 255}, "the replacement");
            const int destroyed = raw->textures_destroyed;
            renderer->finish();
            require(raw->textures_destroyed == destroyed, "a captured submission still owns the old texture");
            textured.reset();
            renderer->present_polygon_submission_transient(*again, identity, false);
            require(raw->textures_destroyed == destroyed + 1, "the last owner gone: destroyed at the next frame");
            require(!raw->destroyed_in_a_frame, "never inside a frame");
            expect(screen, {0, 255, 255, 255}, "the replacement survives");

            Counting *other_raw{};
            auto other = make(other_raw);
            const auto foreign = other->upload_polygon_texture(1, w, h, magenta);
            require(throws([&] { renderer->require_polygon_texture_owner(foreign); }), "another renderer's texture");
        }
        // R28: a race frame is split at its marker while FXAA is on, and only then.
        {
            auto graphics = host_graphics::current();
            const auto before = graphics;
            Counting *post_raw{};
            RenderOptions following;
            following.host_graphics = true;
            auto post = make(post_raw, following);
            const Shown post_screen{*post_raw};
            const auto shown_passes = [&](const ImmutablePolygonSubmission &frame) {
                post_raw->passes.clear();
                post->present_polygon_submission_transient(frame, identity, false);
                return post_raw->passes;
            };
            graphics.post_anti_aliasing = host_graphics::PostAntiAliasing::off;
            host_graphics::set(graphics);
            require(shown_passes(source.race(red, green)) == "d", "no post effect: one pass, no markers");
            graphics.post_anti_aliasing = host_graphics::PostAntiAliasing::fxaa;
            host_graphics::set(graphics);
            const auto split = source.race(red, green);
            require(shown_passes(split) == "dFx0d", "FXAA: split at the marker");
            require(post_screen.at(8, 16) == Rgba{255, 0, 0, 255} && post_screen.at(24, 16) == Rgba{0, 255, 0, 255},
                    "both halves are shown");
            require(shown_passes(source.race(red, green, 2)) == "d", "two views: one pass");
            require(shown_passes(source.quad(blue)) == "d", "no marker: one pass");
            graphics.post_anti_aliasing = host_graphics::PostAntiAliasing::off;
            host_graphics::set(graphics);
            require(shown_passes(split) == "d", "a frame with markers, the effect off: one pass");
            // Bloom: the additive draws of the 3D region, and without any such draw no split.
            graphics.bloom = true;
            host_graphics::set(graphics);
            const auto lit = source.race(red, green, 1, true);
            require(shown_passes(lit) == "dF-1d", "bloom: the light draws reach finish_world");
            require(post_screen.at(8, 16)[1] > 0x30 && post_screen.at(24, 16) == Rgba{0, 255, 0, 255},
                    "the light is on the 3D part, the 2D part is as drawn");
            require(shown_passes(source.race(red, green)) == "d", "no additive draw: one pass");
            require(shown_passes(source.race(red, green, 1, false, true)) == "d", "additive 2D draws do not glow");
            graphics.post_anti_aliasing = host_graphics::PostAntiAliasing::fxaa;
            host_graphics::set(graphics);
            require(shown_passes(lit) == "dFx1d", "FXAA and bloom");
            require(shown_passes(source.race(red, green, 2, true)) == "d", "two views: one pass, no glow");
            host_graphics::set(before);
        }
        // Textures may outlive the renderer: their owners find no backend and do nothing.
        {
            const std::vector<std::uint16_t> words(4, 0x8000);
            auto survivor = renderer->upload_polygon_texture(21, 2, 2, words);
            renderer.reset();
            survivor = {};
        }
        require(render::vulkan_validation_messages() == 0, "no validation warnings or errors");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
