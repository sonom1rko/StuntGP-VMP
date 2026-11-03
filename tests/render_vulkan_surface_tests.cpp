#include "sgn/render/vulkan_backend.hpp"
#include <bit>
#include <cstdlib>
#include <iostream>
#include <string>

// NEW (porting macOS/Linux, Fase 4.5): the presentation of source frames on Vulkan. A frame goes
// through the exact gamma ramp into a retained surface or the display: the ramp's entries reach
// the pixels (per channel, no interpolation, alpha kept), depth starts at zero as in the D3D12
// polygon frames, a frame of several segments keeps them all, surfaces keep their image until
// shown again and may be shown twice, and a fitted or widescreen canvas lands where
// plan_polygon_canvas says, with bars of gamma(0). Runs under the Khronos validation layer with
// synchronization validation: a message fails the test.
namespace
{
using namespace sgn;
using namespace sgn::render;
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
retail::PolygonSubmissionVertex vertex(float x, float y, std::uint32_t diffuse, float z)
{
    retail::PolygonSubmissionVertex out;
    out.words = {f(x), f(y), f(z), f(1.0f), diffuse, 0, 0, 0, 0, 0};
    return out;
}
// Device state: no Z, no blend, no cull, no alpha test, no specular, stages disabled.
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
// A rectangle of one colour in a frame projected for width x height.
CapturedPolygonFrame rectangle(std::uint32_t width, std::uint32_t height, float x0, float y0, float x1, float y1,
                               std::uint32_t diffuse, float z = 0.5f)
{
    CapturedPolygonFrame frame;
    CapturedPolygonDraw d;
    d.type = 5;
    d.fvf = 0x2c4;
    d.flags = 0x1c;
    d.viewport.full_width = std::int32_t(width);
    d.viewport.full_height = std::int32_t(height);
    d.vertices = {vertex(x0 - 0.5f, y0 - 0.5f, diffuse, z), vertex(x1 - 0.5f, y0 - 0.5f, diffuse, z),
                  vertex(x0 - 0.5f, y1 - 0.5f, diffuse, z), vertex(x1 - 0.5f, y1 - 0.5f, diffuse, z)};
    frame.commands.emplace_back(std::move(d));
    return frame;
}
PolygonFramePlan plan(const CapturedPolygonFrame &frame, std::uint32_t width, std::uint32_t height,
                      const PolygonDeviceState &state, float canvas_width = 0, float canvas_height = 0,
                      bool retained = false)
{
    const PolygonFrameTarget target{width, height, canvas_width ? canvas_width : float(width),
                                    canvas_height ? canvas_height : float(height), retained, false};
    return plan_polygon_frame(frame, state, target, [](std::uint32_t) {});
}
constexpr auto no_texture = [](std::uint32_t) { return RenderTexture{}; };
struct Pixels
{
    std::vector<std::uint8_t> bytes;
    std::uint32_t width{};
    Rgba at(std::uint32_t x, std::uint32_t y) const
    {
        const auto *p = bytes.data() + (std::size_t(y) * width + x) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
};
std::string text(Rgba c)
{
    return std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + "," + std::to_string(c[3]);
}
void expect(const Pixels &image, std::uint32_t x, std::uint32_t y, Rgba wanted, const std::string &what)
{
    const auto got = image.at(x, y);
    require(got == wanted, what + " at " + std::to_string(x) + "," + std::to_string(y) + ": got " + text(got) +
                               ", wanted " + text(wanted));
}
constexpr std::uint32_t red = 0xFFFF0000u, green = 0xFF00FF00u, blue = 0xFF0000FFu, white = 0xFFFFFFFFu;
constexpr std::uint32_t size = 32;
// Every channel its own mapping, none of them the identity. High byte of the U16 entry is what an
// 8-bit target keeps: entry = byte * 257.
SdrGammaRamp ramp_of(int r_add, int g_add, int b_add)
{
    SdrGammaRamp ramp{};
    const int add[3]{r_add, g_add, b_add};
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < 256; ++i)
            ramp[std::size_t(c * 256 + i)] = std::uint16_t(std::clamp(i + add[c], 0, 255) * 257);
    return ramp;
}
struct Screen
{
    IOffscreenRenderBackend &backend;
    Pixels shown(RenderSurface surface)
    {
        require(backend.present_surface(surface), "surface shown");
        return {backend.read_back(), backend.read_back_extent().width};
    }
    // One frame of plans straight to the display.
    Pixels frame(std::vector<PolygonFramePlan> plans, const SdrGammaRamp &ramp)
    {
        if (!backend.begin_gamma_frame(0, {size, size}))
            throw std::runtime_error("frame not started");
        for (const auto &p : plans)
            backend.draw(p, no_texture, {});
        backend.end_gamma_frame(ramp);
        return {backend.read_back(), backend.read_back_extent().width};
    }
};
} // namespace

