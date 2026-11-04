#include "sgn/render/vulkan_backend.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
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
// A triangle with a long slanted edge, which FXAA has something to do on.
CapturedPolygonFrame slant(float x0, float x1, std::uint32_t diffuse)
{
    CapturedPolygonFrame frame;
    CapturedPolygonDraw d;
    d.type = 4;
    d.fvf = 0x2c4;
    d.flags = 0x1c;
    d.viewport.full_width = d.viewport.full_height = 32;
    d.vertices = {vertex(x0 - 0.5f, -0.5f, diffuse, 0.5f), vertex(x0 - 0.5f, 31.5f, diffuse, 0.5f),
                  vertex(x1 - 0.5f, 31.5f, diffuse, 0.5f)};
    frame.commands.emplace_back(std::move(d));
    return frame;
}
// The glow of a square of `value`, from x0 to x1 in both axes, on a frame of `size`: the passes of
// the shader on the CPU, without the 10 or 11 bits of the levels.
struct Level
{
    int size{};
    std::vector<double> texels;
    double &at(int x, int y)
    {
        return texels[std::size_t(y) * std::size_t(size) + std::size_t(x)];
    }
    double sample(double u, double v)
    {
        const double x = u * size - 0.5, y = v * size - 0.5;
        const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
        const double fx = x - x0, fy = y - y0;
        const auto clamped = [&](int i, int j) {
            return at(std::clamp(i, 0, size - 1), std::clamp(j, 0, size - 1));
        };
        return (clamped(x0, y0) * (1 - fx) + clamped(x0 + 1, y0) * fx) * (1 - fy) +
               (clamped(x0, y0 + 1) * (1 - fx) + clamped(x0 + 1, y0 + 1) * fx) * fy;
    }
    double tent(double u, double v, double h)
    {
        double sum = sample(u - 2 * h, v) + sample(u + 2 * h, v) + sample(u, v - 2 * h) + sample(u, v + 2 * h);
        sum += (sample(u - h, v - h) + sample(u + h, v - h) + sample(u - h, v + h) + sample(u + h, v + h)) * 2;
        return sum / 12;
    }
};
Level expected_glow(int size, int x0, int x1, double value)
{
    Level quarter{size / 4, std::vector<double>(std::size_t(size / 4) * std::size_t(size / 4))};
    for (int y = 0; y < quarter.size; ++y)
        for (int x = 0; x < quarter.size; ++x)
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i)
                {
                    const int px = x * 4 + i, py = y * 4 + j;
                    quarter.at(x, y) += px >= x0 && px < x1 && py >= x0 && py < x1 ? value / 16 : 0;
                }
    const auto down = [](Level &from, int target_size) {
        Level out{target_size, std::vector<double>(std::size_t(target_size) * std::size_t(target_size))};
        const double o = 1.0 / from.size;
        for (int y = 0; y < target_size; ++y)
            for (int x = 0; x < target_size; ++x)
            {
                const double u = (x + 0.5) / target_size, v = (y + 0.5) / target_size;
                out.at(x, y) = (from.sample(u, v) * 4 + from.sample(u - o, v - o) + from.sample(u + o, v + o) +
                                from.sample(u + o, v - o) + from.sample(u - o, v + o)) /
                               8;
            }
        return out;
    };
    const auto up = [](Level &from, Level &same) {
        Level out{same.size, std::vector<double>(same.texels.size())};
        for (int y = 0; y < same.size; ++y)
            for (int x = 0; x < same.size; ++x)
                out.at(x, y) = from.tent((x + 0.5) / same.size, (y + 0.5) / same.size, 0.5 / from.size) + same.at(x, y);
        return out;
    };
    auto eighth = down(quarter, size / 8);
    auto sixteenth = down(eighth, size / 16);
    auto back = up(sixteenth, eighth);
    return up(back, quarter);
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
        // MSAA: an edge inside a pixel is covered in part; flat areas stay exact. The resolve is the R27
        // linear-light mean: half white over black is 188, not 128.
        auto triangle = [&](std::uint32_t colour) {
            CapturedPolygonFrame frame;
            CapturedPolygonDraw d;
            d.type = 4;
            d.fvf = 0x2c4;
            d.flags = 0x1c;
            d.viewport.full_width = d.viewport.full_height = std::int32_t(size);
            d.vertices = {vertex(-0.5f, -0.5f, colour, 0.5f), vertex(31.5f, -0.5f, colour, 0.5f),
                          vertex(-0.5f, 31.5f, colour, 0.5f)};
            frame.commands.emplace_back(std::move(d));
            return frame;
        };
        {
            const auto frame = triangle(white);
            require(backend->apply_quality({1, false, false}) == 1, "one sample");
            auto image = screen.frame({plan(frame, size, size, state)}, identity);
            int partial = 0;
            for (std::uint32_t i = 0; i < size; ++i)
                for (std::uint32_t j = 0; j < size; ++j)
                    partial += image.at(i, j)[0] != 0 && image.at(i, j)[0] != 255;
            require(partial == 0, "one sample: every pixel in or out");
            const auto samples = backend->apply_quality({4, false, false});
            require(samples == 4, "four samples: " + std::to_string(samples));
            image = screen.frame({plan(frame, size, size, state)}, identity);
            int edge = 0, linear = 0;
            for (std::uint32_t i = 0; i < size; ++i)
                for (std::uint32_t j = 0; j < size; ++j)
                {
                    const auto v = image.at(i, j)[0];
                    edge += v != 0 && v != 255;
                    linear += v >= 186 && v <= 190; // two of four samples
                }
            require(edge >= 16, "four samples: the edge is smoothed, " + std::to_string(edge) + " pixels");
            require(linear > 0, "the resolve averages in linear light");
            expect(image, 4, 4, {255, 255, 255, 255}, "inside stays exact");
            expect(image, 28, 28, {0, 0, 0, 255}, "outside stays exact");
            // A sample count the device lacks comes down; surfaces and frames keep working.
            require(backend->apply_quality({8, false, false}) <= 8, "eight samples at most");
            const auto surface = backend->create_surface({size, size});
            require(backend->begin_gamma_frame(surface, {size, size}), "MSAA into a surface");
            backend->draw(plan(frame, size, size, state), no_texture, {});
            backend->end_gamma_frame(identity);
            expect(screen.shown(surface), 4, 4, {255, 255, 255, 255}, "MSAA surface");
            backend->destroy_surface(surface);
            // The highest count at or below the request: two where the device has it, else one (lavapipe).
            const auto lowered = backend->apply_quality({3, false, false});
            require(lowered == 1 || lowered == 2, "three samples come down: " + std::to_string(lowered));
            image = screen.frame({plan(frame, size, size, state)}, identity);
            expect(image, 4, 4, {255, 255, 255, 255}, "a lowered count");
        }
        // Alpha-to-coverage: an alpha-tested draw under MSAA keeps partial coverage at the threshold.
        {
            auto tested = state;
            tested.render[15] = 1; // alpha test on
            tested.render[24] = 124; // the threshold lands at the middle of pixel 15
            tested.render[25] = 7; // GREATEREQUAL
            CapturedPolygonFrame frame;
            CapturedPolygonDraw d;
            d.type = 5;
            d.fvf = 0x2c4;
            d.flags = 0x1c;
            d.viewport.full_width = d.viewport.full_height = std::int32_t(size);
            // Alpha runs from 0 on the left to 255 on the right.
            d.vertices = {vertex(-0.5f, -0.5f, 0x00FFFFFFu, 0.5f), vertex(31.5f, -0.5f, 0xFFFFFFFFu, 0.5f),
                          vertex(-0.5f, 31.5f, 0x00FFFFFFu, 0.5f), vertex(31.5f, 31.5f, 0xFFFFFFFFu, 0.5f)};
            frame.commands.emplace_back(std::move(d));
            const auto p = plan(frame, size, size, tested);
            const auto middle_values = [&](bool coverage) {
                PolygonRasterQuality quality;
                quality.alpha_to_coverage = coverage;
                require(backend->begin_gamma_frame(0, {size, size}), "coverage frame");
                backend->draw(p, no_texture, quality);
                backend->end_gamma_frame(identity);
                const Pixels image{backend->read_back(), backend->read_back_extent().width};
                int partial = 0;
                for (std::uint32_t x = 0; x < size; ++x)
                    partial += image.at(x, 16)[0] != 0 && image.at(x, 16)[0] != 255;
                return partial;
            };
            require(backend->apply_quality({4, false, false}) == 4, "four samples");
            require(middle_values(false) == 0, "discard: a hard edge");
            require(middle_values(true) > 0, "coverage: a soft edge");
            require(backend->apply_quality({1, false, false}) == 1, "one sample");
            require(middle_values(true) == 0, "no coverage without MSAA");
        }
        // FXAA softens an aliased edge after the frame and leaves flat colour alone.
        {
            const auto frame = triangle(white);
            require(backend->apply_quality({1, true, false}) == 1, "FXAA");
            const auto image = screen.frame({plan(frame, size, size, state)}, identity);
            int partial = 0;
            for (std::uint32_t i = 0; i < size; ++i)
                for (std::uint32_t j = 0; j < size; ++j)
                    partial += image.at(i, j)[0] != 0 && image.at(i, j)[0] != 255;
            require(partial >= 16, "FXAA blends the edge: " + std::to_string(partial));
            expect(image, 4, 4, {255, 255, 255, 255}, "FXAA keeps flat colour");
            // The ramp is the same exact lookup after FXAA.
            const auto dark = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF404040u), size, size, state)},
                                           ramp_of(10, 20, -30));
            expect(dark, 16, 16, {0x4A, 0x54, 0x22, 255}, "FXAA then the ramp");
        }
        // Smooth gradients (R27): the game's neutral ramp reaches white; exact codes never move; the
        // store dithers values between codes with a fixed pattern.
        {
            SdrGammaRamp neutral{};
            for (std::size_t i = 0; i < neutral.size(); ++i)
                neutral[i] = std::uint16_t((i % 256) * 255);
            require(backend->apply_quality({1, false, false}) == 1, "plain");
            auto image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, white), size, size, state)}, neutral);
            expect(image, 16, 16, {253, 253, 253, 255}, "the neutral game ramp stops at 253 without the fix");
            require(backend->apply_quality({1, false, true}) == 1, "dither");
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, white), size, size, state)}, neutral);
            expect(image, 16, 16, {255, 255, 255, 255}, "the neutral game ramp reaches white");
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF407FC0u), size, size, state)}, identity);
            expect(image, 16, 16, {0x40, 0x7F, 0xC0, 255}, "an exact code stays exact");
            auto between = identity;
            for (std::size_t i = 0; i < 256; ++i)
                between[i] = std::uint16_t(std::min<unsigned>(unsigned(i) * 257 + 128, 65535));
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, 0xFF404040u), size, size, state)}, between);
            int low = 0, high = 0;
            for (std::uint32_t i = 0; i < size; ++i)
                for (std::uint32_t j = 0; j < size; ++j)
                    (image.at(i, j)[0] == 0x40 ? low : high) += 1;
            require(low > 200 && high > 200, "half a code dithers: " + std::to_string(low) + "/" + std::to_string(high));
            require(backend->apply_quality({1, true, true}) == 1, "FXAA and dither together");
            image = screen.frame({plan(rectangle(size, size, 0, 0, 32, 32, white), size, size, state)}, neutral);
            expect(image, 16, 16, {255, 255, 255, 255}, "both together");
            (void)backend->apply_quality({1, false, false});
        }
        // Smooth magnification takes the bicubic variant only for textured, non screen-flat draws.
        {
            const std::vector<std::uint16_t> texels{0x8000, 0xFFFF, 0xFFFF, 0x8000};
            const auto texture = backend->upload_texture(2, 2, texels, {});
            auto textured = state;
            textured.stage[0][1] = 2; // COLOROP select arg1
            textured.stage[0][2] = 2; // texture
            textured.stage[0][16] = textured.stage[0][17] = 2; // LINEAR
            textured.texture[0] = 3;
            CapturedPolygonFrame frame;
            CapturedPolygonDraw d;
            d.type = 5;
            d.fvf = 0x2c4;
            d.flags = 0x1c;
            d.viewport.full_width = d.viewport.full_height = std::int32_t(size);
            auto corner = [&](float x, float y, float rhw, float u, float v) {
                auto out = vertex(x, y, white, 0.5f);
                out.words[3] = f(rhw);
                out.words[6] = out.words[8] = f(u);
                out.words[7] = out.words[9] = f(v);
                return out;
            };
            d.vertices = {corner(-0.5f, -0.5f, 1.0f, 0, 0), corner(31.5f, -0.5f, 1.01f, 1, 0),
                          corner(-0.5f, 31.5f, 1.0f, 0, 1), corner(31.5f, 31.5f, 1.01f, 1, 1)};
            frame.commands.emplace_back(std::move(d));
            const PolygonFrameTarget target{size, size, float(size), float(size), false, false};
            const auto p = plan_polygon_frame(frame, textured, target, [](std::uint32_t) {});
            const auto render = [&](bool smooth) {
                PolygonRasterQuality quality;
                quality.smooth_magnification = smooth;
                require(backend->begin_gamma_frame(0, {size, size}), "magnified frame");
                backend->draw(p, [&](std::uint32_t) { return texture; }, quality);
                backend->end_gamma_frame(identity);
                return backend->read_back();
            };
            require(render(false) != render(true), "the bicubic variant changes a magnified texture");
            backend->destroy_texture(texture);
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
        PolygonCanvas exact;
        exact.canvas_width = exact.viewport_width = float(size);
        exact.canvas_height = exact.viewport_height = float(size);
        // R28: a split frame. FXAA touches what was drawn before finish_world, the rest stays as it
        // was drawn, and the frame goes on with its colour and depth.
        for (const std::uint32_t samples : {1u, 4u})
        {
            const auto world_frame = slant(0, 14, white), hud_frame = slant(18, 32, white);
            const auto world = plan(world_frame, size, size, state), hud = plan(hud_frame, size, size, state);
            const auto split = [&](bool fxaa) {
                backend->expect_world_end(false);
                require(backend->begin_gamma_frame(0, {size, size}), "a split frame");
                backend->draw(world, no_texture, {});
                backend->finish_world(fxaa, {}, exact, {});
                backend->draw(hud, no_texture, {});
                backend->end_gamma_frame(identity);
                return Pixels{backend->read_back(), backend->read_back_extent().width};
            };
            const auto named = " at " + std::to_string(samples) + " samples";
            require(backend->apply_quality({samples, false, false}) == samples, "sample count");
            const auto plain = screen.frame({world, hud}, identity);
            const auto unfiltered = split(false);
            require(plain.bytes == unfiltered.bytes, "a split without FXAA changes nothing" + named);
            require(backend->apply_quality({samples, true, false}) == samples, "sample count");
            const auto whole = screen.frame({world, hud}, identity);
            const auto filtered = split(true);
            int world_changed = 0, hud_changed = 0, hud_whole_changed = 0, away_from_whole = 0;
            for (std::uint32_t y = 0; y < size; ++y)
                for (std::uint32_t x = 0; x < size; ++x)
                {
                    const auto a = plain.at(x, y), b = filtered.at(x, y), c = whole.at(x, y);
                    (x < 16 ? world_changed : hud_changed) += a != b;
                    hud_whole_changed += x >= 16 && a != c;
                    if (x < 16)
                        for (int i = 0; i < 3; ++i)
                            away_from_whole = std::max(away_from_whole, std::abs(b[std::size_t(i)] - c[std::size_t(i)]));
                }
            require(world_changed > 0, "FXAA reaches the 3D part" + named);
            require(hud_whole_changed > 0, "FXAA of a whole frame reaches its right half" + named);
            require(hud_changed == 0, "the 2D part is left alone: " + std::to_string(hud_changed) + named);
            require(away_from_whole <= 2, "the 3D part as FXAA of the whole frame: " + std::to_string(away_from_whole) + named);
            // Depth goes on: the 2D part tests against the 3D part, also behind a resolve.
            auto depth = state;
            depth.render[7] = 1;  // Z enable
            depth.render[14] = 1; // Z write
            depth.render[23] = 7; // GREATEREQUAL
            backend->expect_world_end(false);
            require(backend->begin_gamma_frame(0, {size, size}), "a split frame");
            backend->draw(plan(rectangle(size, size, 0, 0, 32, 32, red, 0.5f), size, size, depth), no_texture, {});
            backend->finish_world(true, {}, exact, {});
            backend->draw(plan(rectangle(size, size, 0, 0, 16, 32, green, 0.25f), size, size, depth), no_texture, {});
            backend->draw(plan(rectangle(size, size, 16, 0, 32, 32, blue, 0.75f), size, size, depth), no_texture, {});
            backend->end_gamma_frame(identity);
            const Pixels image{backend->read_back(), backend->read_back_extent().width};
            expect(image, 8, 16, {255, 0, 0, 255}, "behind the 3D part" + named);
            expect(image, 24, 16, {0, 0, 255, 255}, "before the 3D part" + named);
            // The next frame is whole again, with its FXAA.
            require(screen.frame({world, hud}, identity).bytes == whole.bytes, "the next frame is not split" + named);
        }
        // R28 bloom: the lights glow around themselves, behind the 2D part, and what hides them hides
        // their glow. The level chain needs a larger frame than the others.
        for (const std::uint32_t samples : {1u, 4u})
            for (const bool fxaa : {false, true})
            {
                constexpr std::uint32_t big = 256;
                const auto named = std::string(fxaa ? " with FXAA" : "") + " at " + std::to_string(samples) + " samples";
                require(backend->apply_quality({samples, fxaa, false}) == samples, "sample count");
                PolygonCanvas canvas;
                canvas.canvas_width = canvas.viewport_width = canvas.canvas_height = canvas.viewport_height = float(big);
                auto additive = state;
                additive.render[27] = 1; // blend on
                additive.render[19] = additive.render[20] = 2; // ONE, ONE
                additive.render[7] = 1; // Z enable, no write
                additive.render[23] = 7; // GREATEREQUAL
                auto solid = state;
                solid.render[7] = solid.render[14] = 1; // Z enable and write
                solid.render[23] = 7;
                const std::uint32_t grey = 0xFF808080u;
                const auto light_frame = rectangle(big, big, 112, 112, 144, 144, grey, 0.5f);
                const auto light = plan(light_frame, big, big, additive);
                const auto hud_frame = rectangle(big, big, 150, 120, 170, 136, green);
                const auto hud = plan(hud_frame, big, big, state);
                const auto wall_frame = rectangle(big, big, 0, 0, big, big, 0xFF000000u, 0.75f);
                const auto wall = plan(wall_frame, big, big, solid);
                const auto shot = [&](bool glow, bool hidden) {
                    backend->expect_world_end(glow);
                    require(backend->begin_gamma_frame(0, {big, big}), "a bloom frame");
                    if (hidden)
                        backend->draw_on_canvas(wall, canvas, no_texture, {});
                    backend->draw_on_canvas(light, canvas, no_texture, {});
                    const std::array lights{RenderLights{&light, no_texture}};
                    backend->finish_world(fxaa, glow ? std::span<const RenderLights>(lights) : std::span<const RenderLights>{},
                                          canvas, {});
                    backend->draw_on_canvas(hud, canvas, no_texture, {});
                    backend->end_gamma_frame(identity);
                    return Pixels{backend->read_back(), backend->read_back_extent().width};
                };
                const auto dark = shot(false, false), bright = shot(true, false), walled = shot(true, true);
                expect(dark, 104, 128, {0, 0, 0, 255}, "no glow without lights" + named);
                require(dark.at(128, 128)[0] == 0x80, "the light itself" + named);
                const auto near_edge = bright.at(106, 128)[0], farther = bright.at(92, 128)[0], far_away = bright.at(16, 128)[0];
                require(near_edge > farther && farther > 0,
                        "the glow fades: " + std::to_string(near_edge) + ", " + std::to_string(farther) + named);
                require(far_away == 0, "the glow stays near: " + std::to_string(far_away) + named);
                require(bright.at(128, 128)[0] > 0x80 && bright.at(128, 128)[0] <= 0x80 + 0x60,
                        "the light gains a modest part of itself: " + std::to_string(bright.at(128, 128)[0]) + named);
                require(bright.at(128, 128)[0] == bright.at(128, 128)[1] && bright.at(106, 128)[0] == bright.at(106, 128)[2],
                        "grey stays grey" + named);
                require(std::abs(bright.at(106, 128)[0] - bright.at(149, 128)[0]) <= 3 ||
                            bright.at(149, 128)[0] >= near_edge / 2,
                        "the glow reaches both sides" + named);
                expect(bright, 160, 128, {0, 255, 0, 255}, "the 2D part is drawn over the glow" + named);
                expect(walled, 106, 128, {0, 0, 0, 255}, "what hides a light hides its glow" + named);
                expect(walled, 128, 128, {0, 0, 0, 255}, "and the light" + named);
                if (!fxaa)
                {
                    // The chain as the shader says, along a row and a column of the glow.
                    auto glow = expected_glow(int(big), 112, 144, 128.0);
                    int worst = 0;
                    for (std::uint32_t i = 60; i < 112; ++i)
                    {
                        const double u = (i + 0.5) / big, v = 128.5 / big, h = 0.5 / glow.size;
                        const int wanted_row = int(std::lround(0.25 * glow.tent(u, v, h)));
                        const int wanted_column = int(std::lround(0.25 * glow.tent(v, u, h)));
                        worst = std::max({worst, std::abs(bright.at(i, 128)[0] - wanted_row),
                                          std::abs(bright.at(128, i)[0] - wanted_column)});
                    }
                    require(worst <= 2, "the glow is the chain's: off by " + std::to_string(worst) + named);
                }
                // The frame goes on with the depth of the 3D part after the lights.
                backend->expect_world_end(true);
                require(backend->begin_gamma_frame(0, {big, big}), "a bloom frame");
                backend->draw_on_canvas(wall, canvas, no_texture, {});
                const std::array lights{RenderLights{&light, no_texture}};
                backend->finish_world(fxaa, lights, canvas, {});
                const auto behind_frame = rectangle(big, big, 0, 0, big, 128, red, 0.25f);
                const auto before_frame = rectangle(big, big, 0, 128, big, big, blue, 0.875f);
                backend->draw_on_canvas(plan(behind_frame, big, big, solid), canvas, no_texture, {});
                backend->draw_on_canvas(plan(before_frame, big, big, solid), canvas, no_texture, {});
                backend->end_gamma_frame(identity);
                const Pixels after{backend->read_back(), backend->read_back_extent().width};
                expect(after, 64, 64, {0, 0, 0, 255}, "depth after the lights: behind" + named);
                expect(after, 64, 192, {0, 0, 255, 255}, "depth after the lights: before" + named);
            }
        require(backend->apply_quality({1, false, false}) == 1, "one sample");
        // Without the announcement the depth of the 3D part is gone: refused.
        {
            require(backend->begin_gamma_frame(0, {size, size}), "a gamma frame");
            bool rejected = false;
            try
            {
                backend->finish_world(true, {}, exact, {});
            }
            catch (const RenderError &)
            {
                rejected = true;
            }
            backend->end_gamma_frame(identity);
            require(rejected, "finish_world needs expect_world_end");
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
