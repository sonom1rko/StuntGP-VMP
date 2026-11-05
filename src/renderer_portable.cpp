#include "sgn/renderer.hpp"
#include "sgn/format_require.hpp"
#include "sgn/host_graphics_settings.hpp"
#include "sgn/host_texture_processing.hpp"
#include "sgn/host_texture_upscale_d3d12.hpp"
#include "sgn/host_wide_layout.hpp"
#include "sgn/polygon_plan.hpp"
#include "sgn/polygon_submission.hpp"
#include "sgn/render/backend_select.hpp"
#include "sgn/host_frame_phase.hpp"
#include <algorithm>
#include <mutex>
#include <thread>
#include <unordered_map>

// NEW, porting macOS/Linux (Fase 4.5): the part of Renderer the source menu and the race use, on an
// IRenderBackend, in place of renderer.cpp. The rules of the polygon surface roles are renderer.cpp's:
// stage produces a new image with its gamma baked in, flip exchanges the owners, present copies the
// front to the screen and never rasterises; a transient frame goes straight to the screen and
// leaves the roles alone. Identities are submission counters, as the D3D12 fence values.
//
// Not here (renderer.cpp's other functions stay undeclared in the link): the inspection viewer
// (load, draw, draw_scene), R19 GPU insertions and R33 re-projection, bloom,
// exclusive fullscreen, and frame capture. Everything else that the host calls is below.
namespace sgn
{
using format_check::require;
namespace
{
// Textures in use may be dropped by any owner at any time: an owner only queues the backend
// texture here, and the renderer destroys the queue at its next safe point (outside a frame).
struct TextureRetirement
{
    std::mutex lock;
    std::vector<render::RenderTexture> queue;
};
struct BackendTexture
{
    render::RenderTexture id{};
    render::RenderTextureFacts facts{};
    std::shared_ptr<TextureRetirement> retirement;
    ~BackendTexture()
    {
        // After the renderer's end nobody reads the queue: the backend took its textures with it.
        const std::lock_guard guard(retirement->lock);
        retirement->queue.push_back(id);
    }
};
const BackendTexture &backend_texture(const PolygonGpuResource &resource)
{
    require(bool(resource), "polygon texture has no resource");
    return *static_cast<const BackendTexture *>(resource.Get());
}
} // namespace

bool polygon_texture_consistent(const PolygonGpuTexture &texture) noexcept
{
    if (!texture.resource || !texture.recovery || texture.format != polygon_profile_format(texture.profile))
        return false;
    const std::uint64_t scale = texture.scale;
    if (!(scale == 1 || ((scale == 2 || scale == 4) && scale <= texture.profile.upscale)))
        return false;
    const auto &facts = static_cast<const BackendTexture *>(texture.resource.Get())->facts;
    return facts.wide == (texture.format == polygon_gpu_format_wide) && facts.width == texture.recovery->width * scale &&
           std::uint64_t(facts.height) == texture.recovery->height * scale;
}

bool GraphicsError::device_lost() const noexcept
{
    return false; // a backend failure is an exception here; there is no device-removed recovery yet
}

struct Renderer::Impl
{
    struct Image
    {
        render::RenderSurface surface{};
        std::uint64_t fence{};
        render::RenderExtent extent{};
    };
    std::unique_ptr<render::IRenderBackend> backend;
    HWND window{};
    RenderOptions options;
    std::thread::id owner{std::this_thread::get_id()};
    RenderStats telemetry;
    std::shared_ptr<TextureRetirement> retirement{std::make_shared<TextureRetirement>()};
    std::optional<Image> front, back;
    std::vector<Image> pool; // retired images of the current size
    bool roles_active{}, precise{};
    std::uint64_t last_fence{};
    std::uint64_t graphics_revision{};
    bool graphics_applied{};
    host_graphics::Settings graphics{};
    PolygonRasterQuality quality{};
    std::vector<GpuDiagnostic> no_diagnostics;
    std::unordered_map<std::uint32_t, render::RenderTexture> bank;