int main()
{
    try
    {
        setenv("VK_LAYER_VALIDATE_SYNC", "1", 1);
        VulkanOptions options;
        options.validation = true;
        auto backend = make_vulkan_offscreen_backend(options);
        require(vulkan_validation_active(), "validation layer active");
        Screen screen{*backend};
        const auto state = base();
        const auto identity = identity_sdr_gamma();

        // The identity ramp keeps every colour; the frame starts black, alpha 1.
        {
            const auto image = screen.frame({plan(rectangle(size, size, 8, 8, 24, 24, 0xFF40A0C0u), size, size, state)},
                                            identity);
            expect(image, 16, 16, {0x40, 0xA0, 0xC0, 255}, "identity ramp");
            expect(image, 2, 2, {0, 0, 0, 255}, "black clear");
            require(backend->display_extent() == RenderExtent{size, size}, "display extent");
        }
        // The ramp reaches the pixels per channel, and the clear colour goes through it as well.
        {
            const auto image = screen.frame({plan(rectangle(size, size, 8, 8, 24, 24, 0xFF40A0C0u), size, size, state)},
                                            ramp_of(10, 20, -30));
            expect(image, 16, 16, {0x4A, 0xB4, 0xA2, 255}, "ramp per channel");
            expect(image, 2, 2, {10, 20, 0, 255}, "gamma(0) on the clear");
        }
        // No interpolation between entries: a single changed entry changes only that value.
        {
            auto ramp = identity;
            ramp[0x41] = 200 * 257;
            auto image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF414243u), size, size, state)}, ramp);
            expect(image, 16, 16, {200, 0x42, 0x43, 255}, "the entry of that value");
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF404243u), size, size, state)}, ramp);
            expect(image, 16, 16, {0x40, 0x42, 0x43, 255}, "the entry next to it");
        }
        // The high byte of the U16 entry rounds as UNORM: 0x8080 is exactly 128.
        {
            auto ramp = identity;
            ramp[0x10] = 0x8080;
            const auto image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF101112u), size, size, state)}, ramp);
            expect(image, 16, 16, {128, 0x11, 0x12, 255}, "16-bit entry to UNORM");
        }
        // Depth starts at zero: LESSEQUAL (4) against the cleared value fails, GREATEREQUAL (7) passes.
        {
            auto depth = state;
            depth.render[7] = 1;  // Z enable
            depth.render[14] = 1; // Z write
            depth.render[23] = 4;
            auto image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, red), size, size, depth)}, identity);
            expect(image, 16, 16, {0, 0, 0, 255}, "LESSEQUAL fails against depth 0");
            depth.render[23] = 7;
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, red), size, size, depth)}, identity);
            expect(image, 16, 16, {255, 0, 0, 255}, "GREATEREQUAL passes against depth 0");
            // And it is the depth of the whole frame: a later segment tests against the earlier one.
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, red, 0.5f), size, size, depth),
                                  plan(rectangle(size, size, 0, 0, 16, 32, green, 0.25f), size, size, depth),
                                  plan(rectangle(size, size, 16, 0, 32, 32, blue, 0.75f), size, size, depth)},
                                 identity);
            expect(image, 8, 16, {255, 0, 0, 255}, "nearer segment hidden");
            expect(image, 24, 16, {0, 0, 255, 255}, "farther segment drawn");
        }
        // A frame of several segments keeps each one's geometry, in order.
        {
            const auto image = screen.frame({plan(rectangle(size, size, 0, 0, 16, 32, red), size, size, state),
                                             plan(rectangle(size, size, 16, 0, 32, 32, green), size, size, state),
                                             plan(rectangle(size, size, 8, 8, 24, 24, blue), size, size, state)},
                                            identity);
            expect(image, 2, 2, {255, 0, 0, 255}, "first segment");
            expect(image, 30, 2, {0, 255, 0, 255}, "second segment");
            expect(image, 16, 16, {0, 0, 255, 255}, "third segment on top");
        }
        // Segments past the geometry buffer's capacity: earlier draws keep their outgrown buffer.
        {
            CapturedPolygonFrame big;
            CapturedPolygonDraw d;
            d.type = 4;
            d.fvf = 0x2c4;
            d.flags = 0x1c;
            d.viewport.full_width = d.viewport.full_height = std::int32_t(size);
            for (int i = 0; i < 20000; ++i)
            {
                d.vertices.push_back(vertex(15.5f, 15.5f, green, 0.5f));
                d.vertices.push_back(vertex(31.5f, 15.5f, green, 0.5f));
                d.vertices.push_back(vertex(15.5f, 31.5f, green, 0.5f));
            }
            big.commands.emplace_back(std::move(d));
            const auto image = screen.frame({plan(rectangle(size, size, 0, 0, 16, 16, red), size, size, state),
                                             plan(big, size, size, state),
                                             plan(rectangle(size, size, 16, 0, 32, 16, blue), size, size, state)},
                                            identity);
            expect(image, 4, 4, {255, 0, 0, 255}, "before the buffer grew");
            expect(image, 18, 18, {0, 255, 0, 255}, "the large segment");
            expect(image, 28, 4, {0, 0, 255, 255}, "after it");
        }
        // Surfaces: staged while another is shown, kept unchanged, shown again.
        {
            const auto front = backend->create_surface({size, size}), back = backend->create_surface({size, size});
            require(front != 0 && back != 0 && front != back, "two surfaces");
            auto stage = [&](RenderSurface surface, std::uint32_t colour, const SdrGammaRamp &ramp) {
                require(backend->begin_gamma_frame(surface, {size, size}), "stage");
                backend->draw(plan(rectangle(size, size, 0, 0, 32, 32, colour), size, size, state), no_texture, {});
                backend->end_gamma_frame(ramp);
            };
            stage(front, red, identity);
            stage(back, blue, ramp_of(0, 40, 0));
            expect(screen.shown(front), 16, 16, {255, 0, 0, 255}, "front");
            expect(screen.shown(back), 16, 16, {0, 40, 255, 255}, "back, its own ramp baked in");
            expect(screen.shown(front), 16, 16, {255, 0, 0, 255}, "front again, unchanged");
            expect(screen.shown(front), 2, 30, {255, 0, 0, 255}, "front shown twice in a row");
            for (int i = 0; i < 40; ++i) // the flip's rhythm, reusing the images
            {
                const auto target = i % 2 ? front : back;
                stage(target, i % 2 ? green : white, identity);
                expect(screen.shown(target), 16, 16, i % 2 ? Rgba{0, 255, 0, 255} : Rgba{255, 255, 255, 255}, "flip");
            }
            bool rejected = false;
            try
            {
                (void)backend->begin_gamma_frame(front, {size * 2, size});
            }
            catch (const VulkanError &)
            {
                rejected = true;
            }
            require(rejected, "a frame of another size than its surface");
            backend->destroy_surface(back);
            rejected = false;
            try
            {
                (void)backend->present_surface(back);
            }
            catch (const VulkanError &)
            {
                rejected = true;
            }
            require(rejected, "a destroyed surface");
            backend->destroy_surface(front);
        }
        // A fitted canvas: 32x32 logical in a 64x32 target, centred, bars of gamma(0).
        {
            const std::uint32_t w = 64, h = 32;
            const auto canvas = plan_polygon_canvas(w, h, {size, size}, true, host_wide::Layout{});
            require(backend->begin_gamma_frame(0, {w, h}), "fitted frame");
            backend->draw_on_canvas(plan(rectangle(size, size, 0, 0, 32, 32, green), size, size, state), canvas,
                                    no_texture, {});
            backend->end_gamma_frame(ramp_of(5, 0, 0));
            const Pixels image{backend->read_back(), backend->read_back_extent().width};
            require(backend->read_back_extent() == RenderExtent{w, h}, "fitted frame's size");
            expect(image, 8, 16, {5, 0, 0, 255}, "left bar");
            expect(image, 15, 16, {5, 0, 0, 255}, "last pixel of the left bar");
            expect(image, 16, 16, {5, 255, 0, 255}, "first pixel of the canvas");
            expect(image, 47, 16, {5, 255, 0, 255}, "last pixel of the canvas");
            expect(image, 48, 16, {5, 0, 0, 255}, "right bar");
        }
        // A fitted canvas scales: 32x32 logical in a 64x64 target doubles every pixel.
        {
            const std::uint32_t t = 64;
            const auto canvas = plan_polygon_canvas(t, t, {size, size}, true, host_wide::Layout{});
            require(backend->begin_gamma_frame(0, {t, t}), "scaled frame");
            backend->draw_on_canvas(plan(rectangle(size, size, 16, 16, 32, 32, green), size, size, state), canvas,
                                    no_texture, {});
            backend->end_gamma_frame(identity);
            const Pixels image{backend->read_back(), backend->read_back_extent().width};
            expect(image, 31, 31, {0, 0, 0, 255}, "before the scaled edge");
            expect(image, 32, 32, {0, 255, 0, 255}, "the scaled edge");
        }
        // A widescreen canvas: the capture is its centre, moved by the offset.
        {
            host_wide::Layout wide;
            wide.canvas_width = 64.0f; // virtual units; a logical 640x480 makes them equal to its units
            wide.canvas_height = 32.0f;
            wide.extend_x = 16.0f;
            wide.pixels_per_unit = 1.0f;
            const std::uint32_t w = 64, h = 32;
            const auto canvas = plan_polygon_canvas(w, h, {640, 480}, true, wide);
            require(canvas.wide && canvas.offset_x == 16.0f && canvas.canvas_width == float(w), "wide canvas");
            require(backend->begin_gamma_frame(0, {w, h}), "wide frame");
            const auto frame = rectangle(size, size, 0, 0, 32, 32, blue); // the plan points into it
            backend->draw_on_canvas(plan(frame, size, size, state, float(w), float(h), true), canvas, no_texture, {});
            backend->end_gamma_frame(identity);
            const Pixels image{backend->read_back(), backend->read_back_extent().width};
            expect(image, 15, 16, {0, 0, 0, 255}, "before the moved capture");
            expect(image, 16, 16, {0, 0, 255, 255}, "the capture moved by the offset");
            expect(image, 47, 16, {0, 0, 255, 255}, "end of the moved capture");
            expect(image, 48, 16, {0, 0, 0, 255}, "after the moved capture");
        }
        // Misuse.
        {
            bool rejected = false;
            try
            {
                backend->end_gamma_frame(identity);
            }
            catch (const VulkanError &)
            {
                rejected = true;
            }
            require(rejected, "end_gamma_frame without a frame");
            require(backend->begin_frame({size, size}, {0, 0, 0, 1}), "a plain frame");
            rejected = false;
            try
            {
                backend->end_gamma_frame(identity);
            }
            catch (const VulkanError &)
            {
                rejected = true;
            }
            backend->end_frame();
            require(rejected, "end_gamma_frame of a plain frame");
            require(backend->begin_gamma_frame(0, {size, size}), "a gamma frame");
            rejected = false;
            try
            {
                backend->end_frame();
            }
            catch (const VulkanError &)
            {
                rejected = true;
            }
            backend->end_gamma_frame(identity);
            require(rejected, "end_frame of a gamma frame");
            require(!backend->begin_gamma_frame(0, {0, size}), "an empty extent skips the frame");
        }
        backend.reset();
        require(vulkan_validation_messages() == 0, "no validation warnings or errors");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
