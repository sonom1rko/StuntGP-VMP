#include "sgn/render/vulkan_backend.hpp"
#include <bit>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

// NEW (porting macOS/Linux, Fase 4.4): the fixed-function pipeline on Vulkan, against reference
// values. Synthetic frames in the source's own form (device states, FVF 0x2C4 draws) go through
// plan_polygon_frame and the shader compiled from polygon_d3d12.cpp's HLSL; the frame is read back
// and pixels are compared with what Direct3D's rules give: screen orientation, cull, depth, blend,
// alpha test, the texture stages (with A1R5G5B5 colours known by construction), specular, screen-
// space (noperspective) colours, PORT-FIX-012 fans, lines. Colours have a tolerance of 2 of 255
// for GPU rounding. Runs under the Khronos validation layer: a message fails the test.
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
constexpr std::uint32_t size = 64;
using Rgba = std::array<int, 4>;
std::uint32_t f(float v)
{
    return std::bit_cast<std::uint32_t>(v);
}
retail::PolygonSubmissionVertex vertex(float x, float y, std::uint32_t diffuse, float z = 0.5f, float rhw = 1.0f, float u = 0,
                                       float v = 0, std::uint32_t specular = 0)
{
    retail::PolygonSubmissionVertex out;
    out.words = {f(x), f(y), f(z), f(rhw), diffuse, specular, f(u), f(v), f(u), f(v)};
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
struct Frame
{
    CapturedPolygonFrame captured;
    void render(std::uint32_t state, std::uint32_t value)
    {
        captured.commands.emplace_back(CapturedRenderState{state, value});
    }
    void stage(std::uint32_t stage, std::uint32_t state, std::uint32_t value)
    {
        captured.commands.emplace_back(CapturedTextureStageState{stage, state, value});
    }
    void texture(std::uint32_t stage, std::uint32_t token)
    {
        captured.commands.emplace_back(CapturedTexture{stage, token});
    }
    void draw(std::uint32_t type, std::vector<retail::PolygonSubmissionVertex> vertices,
              std::vector<std::uint16_t> indices = {}, std::uint32_t flags = 0x1c)
    {
        CapturedPolygonDraw d;
        d.type = type;
        d.fvf = 0x2c4;
        d.flags = flags;
        d.indexed = !indices.empty();
        d.viewport.full_width = std::int32_t(size);
        d.viewport.full_height = std::int32_t(size);
        d.vertices = std::move(vertices);
        d.indices = std::move(indices);
        captured.commands.emplace_back(std::move(d));
    }
    void quad(std::uint32_t diffuse, float z = 0.5f)
    {
        draw(5, {vertex(-0.5f, -0.5f, diffuse, z, 1, 0, 0), vertex(63.5f, -0.5f, diffuse, z, 1, 1, 0),
                 vertex(-0.5f, 63.5f, diffuse, z, 1, 0, 1), vertex(63.5f, 63.5f, diffuse, z, 1, 1, 1)});
    }
};
struct Image
{
    std::vector<std::uint8_t> pixels;
    Rgba at(int x, int y) const
    {
        const auto *p = pixels.data() + (std::size_t(y) * size + std::size_t(x)) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
};
bool close(Rgba a, Rgba b)
{
    for (int i = 0; i < 4; ++i)
        if (std::abs(a[std::size_t(i)] - b[std::size_t(i)]) > 2)
            return false;
    return true;
}
std::string text(Rgba c)
{
    return std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + "," + std::to_string(c[3]);
}
struct Scene
{
    IOffscreenRenderBackend &backend;
    std::map<std::uint32_t, RenderTexture> textures;
    Image render(const Frame &frame, RenderColor clear = {0, 0, 0, 1}, PolygonDeviceState initial = base())
    {
        const PolygonFrameTarget target{size, size, float(size), float(size), false, false};
        const auto plan = plan_polygon_frame(frame.captured, initial, target, [&](std::uint32_t token) {
            if (!textures.contains(token))
                throw std::runtime_error("unknown token");
        });
        if (!backend.begin_frame({size, size}, clear))
            throw std::runtime_error("frame not started");
        backend.draw(plan, [&](std::uint32_t token) { return textures.at(token); }, {});
        backend.end_frame();
        return {backend.read_back()};
    }
};
void expect(const Image &image, int x, int y, Rgba wanted, const std::string &what)
{
    const auto got = image.at(x, y);
    require(close(got, wanted), what + " at " + std::to_string(x) + "," + std::to_string(y) + ": got " + text(got) +
                                    ", wanted " + text(wanted));
}
constexpr std::uint32_t red = 0xFFFF0000u, green = 0xFF00FF00u, blue = 0xFF0000FFu, white = 0xFFFFFFFFu;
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
        Scene scene{*backend, {}};

        // Diffuse colour across the target, in the source's ARGB word order.
        {
            Frame frame;
            frame.quad(0xFF336699u);
            const auto image = scene.render(frame);
            for (int y : {0, 31, 63})
                for (int x : {0, 31, 63})
                    expect(image, x, y, {0x33, 0x66, 0x99, 0xFF}, "diffuse");
        }
        // Screen orientation: Y grows downward; the triangle fills the top-left corner.
        {
            Frame frame;
            frame.draw(4, {vertex(-1, -1, red), vertex(40, -1, red), vertex(-1, 40, red)});
            const auto image = scene.render(frame);
            expect(image, 2, 2, {255, 0, 0, 255}, "top-left corner");
            expect(image, 60, 60, {0, 0, 0, 255}, "bottom-right corner");
            expect(image, 2, 60, {0, 0, 0, 255}, "bottom-left corner");
        }
        // Cull: D3DCULL 2 removes clockwise triangles, 3 counter-clockwise (as seen on screen).
        for (std::uint32_t cull : {1u, 2u, 3u})
        {
            Frame clockwise, counter;
            clockwise.render(22, cull);
            counter.render(22, cull);
            clockwise.draw(4, {vertex(-1, -1, red), vertex(70, -1, red), vertex(-1, 70, red)});
            counter.draw(4, {vertex(-1, -1, red), vertex(-1, 70, red), vertex(70, -1, red)});
            expect(scene.render(clockwise), 2, 2, cull == 2 ? Rgba{0, 0, 0, 255} : Rgba{255, 0, 0, 255}, "clockwise, cull " + std::to_string(cull));
            expect(scene.render(counter), 2, 2, cull == 3 ? Rgba{0, 0, 0, 255} : Rgba{255, 0, 0, 255}, "counter-clockwise, cull " + std::to_string(cull));
        }
        // Depth: LESSEQUAL with writes; the nearer quad wins in either order. ALWAYS ignores it.
        {
            Frame near_first, far_first, always, no_write;
            for (auto *frame : {&near_first, &far_first, &always, &no_write})
            {
                frame->render(7, 1);
                frame->render(14, 1);
            }
            near_first.quad(red, 0.2f);
            near_first.quad(green, 0.8f);
            far_first.quad(green, 0.8f);
            far_first.quad(red, 0.2f);
            always.quad(red, 0.2f);
            always.render(23, 8);
            always.quad(green, 0.8f);
            no_write.render(14, 0);
            no_write.quad(red, 0.2f);
            no_write.quad(green, 0.8f);
            expect(scene.render(near_first), 30, 30, {255, 0, 0, 255}, "near first");
            expect(scene.render(far_first), 30, 30, {255, 0, 0, 255}, "far first");
            expect(scene.render(always), 30, 30, {0, 255, 0, 255}, "ZFUNC ALWAYS");
            expect(scene.render(no_write), 30, 30, {0, 255, 0, 255}, "ZWRITEENABLE off");
            Frame beyond; // Z outside 0..1 is clipped (D3D12 DepthClipEnable, the Vulkan default)
            beyond.quad(red, 1.5f);
            expect(scene.render(beyond), 30, 30, {0, 0, 0, 255}, "beyond the far plane");
        }
        // Blend: SRCALPHA / INVSRCALPHA over a blue clear; ONE / ONE adds.
        {
            Frame frame;
            frame.render(27, 1);
            frame.render(19, 5);
            frame.render(20, 6);
            frame.quad(0x80FF0000u);
            const double a = 128.0 / 255.0;
            expect(scene.render(frame, {0, 0, 1, 1}), 30, 30,
                   {int(255 * a + 0.5), 0, int(255 * (1 - a) + 0.5), int(255 * (a * a + (1 - a)) + 0.5)}, "alpha blend");
            Frame add;
            add.render(27, 1);
            add.render(19, 2);
            add.render(20, 2);
            add.quad(0xFF404000u);
            expect(scene.render(add, {0.25f, 0, 0.25f, 1}), 30, 30, {128, 64, 64, 255}, "additive blend");
            Frame color; // SRCCOLOR on the alpha channel uses SRCALPHA (describe_pipeline)
            color.render(27, 1);
            color.render(19, 3);
            color.render(20, 1);
            color.quad(0x80808080u);
            expect(scene.render(color, {0, 0, 0, 0}), 30, 30, {64, 64, 64, 64}, "SRCCOLOR, alpha form");
        }
        // Alpha test on the byte value: GREATEREQUAL 128.
        {
            Frame kept, dropped;
            for (auto *frame : {&kept, &dropped})
            {
                frame->render(15, 1);
                frame->render(24, 128);
                frame->render(25, 7);
            }
            kept.quad(0xC0FF0000u);
            dropped.quad(0x40FF0000u);
            expect(scene.render(kept), 30, 30, {255, 0, 0, 0xC0}, "alpha test passes");
            expect(scene.render(dropped), 30, 30, {0, 0, 0, 255}, "alpha test discards");
        }
        // Textures: A1R5G5B5 colours known by construction, point sampled, MODULATE with white.
        const std::vector<std::uint16_t> colours{0xFC00, 0x83E0, 0x801F, 0x7FFF}; // red, green, blue, white with alpha 0
        for (const bool wide : {false, true})
        {
            PolygonTextureProfile profile;
            profile.high_precision = wide;
            scene.textures[7] = backend->upload_texture(2, 2, colours, profile);
            Frame frame;
            frame.stage(0, 1, 4); // COLOROP MODULATE
            frame.texture(0, 7);
            frame.quad(white);
            const auto image = scene.render(frame);
            const std::string name = wide ? "8-bit texture" : "A1R5G5B5 texture";
            expect(image, 8, 8, {255, 0, 0, 255}, name + " red");
            expect(image, 56, 8, {0, 255, 0, 255}, name + " green");
            expect(image, 8, 56, {0, 0, 255, 255}, name + " blue");
            expect(image, 56, 56, {255, 255, 255, 0}, name + " white, alpha bit 0");
            Frame tinted;
            tinted.stage(0, 1, 4);
            tinted.texture(0, 7);
            tinted.quad(0xFF808080u);
            expect(scene.render(tinted), 8, 8, {128, 0, 0, 255}, name + " MODULATE");
            backend->destroy_texture(scene.textures[7]);
        }
        // Two stages: stage 0 selects its texture, stage 1 adds a second one; 2X modulate.
        {
            const std::vector<std::uint16_t> one_red{0xFC00}, one_blue{0x801F}, gray{0xC210};
            scene.textures[1] = backend->upload_texture(1, 1, one_red, {});
            scene.textures[2] = backend->upload_texture(1, 1, one_blue, {});
            scene.textures[3] = backend->upload_texture(1, 1, gray, {});
            Frame frame;
            frame.stage(0, 1, 2); // SELECTARG1
            frame.stage(0, 2, 2); // TEXTURE
            frame.stage(1, 1, 7); // ADD
            frame.stage(1, 2, 1); // CURRENT
            frame.stage(1, 3, 2); // TEXTURE
            frame.stage(1, 4, 1); // ALPHAOP DISABLE: the platform policy keeps the previous alpha
            frame.texture(0, 1);
            frame.texture(1, 2);
            frame.quad(white);
            expect(scene.render(frame), 30, 30, {255, 0, 255, 255}, "stage 1 ADD");
            Frame doubled;
            doubled.stage(0, 1, 5); // MODULATE2X
            doubled.texture(0, 3);
            doubled.quad(0xFF808080u);
            const int g = (16 * 255 + 15) / 31; // gray 0xC210: 16 of 31
            expect(scene.render(doubled), 30, 30, {2 * g * 128 / 255, 2 * g * 128 / 255, 2 * g * 128 / 255, 255}, "MODULATE2X");
        }
        // Specular adds to the colour when enabled (RENDERSTATE 29).
        {
            Frame on, off;
            on.render(29, 1);
            for (auto *frame : {&on, &off})
                frame->draw(5, {vertex(-1, -1, 0xFF202020u, 0.5f, 1, 0, 0, 0x00404040u), vertex(70, -1, 0xFF202020u, 0.5f, 1, 0, 0, 0x00404040u),
                                vertex(-1, 70, 0xFF202020u, 0.5f, 1, 0, 0, 0x00404040u), vertex(70, 70, 0xFF202020u, 0.5f, 1, 0, 0, 0x00404040u)});
            expect(scene.render(on), 30, 30, {0x60, 0x60, 0x60, 255}, "specular on");
            expect(scene.render(off), 30, 30, {0x20, 0x20, 0x20, 255}, "specular off");
        }
        // Colours interpolate in screen space (noperspective), whatever the RHW of the vertices.
        {
            Frame frame;
            frame.draw(5, {vertex(-0.5f, -0.5f, 0xFF000000u, 0.5f, 1.0f), vertex(63.5f, -0.5f, 0xFFFF0000u, 0.5f, 0.25f),
                           vertex(-0.5f, 63.5f, 0xFF000000u, 0.5f, 1.0f), vertex(63.5f, 63.5f, 0xFFFF0000u, 0.5f, 0.25f)});
            expect(scene.render(frame), 32, 30, {130, 0, 0, 255}, "noperspective colour");
        }
        // PORT-FIX-012: a fan triangle touching a vertex behind the camera is not rasterised.
        {
            Frame frame;
            frame.draw(6, {vertex(32, 32, red), vertex(70, -5, red), vertex(70, 70, red), vertex(-5, 70, red, 0.5f, -1.0f),
                           vertex(-5, -5, red)},
                       {}, 0x14);
            const auto image = scene.render(frame);
            expect(image, 60, 32, {255, 0, 0, 255}, "fan triangle in front");
            expect(image, 32, 60, {0, 0, 0, 255}, "fan triangle touching RHW < 0");
            expect(image, 4, 32, {0, 0, 0, 255}, "the next fan triangle touching it");
        }
        // Indexed list and a line.
        {
            Frame frame;
            frame.draw(4, {vertex(-1, -1, green), vertex(70, -1, green), vertex(-1, 70, green)}, {2, 1, 0});
            expect(scene.render(frame), 2, 2, {0, 255, 0, 255}, "indexed triangle");
            // A second indexed draw in the same frame: its own indices and vertices.
            frame.draw(4, {vertex(70, 70, blue), vertex(30, 70, blue), vertex(70, 30, blue)}, {0, 1, 2});
            const auto both = scene.render(frame);
            expect(both, 2, 2, {0, 255, 0, 255}, "first indexed draw");
            expect(both, 60, 60, {0, 0, 255, 255}, "second indexed draw");
            Frame line;
            line.draw(2, {vertex(4, 10, blue), vertex(60, 10, blue)}, {}, 0x14);
            const auto image = scene.render(line);
            bool drawn = false;
            for (int y = 9; y <= 11; ++y)
                drawn = drawn || close(image.at(30, y), {0, 0, 255, 255});
            require(drawn, "line");
            expect(image, 30, 40, {0, 0, 0, 255}, "nothing beside the line");
        }
        // Many draws with state and texture changes in one frame.
        {
            Frame frame;
            frame.stage(0, 1, 4);
            frame.texture(0, 1);
            for (int i = 0; i < 3000; ++i)
            {
                frame.texture(0, i % 2 ? 1u : 2u);
                frame.quad(white);
            }
            expect(scene.render(frame), 30, 30, {255, 0, 0, 255}, "the last of 3000 draws");
        }
        backend.reset();
        require(vulkan_validation_messages() == 0, "no validation warnings or errors");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"failures\":" << failures << "}\n";
    return failures == 0 ? 0 : 1;
}