    Impl(std::unique_ptr<render::IRenderBackend> b, HWND w, RenderOptions o)
        : backend(std::move(b)), window(w), options(std::move(o))
    {
        const auto extent = backend->display_extent();
        telemetry.width = extent.width;
        telemetry.height = extent.height;
        telemetry.adapter = backend->info().device;
        telemetry.samples = 1;
        host_wide::set_output_size(telemetry.width, telemetry.height); // R20: the canvas of the source's views
        apply_host_graphics();
    }
    void require_surface_thread() const
    {
        if (std::this_thread::get_id() != owner)
            throw FormatError("polygon surfaces belong to the renderer thread");
    }
    render::RenderExtent extent() const noexcept
    {
        return {telemetry.width, telemetry.height};
    }
    // As renderer.cpp's raster_quality_for: the sampler and texture part of the settings.
    void apply_host_graphics()
    {
        if (!options.host_graphics)
            return;
        const auto revision = host_graphics::revision();
        if (graphics_applied && revision == graphics_revision)
            return;
        graphics = host_graphics::current();
        graphics_revision = revision;
        graphics_applied = true;
        quality = {};
        quality.filter = graphics.texture_filter == host_graphics::TextureFilter::anisotropic
                             ? PolygonRasterQuality::Filter::anisotropic
                         : graphics.texture_filter == host_graphics::TextureFilter::trilinear
                             ? PolygonRasterQuality::Filter::trilinear
                             : PolygonRasterQuality::Filter::original;
        quality.anisotropy = std::clamp<std::uint32_t>(graphics.anisotropy, 1u, 16u);
        quality.generate_mipmaps = graphics.generate_mipmaps;
        quality.texture_edge_fix = graphics.texture_edge_fix;
        quality.high_precision_textures = graphics.high_precision_textures;
        quality.texture_sharpness = std::clamp<std::int32_t>(graphics.texture_sharpness, -3, 3);
        quality.alpha_to_coverage = graphics.alpha_to_coverage;
        quality.smooth_magnification = graphics.smooth_magnification;
        options.vsync = graphics.vsync;
        backend->set_vsync(graphics.vsync);
        telemetry.samples = backend->apply_quality(
            {graphics.msaa_samples, graphics.post_anti_aliasing == host_graphics::PostAntiAliasing::fxaa,
             graphics.smooth_gradients});
        telemetry.fxaa_active = graphics.post_anti_aliasing == host_graphics::PostAntiAliasing::fxaa;
        telemetry.smooth_gradients_active = graphics.smooth_gradients;
        telemetry.alpha_to_coverage_active = quality.alpha_to_coverage && telemetry.samples > 1;
        telemetry.smooth_magnification_active = quality.smooth_magnification;
        telemetry.linear_resolve_active = telemetry.samples > 1;
        telemetry.graphics_revision = revision;
        telemetry.mipmaps_active = quality.generate_mipmaps;
        telemetry.texture_edge_fix_active = quality.texture_edge_fix;
        telemetry.high_precision_textures_active = quality.high_precision_textures;
    }
    void drain_retired()
    {
        std::vector<render::RenderTexture> queue;
        {
            const std::lock_guard guard(retirement->lock);
            queue.swap(retirement->queue);
        }
        for (const auto texture : queue)
            backend->destroy_texture(texture);
    }
    PolygonGpuResource own_texture(render::RenderTexture id)
    {
        auto owner_of = std::make_shared<BackendTexture>();
        owner_of->id = id;
        owner_of->facts = backend->texture_facts(id);
        owner_of->retirement = retirement;
        return PolygonGpuResource(std::shared_ptr<void>(std::move(owner_of)));
    }
    static void note_replacement(const PolygonTextureProfile &profile) noexcept
    {
        host_texture_processing::note_replacement_shape({profile.edge_fix, profile.high_precision, profile.mipmaps});
    }
    PolygonTextureProfile polygon_texture_profile()
    {
        apply_host_graphics();
        PolygonTextureProfile profile;
        profile.edge_fix = quality.texture_edge_fix;
        profile.mipmaps = quality.generate_mipmaps;
        profile.high_precision = quality.high_precision_textures; // Vulkan requires B8G8R8A8 sampling
        // NEW HOST (R28) sharp HUD: this identity's 2D upscale limit, from the setting
        // and the output size now (1 = never; tests/oracles without host_graphics: 1).
        profile.upscale =
            static_cast<std::uint8_t>(options.host_graphics && graphics.sharp_hud
                                          ? host_texture_upscale::factor_for_output(telemetry.width, telemetry.height)
                                          : 1u);
        // R32 perf-swap: a generated identity from this snapshot (the usual 430D40 destination) has
        // this profile without high precision; noted here, the first race load prewarms its swaps.
        auto generated = profile;
        generated.high_precision = false;
        note_replacement(generated);
        return profile;
    }
    PolygonGpuTexture upload(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                             std::span<const std::uint16_t> pixels, const PolygonTextureProfile &profile)
    {
        apply_host_graphics();
        drain_retired();
        // NEW HOST (R28) sharp HUD: 2D UI content is uploaded upscaled, up to the identity's
        // recorded limit (R28b); otherwise `image` is the literal source.
        const auto image = host_texture_upscale::prepare_polygon_upload(token, width, height, pixels, profile.upscale);
        const auto id = backend->upload_texture(image.width, image.height, image.words, profile);
        PolygonGpuTexture texture{token, own_texture(id), polygon_profile_format(profile), {}, {}, profile, 1};
        telemetry.uploaded_texture_bytes += pixels.size_bytes();
        if (image.source)
        {
            texture.recovery = image.source;
            texture.scale = static_cast<std::uint8_t>(image.factor);
        }
        else
        {
            auto words = std::make_shared<PolygonTexturePixels>();
            words->width = width;
            words->height = height;
            words->words.assign(pixels.begin(), pixels.end());
            texture.recovery = std::move(words);
        }
        return texture;
    }
    // 430730's pixels are unspecified: both identities start from the same zero words, and those
    // are their recovery, as the read-back of the D3D12 allocation is there.
    std::vector<PolygonGpuTexture> generate(std::uint32_t primary, std::uint32_t alternate, std::uint32_t dimension)
    {
        require(primary != 0 && alternate != 0 && dimension > 0 && dimension <= 16384,
                "generated polygon texture dimensions/tokens");
        auto profile = polygon_texture_profile();
        profile.high_precision = false; // the resource and its recovery stay 16-bit
        auto recovery = std::make_shared<PolygonTexturePixels>();
        recovery->width = recovery->height = dimension;
        recovery->words.assign(std::size_t(dimension) * dimension, 0);
        // Generated (unspecified-content) textures always keep one level.
        auto single = profile;
        single.mipmaps = single.edge_fix = false;
        std::vector<PolygonGpuTexture> result;
        for (const auto token : primary == alternate ? std::vector{primary} : std::vector{primary, alternate})
        {
            const auto id = backend->upload_texture(dimension, dimension, recovery->words, single);
            result.push_back({token, own_texture(id), polygon_profile_format(profile), {}, recovery, profile, 1});
        }
        return result;
    }
    void validate(const CapturedPolygonSubmission &submission)
    {
        (void)validate_polygon_submission(submission);
    }
    std::optional<PolygonLogicalRasterExtent> retained_canvas(const CapturedPolygonSubmission &submission)
    {
        validate(submission);
        std::optional<PolygonLogicalRasterExtent> logical;
        for (const auto &segment : submission.segments)
            for (const auto &command : segment.device_frame->polygon_commands->commands)
                if (const auto *draw = std::get_if<CapturedPolygonDraw>(&command))
                {
                    const auto w = draw->viewport.full_width, h = draw->viewport.full_height;
                    if (w <= 0 || h <= 0 || w > 16384 || h > 16384)
                        throw FormatError("retained submission has invalid logical canvas");
                    const PolygonLogicalRasterExtent next{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)};
                    if (logical && *logical != next)
                        throw FormatError("retained submission mixes logical canvas extents");
                    logical = next;
                }
        return logical;
    }
    // Draws a validated submission through `ramp` into `destination` (0: the screen). Everything
    // that can refuse the submission happens before the frame opens. False: the frame was skipped.
    bool draw(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp, render::RenderSurface destination,
              std::optional<PolygonLogicalRasterExtent> retained)
    {
        apply_host_graphics();
        drain_retired();
        const auto target = extent();
        const auto logical = retained.value_or(PolygonLogicalRasterExtent{target.width, target.height});
        const auto wide_layout = host_wide::compute_layout(target.width, target.height, host_wide::original_4x3());
        const auto canvas = plan_polygon_canvas(target.width, target.height, logical, retained.has_value(), wide_layout);
        const PolygonFrameTarget frame_target{logical.width,       logical.height,      canvas.canvas_width,
                                              canvas.canvas_height, retained.has_value(), precise};
        struct Segment
        {
            PolygonFramePlan plan;
            const PolygonGpuTextures *textures;
        };
        std::vector<Segment> segments;
        segments.reserve(submission.segments.size());
        std::size_t draws = 0, world_ends = 0, world_end_segment = 0, world_end_draw = 0;
        // R28 bloom: the light draws of the frame, planned like any other.
        struct Lights
        {
            std::shared_ptr<CapturedPolygonFrame> frame;
            PolygonFramePlan plan;
            const PolygonGpuTextures *textures;
        };
        std::vector<Lights> lights;
        const bool bloom = options.host_graphics && graphics.bloom;
        bool light_region = false;
        unsigned scanned_world_ends = 0;
        const auto is_marker = [](const PolygonGpuInsertion &insertion) {
            return host_frame_phase::marker_of(insertion).has_value();
        };
        for (const auto &segment : submission.segments)
        {
            const auto &frame = *segment.device_frame;
            const auto &bank_entries = segment.textures->entries;
            const auto resident = [&](std::uint32_t token) {
                const auto found = std::find_if(bank_entries.begin(), bank_entries.end(),
                                                [&](const auto &entry) { return entry.token == token; });
                require(found != bank_entries.end(), "polygon texture token not resident");
            };
            auto plan =
                plan_polygon_frame(*frame.polygon_commands, frame.initial.polygon, frame_target, resident, is_marker);
            if (bloom)
            {
                auto found = host_frame_phase::scan_phases(*frame.polygon_commands, frame.initial.polygon, true,
                                                           light_region, scanned_world_ends);
                if (found.frame)
                {
                    auto planned = plan_polygon_frame(*found.frame, frame.initial.polygon, frame_target, resident);
                    lights.push_back({std::move(found.frame), std::move(planned), segment.textures.get()});
                }
            }
            require(same_polygon_state(plan.final_state, frame.final.polygon),
                    "recorded segment final state differs from immutable capture");
            draws += plan.draws.size();
            for (std::size_t i = 0; i < plan.draws_before_insertion.size(); ++i)
                if (host_frame_phase::marker_of(frame.polygon_commands->gpu_insertions[i]) ==
                    host_frame_phase::Marker::world_end)
                {
                    ++world_ends;
                    world_end_segment = segments.size();
                    world_end_draw = plan.draws_before_insertion[i];
                }
            segments.push_back({std::move(plan), segment.textures.get()});
        }
        // R28: exactly one race view has one 3D -> 2D boundary. Anything else keeps the single pass.
        const bool split = (telemetry.fxaa_active || !lights.empty()) && world_ends == 1;
        if (split)
            backend->expect_world_end(!lights.empty());
        if (!backend->begin_gamma_frame(destination, target))
            return false;
        for (std::size_t i = 0; i < segments.size(); ++i)
        {
            auto &segment = segments[i];
            bank.clear();
            for (const auto &entry : segment.textures->entries)
                bank.emplace(entry.token, backend_texture(entry.resource).id);
            const auto token_texture = [&](std::uint32_t token) { return bank.at(token); };
            if (split && i == world_end_segment)
            {
                // Each half writes its own draws at their places: the regions stay those of the plan.
                auto hud = segment.plan;
                hud.draws.erase(hud.draws.begin(), hud.draws.begin() + std::ptrdiff_t(world_end_draw));
                segment.plan.draws.resize(world_end_draw);
                backend->draw_on_canvas(segment.plan, canvas, token_texture, quality);
                std::vector<render::RenderLights> glowing;
                for (const auto &light : lights)
                {
                    auto tokens = std::make_shared<std::unordered_map<std::uint32_t, render::RenderTexture>>();
                    for (const auto &entry : light.textures->entries)
                        tokens->emplace(entry.token, backend_texture(entry.resource).id);
                    glowing.push_back({&light.plan, [tokens](std::uint32_t token) { return tokens->at(token); }});
                }
                auto light_quality = quality;
                light_quality.alpha_to_coverage = false;
                backend->finish_world(telemetry.fxaa_active, glowing, canvas, light_quality);
                backend->draw_on_canvas(hud, canvas, token_texture, quality);
            }
            else
                backend->draw_on_canvas(segment.plan, canvas, token_texture, quality);
        }
        backend->end_gamma_frame(ramp);
        telemetry.draws = static_cast<unsigned>(draws);
        ++telemetry.gamma_presentations;
        ++last_fence;
        return true;
    }
    Image take_image()
    {
        for (auto it = pool.begin(); it != pool.end(); ++it)
            if (it->extent == extent())
            {
                const auto image = *it;
                pool.erase(it);
                return image;
            }
        return {backend->create_surface(extent()), 0, extent()};
    }
    void retire(std::optional<Image> &image)
    {
        if (!image)
            return;
        pool.push_back(*image);
        image.reset();
    }
    // A surface frame always runs: a backend only skips frames for the screen.
    Image produce(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp,
                  std::optional<PolygonLogicalRasterExtent> retained, bool prevalidated)
    {
        require_surface_thread();
        if (!prevalidated)
            validate(submission);
        auto image = take_image();
        roles_active = true;
        try
        {
            if (!draw(submission, ramp, image.surface, retained))
                throw FormatError("polygon surface frame was not started");
        }
        catch (...)
        {
            pool.push_back(image);
            throw;
        }
        image.fence = last_fence;
        return image;
    }
    void publish_back(Image image)
    {
        retire(back);
        back = image;
    }
    void present_transient(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp, bool fit_canvas)
    {
        require_surface_thread();
        std::optional<PolygonLogicalRasterExtent> canvas;
        if (fit_canvas)
            canvas = retained_canvas(submission); // validates
        else
            validate(submission);
        if (draw(submission, ramp, 0, canvas))
            ++telemetry.presents;
    }
    void resize(unsigned width, unsigned height)
    {
        require_surface_thread();
        if (width == telemetry.width && height == telemetry.height)
            return;
        // A successful size change discards both image roles (renderer.hpp); callers rebuild them.
        retire(front);
        retire(back);
        for (const auto &image : pool)
            backend->destroy_surface(image.surface);
        pool.clear();
        telemetry.width = width;
        telemetry.height = height;
        host_wide::set_output_size(width, height); // R20: the canvas follows the new target aspect
    }
};

Renderer::Renderer(HWND window, RenderOptions options)
    : Renderer(render::make_window_backend(reinterpret_cast<SDL_Window *>(window), options.debug), window, options)
{
}
Renderer::Renderer(std::unique_ptr<render::IRenderBackend> backend, HWND window, RenderOptions options)
    : impl_(std::make_unique<Impl>(std::move(backend), window, std::move(options)))
{
}
Renderer::~Renderer() = default;
// The source's catalogue has one entry: the device the backend opens is chosen by the backend.
std::vector<RendererAdapterInfo> Renderer::enumerate_d3d12_adapters(bool)
{
    RendererAdapterInfo adapter;
    adapter.description = "Vulkan";
    adapter.dedicated_video_bytes = 256u * 1024u * 1024u;
    return {adapter};
}
RendererDeviceInfo Renderer::device_info() const
{
    // D3D12_FORMAT_SUPPORT1 words of what Vulkan 1.3 guarantees for these formats, and the
    // device's name: the host's admission reads them as it reads a D3D12 device's.
    constexpr std::uint32_t texture2d = 0x20, shader_sample = 0x200, render_target = 0x4000, blendable = 0x8000,
                            depth_stencil = 0x10000;
    RendererDeviceInfo info;
    info.adapter = enumerate_d3d12_adapters().front();
    info.adapter.description = impl_->telemetry.adapter;
    info.rgba8_support = texture2d | shader_sample | render_target | blendable;
    info.a1rgb5_support = texture2d | shader_sample;
    info.depth32_support = texture2d | depth_stencil;
    info.feature_level = 0xb000; // D3D_FEATURE_LEVEL_11_0: the Vulkan 1.3 baseline covers it
    info.color_target_present = info.depth_target_present = true;
    return info;
}
HWND Renderer::native_window() const noexcept
{
    return impl_->window;
}
RenderOptions Renderer::creation_options() const
{
    return impl_->options;
}
RendererHostState Renderer::host_state() const
{
    return {0, true, false};
}
void Renderer::require_polygon_texture_owner(const PolygonGpuTexture &texture) const
{
    if (!texture.resource)
        throw FormatError("polygon recovery texture has no native resource");
    if (static_cast<const BackendTexture *>(texture.resource.Get())->retirement != impl_->retirement)
        throw FormatError("polygon recovery resource belongs to another native device");
}
void Renderer::resize(unsigned width, unsigned height)
{
    impl_->resize(width, height);
}
std::uint64_t Renderer::stage_polygon_back(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp)
{
    auto image = impl_->produce(submission, ramp, std::nullopt, false);
    impl_->publish_back(image);
    return image.fence;
}
std::uint64_t Renderer::stage_polygon_back_fitted(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp)
{
    const auto canvas = impl_->retained_canvas(submission);
    auto image = impl_->produce(submission, ramp, canvas, true);
    impl_->publish_back(image);
    return image.fence;
}
std::uint64_t Renderer::restage_polygon_front(const CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp,
                                              bool fit_canvas)
{
    std::optional<PolygonLogicalRasterExtent> canvas;
    if (fit_canvas)
        canvas = impl_->retained_canvas(submission); // validates
    auto image = impl_->produce(submission, ramp, canvas, fit_canvas);
    impl_->retire(impl_->front);
    impl_->front = image;
    return image.fence;
}
PolygonSurfaceRoles Renderer::restore_polygon_surfaces(const CapturedPolygonSubmission *front,
                                                       const SdrGammaRamp &front_ramp,
                                                       const CapturedPolygonSubmission *back,
                                                       const SdrGammaRamp &back_ramp)
{
    auto &r = *impl_;
    r.require_surface_thread();
    if (r.front || r.back)
        throw FormatError("surface restoration requires empty image roles");
    // Preflight BOTH complete recipes before producing either image.
    const auto front_canvas = front ? r.retained_canvas(*front) : std::nullopt;
    const auto back_canvas = back ? r.retained_canvas(*back) : std::nullopt;
    std::optional<Impl::Image> first, second;
    try
    {
        if (front)
            first = r.produce(*front, front_ramp, front_canvas, true);
        if (back)
            second = r.produce(*back, back_ramp, back_canvas, true);
    }
    catch (...)
    {
        r.retire(first);
        throw;
    }
    r.front = first;
    r.back = second;
    r.roles_active = true;
    return {true, first ? first->fence : 0, second ? second->fence : 0, r.telemetry.width, r.telemetry.height};
}
PolygonSurfaceFlip Renderer::flip_polygon_surfaces()
{
    auto &r = *impl_;
    r.require_surface_thread();
    r.roles_active = true;
    r.front.swap(r.back);
    return r.front ? PolygonSurfaceFlip::completed_front : PolygonSurfaceFlip::empty_front;
}
bool Renderer::present_polygon_front()
{
    auto &r = *impl_;
    r.require_surface_thread();
    if (!r.roles_active)
        throw FormatError("polygon surface refresh requires explicit surface mode");
    if (!r.front)
        return false;
    if (r.front->extent != r.extent())
        throw FormatError("polygon front extent differs from current target");
    if (r.backend->present_surface(r.front->surface))
    {
        ++r.telemetry.presents;
        ++r.last_fence;
    }
    else
        ++r.telemetry.occluded_presents;
    return true;
}
PolygonSurfaceRoles Renderer::polygon_surface_roles() const
{
    const auto &r = *impl_;
    return {r.roles_active, r.front ? r.front->fence : 0, r.back ? r.back->fence : 0, r.telemetry.width,
            r.telemetry.height};
}
PolygonGpuTexture Renderer::upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                                   std::span<const std::uint16_t> a1r5g5b5)
{
    return impl_->upload(token, width, height, a1r5g5b5, impl_->polygon_texture_profile());
}
PolygonGpuTexture Renderer::upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                                   std::span<const std::uint16_t> a1r5g5b5,
                                                   const PolygonTextureProfile &profile)
{
    return impl_->upload(token, width, height, a1r5g5b5, profile);
}
PolygonTextureProfile Renderer::polygon_texture_profile()
{
    return impl_->polygon_texture_profile();
}
std::vector<PolygonGpuTexture> Renderer::generate_polygon_textures(std::uint32_t primary, std::uint32_t alternate,
                                                                   std::uint32_t dimension)
{
    return impl_->generate(primary, alternate, dimension);
}
// The inspection overlay (race_overlay_textures) is linked with the session but never built on the
// source path: its textures live in the viewer of renderer.cpp, which is not here.
std::array<unsigned, 2> Renderer::texture_dimensions(unsigned) const
{
    throw FormatError("the inspection overlay is not on this backend");
}
void Renderer::replace_texture(unsigned, const Image &)
{
    throw FormatError("the inspection overlay is not on this backend");
}
void Renderer::wait_transient_present_buffer()
{
    // The backend waits for its frame slot inside the next frame.
}
void Renderer::present_polygon_submission_transient(const CapturedPolygonSubmission &submission,
                                                    const SdrGammaRamp &ramp, bool fit_canvas)
{
    impl_->present_transient(submission, ramp, fit_canvas);
}
void Renderer::present_polygon_submission_transient(const std::shared_ptr<const CapturedPolygonSubmission> &submission,
                                                    const SdrGammaRamp &ramp, bool fit_canvas)
{
    impl_->present_transient(*submission, ramp, fit_canvas);
}
void Renderer::present_polygon_reprojected(const std::shared_ptr<const CapturedPolygonSubmission> &,
                                           const PolygonReprojection &, const SdrGammaRamp &, bool)
{
    throw FormatError("GPU re-projection (R33) is not on this backend yet");
}
std::uint64_t Renderer::completed_gpu_fence() const
{
    return impl_->last_fence; // queue order: nothing on this path reads a partial state
}
std::uint64_t Renderer::last_submitted_gpu_fence() const noexcept
{
    return impl_->last_fence;
}
void Renderer::set_polygon_precise_vertex_mapping(bool enabled)
{
    if (enabled)
        throw FormatError("the precise vertex mapping (gpu_world) is not on this backend yet");
}
void Renderer::retire_polygon_texture(PolygonGpuResource) noexcept
{
    // Dropping this owner queues the texture; it is destroyed at the next safe point.
}
void Renderer::note_polygon_replacement_profile(const PolygonTextureProfile &profile) noexcept
{
    Impl::note_replacement(profile);
}
bool Renderer::exclusive_fullscreen_supported() const noexcept
{
    return false;
}
bool Renderer::enter_exclusive_fullscreen()
{
    return false;
}
bool Renderer::leave_exclusive_fullscreen()
{
    return true;
}
bool Renderer::exclusive_fullscreen()
{
    return false;
}
void Renderer::vsync(bool enabled)
{
    impl_->options.vsync = enabled;
    impl_->backend->set_vsync(enabled);
}
HANDLE Renderer::frame_event() const
{
    return nullptr;
}
bool Renderer::occluded() const
{
    return false;
}
bool Renderer::transient_present_ready() noexcept
{
    return true;
}
Renderer::DisplayStatistics Renderer::display_statistics() noexcept
{
    return {};
}
const RenderStats &Renderer::stats() const
{
    return impl_->telemetry;
}
void Renderer::finish()
{
    impl_->drain_retired();
}
void Renderer::collect_diagnostics()
{
}
void Renderer::check_health() const
{
}
const std::vector<GpuDiagnostic> &Renderer::diagnostics() const
{
    return impl_->no_diagnostics;
}
} // namespace sgn
