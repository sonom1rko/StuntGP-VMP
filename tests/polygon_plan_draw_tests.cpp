#include "sgn/assets.hpp"
#include "sgn/polygon_plan.hpp"
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

// NEW (porting macOS/Linux, Fase 4.1b): the shared draw checks and geometry writer extracted from
// polygon_d3d12.cpp: header checks, insertion checks, payload checks (messages, PORT-FIX-012 fan
// triangles behind the camera, R28 screen-flat draws), and the vertex/index regions (canvas offset,
// fan expansion with zero-area triangles, absolute indices).
namespace
{
using namespace sgn;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
std::uint32_t f(float v)
{
    return std::bit_cast<std::uint32_t>(v);
}
retail::PolygonSubmissionVertex vertex(float x, float y, float rhw, float u = 0, float v = 0)
{
    retail::PolygonSubmissionVertex out;
    out.words = {f(x), f(y), f(0.5f), f(rhw), 0xFF808080u, 0, f(u), f(v), 0, 0};
    return out;
}
CapturedPolygonDraw draw(std::uint32_t type, std::vector<retail::PolygonSubmissionVertex> vertices,
                         std::vector<std::uint16_t> indices = {}, std::uint32_t flags = 0x1c)
{
    CapturedPolygonDraw d;
    d.type = type;
    d.fvf = 0x2c4;
    d.flags = flags;
    d.indexed = !indices.empty();
    d.viewport.full_width = 640;
    d.viewport.full_height = 480;
    d.vertices = std::move(vertices);
    d.indices = std::move(indices);
    return d;
}
template <class F> std::string failure(F &&call)
{
    try
    {
        call();
    }
    catch (const std::exception &e)
    {
        return e.what();
    }
    return {};
}
// Minimal planned-draw record, as a backend keeps it.
struct Planned
{
    const CapturedPolygonDraw *source;
    std::size_t first_vertex, first_index, index_count;
    bool uses_indices, drop_nonpositive_rhw;
};
} // namespace

int main()
{
    // Header checks.
    auto tri = draw(4, {vertex(0, 0, 1), vertex(10, 0, 1), vertex(0, 10, 1)});
    require(failure([&] { validate_polygon_draw_header(tri, 640, 480, false); }).empty(), "triangle list accepted");
    auto bad = tri;
    bad.fvf = 0x144;
    require(failure([&] { validate_polygon_draw_header(bad, 640, 480, false); }) ==
                "polygon draw FVF/topology outside source subset",
            "FVF");
    bad = draw(2, {vertex(0, 0, 1), vertex(1, 1, 1), vertex(2, 2, 1)}, {}, 0x14);
    require(failure([&] { validate_polygon_draw_header(bad, 640, 480, false); }) ==
                "polygon line list outside source431F10/431830 domain",
            "line list of 3 vertices");
    bad = tri;
    bad.flags = 0x10;
    require(failure([&] { validate_polygon_draw_header(bad, 640, 480, false); }) ==
                "polygon draw flags outside source subset",
            "flags");
    require(failure([&] { validate_polygon_draw_header(tri, 800, 600, false); }) ==
                    "polygon frame must be projected for the actual target size" &&
                failure([&] { validate_polygon_draw_header(tri, 800, 600, true); }) ==
                    "polygon retained canvas differs from captured projection",
            "viewport against the target or the retained canvas");
    bad = tri;
    bad.vertices.resize(65537, vertex(0, 0, 1));
    require(failure([&] { validate_polygon_draw_header(bad, 640, 480, false); }) ==
                "polygon draw exceeds WORD vertex domain",
            "WORD vertex domain");
    retail::ViewportState viewport{};
    viewport.full_width = 640;
    viewport.full_height = 480;
    require(failure([&] { validate_polygon_insertion_draw(2, 0x1c, viewport, 640, 480, false); }) ==
                    "polygon line list outside source431F10/431830 domain" &&
                failure([&] { validate_polygon_insertion_draw(4, 0x1c, viewport, 640, 480, false); }).empty(),
            "insertion checks");

    // Payload checks.
    std::array<std::uint32_t, 24> textured{};
    textured[6] = 1; // stage 0 active, coordinate index 0 (UV words 6/7)
    auto p = check_polygon_draw_payload(tri, textured, 0);
    require(p.used == 3 && p.index_count == 0 && !p.uses_indices && !p.drop_nonpositive_rhw && p.screen_flat,
            "triangle list facts");
    bad = draw(4, {vertex(0, 0, 1), vertex(1, 0, 1)});
    require(failure([&] { (void)check_polygon_draw_payload(bad, textured, 0); }) == "polygon primitive element count",
            "triangle list of 2");
    bad = draw(4, {vertex(0, 0, 1), vertex(1, 0, 1), vertex(0, 1, 1)}, {0, 1, 3});
    require(failure([&] { (void)check_polygon_draw_payload(bad, textured, 0); }) ==
                "polygon GPU index outside captured vertices",
            "index range");
    bad = tri;
    bad.vertices[1].words[2] = 0x7F800000u;
    require(failure([&] { (void)check_polygon_draw_payload(bad, textured, 0); }) == "nonfinite polygon GPU XYZRHW",
            "nonfinite XYZRHW");
    bad = tri;
    bad.vertices[2].words[7] = 0x7FC00000u;
    require(failure([&] { (void)check_polygon_draw_payload(bad, textured, 0); }) ==
                    "polygon GPU active UV pair is nonfinite" &&
                failure([&] { (void)check_polygon_draw_payload(bad, std::array<std::uint32_t, 24>{}, 0); }).empty(),
            "nonfinite UV only matters on an active stage");
    bad = tri;
    bad.vertices[1].words[3] = f(-1.0f);
    require(failure([&] { (void)check_polygon_draw_payload(bad, textured, 12); }) ==
                "polygon GPU requires positive reciprocal W (command 12, type 4, flags 1C, vertex 1/3, "
                "XYZRHW 41200000 00000000 3F000000 BF800000)",
            "positive RHW, with the detailed message");
    // PORT-FIX-012: a 432F60 screen fan (type 6, not indexed, flags 14h) may carry RHW <= 0.
    auto fan = draw(6, {vertex(5, 5, 1), vertex(10, 0, 1), vertex(10, 10, -1), vertex(0, 10, 1)}, {}, 0x14);
    p = check_polygon_draw_payload(fan, textured, 0);
    require(p.drop_nonpositive_rhw && p.uses_indices && p.index_count == 6 && !p.screen_flat,
            "screen fan: behind-camera vertex tolerated, expanded to 2 triangles");
    auto world_fan = fan;
    world_fan.flags = 0x1c; // not a 432F60 screen fan: RHW <= 0 stays an error
    require(failure([&] { (void)check_polygon_draw_payload(world_fan, textured, 0); }).starts_with(
                "polygon GPU requires positive reciprocal W"),
            "PORT-FIX-012 only for flags 14h fans");
    // PORT-FIX-016: the indexed triangle lists of 433F40 (type 4, flags 1Ch) too, and no other kind.
    auto world_list = draw(4, {vertex(0, 0, 1), vertex(10, 0, 1), vertex(0, 10, -1), vertex(10, 10, 1)}, {0, 1, 3, 1, 2, 3},
                           0x1c);
    p = check_polygon_draw_payload(world_list, textured, 0);
    require(p.drop_nonpositive_rhw && p.uses_indices && p.index_count == 6 && !p.screen_flat,
            "world list: behind-camera vertex tolerated");
    auto other_list = world_list;
    other_list.flags = 0x14;
    require(failure([&] { (void)check_polygon_draw_payload(other_list, textured, 0); }).starts_with(
                "polygon GPU requires positive reciprocal W"),
            "PORT-FIX-016 only for flags 1Ch");
    auto world_strip = world_list;
    world_strip.type = 5;
    require(failure([&] { (void)check_polygon_draw_payload(world_strip, textured, 0); }).starts_with(
                "polygon GPU requires positive reciprocal W"),
            "PORT-FIX-016 only for triangle lists");
    auto one_vertex = draw(6, {vertex(0, 0, 1)}, {}, 0x14);
    require(check_polygon_draw_payload(one_vertex, textured, 0).index_count == 0, "a fan of 1 vertex: 0 indices");
    auto short_fan = draw(6, {vertex(0, 0, 1), vertex(1, 1, 1)}, {}, 0x14);
    require(check_polygon_draw_payload(short_fan, textured, 0).index_count == 0, "a fan of 2 vertices: 0 indices");

    // Geometry: two draws, the second a fan with one triangle dropped; canvas offset 100,20.
    auto strip = draw(5, {vertex(0, 0, 1), vertex(1, 0, 1), vertex(0, 1, 1), vertex(1, 1, 1)}, {3, 2, 1, 0});
    std::vector<Planned> planned{{&strip, 0, 0, 4, true, false}, {&fan, 4, 4, 6, true, true}};
    std::vector<std::byte> vertices(8 * 40);
    std::vector<std::uint32_t> indices(10, 0xEEEEEEEEu);
    auto bytes = write_polygon_geometry(planned, vertices.data(), indices.data(), 100.0f, 20.0f);
    require(bytes.vertex == 8 * 40 && bytes.index == 10 * 2, "geometry byte counts");
    std::uint32_t x0, y0, rhw3;
    std::memcpy(&x0, vertices.data() + 4 * 40, 4);
    std::memcpy(&y0, vertices.data() + 4 * 40 + 4, 4);
    std::memcpy(&rhw3, vertices.data() + 3 * 40 + 12, 4);
    require(x0 == f(105.0f) && y0 == f(25.0f) && rhw3 == f(1.0f), "canvas offset on X/Y only");
    require(indices == std::vector<std::uint32_t>{3, 2, 1, 0, 4, 4, 4, 4, 4, 4},
            "absolute indices; both fan triangles touch vertex 2 (RHW < 0): zero-area at vertex 0");
    // Only the triangles touching it: behind-camera vertex 3 drops the second triangle alone.
    auto fan2 = draw(6, {vertex(5, 5, 1), vertex(10, 0, 1), vertex(10, 10, 1), vertex(0, 10, -1)}, {}, 0x14);
    std::vector<Planned> one{{&fan2, 0, 0, 6, true, true}};
    std::vector<std::uint32_t> fan_indices(6);
    (void)write_polygon_geometry(one, vertices.data(), fan_indices.data(), 0.0f, 0.0f);
    require(fan_indices == std::vector<std::uint32_t>{0, 1, 2, 0, 0, 0}, "only the triangle touching RHW <= 0");
    // PORT-FIX-016: only the triangle touching it, as zero area at its first corner, at absolute indices.
    std::vector<Planned> listed{{&world_list, 7, 0, 6, true, true}};
    std::vector<std::uint32_t> list_indices(6);
    std::vector<std::byte> list_vertices(11 * 40);
    (void)write_polygon_geometry(listed, list_vertices.data(), list_indices.data(), 0.0f, 0.0f);
    require(list_indices == std::vector<std::uint32_t>{7, 8, 10, 8, 8, 8}, "the world list keeps its other triangle");
    std::vector<Planned> kept{{&world_list, 7, 0, 6, true, false}};
    (void)write_polygon_geometry(kept, list_vertices.data(), list_indices.data(), 0.0f, 0.0f);
    require(list_indices == std::vector<std::uint32_t>{7, 8, 10, 8, 9, 10}, "without the flag every triangle stays");
    // Each corner counts: the same vertex first, then last in its triangle.
    for (const auto &[order, wanted] : {std::pair{std::vector<std::uint16_t>{2, 1, 3, 0, 1, 3}, std::vector<std::uint32_t>{9, 9, 9, 7, 8, 10}},
                                        std::pair{std::vector<std::uint16_t>{0, 1, 3, 1, 3, 2}, std::vector<std::uint32_t>{7, 8, 10, 8, 8, 8}}})
    {
        auto reordered = world_list;
        reordered.indices = order;
        std::vector<Planned> corners{{&reordered, 7, 0, 6, true, true}};
        (void)write_polygon_geometry(corners, list_vertices.data(), list_indices.data(), 0.0f, 0.0f);
        require(list_indices == wanted, "a corner behind the camera drops its triangle");
    }
    auto fan3 = draw(6, {vertex(5, 5, -1), vertex(10, 0, 1), vertex(10, 10, 1), vertex(0, 10, 1)}, {}, 0x14);
    std::vector<Planned> hub{{&fan3, 0, 0, 6, true, true}};
    (void)write_polygon_geometry(hub, vertices.data(), fan_indices.data(), 0.0f, 0.0f);
    require(fan_indices == std::vector<std::uint32_t>{0, 0, 0, 0, 0, 0}, "the fan centre behind: every triangle dropped");
    (void)write_polygon_geometry(hub, vertices.data(), fan_indices.data(), 0.0f, 20.0f);
    std::uint32_t moved_y;
    std::memcpy(&moved_y, vertices.data() + 4, 4);
    require(moved_y == f(25.0f), "a vertical canvas offset alone moves Y");
    bytes = write_polygon_geometry(planned, vertices.data(), indices.data(), 0.0f, 0.0f);
    std::memcpy(&x0, vertices.data() + 4 * 40, 4);
    require(x0 == f(5.0f), "no offset: captured words copied");

    // The frame walk: state changes reach the following draws, offsets accumulate, each draw
    // gets its plan, the texture lookup runs once per state, GPU insertions are refused.
    {
        PolygonDeviceState state;
        for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
                 {4, 1}, {8, 3}, {9, 2}, {28, 0}, {41, 0}, {22, 1}, {7, 0}, {14, 0}, {23, 4}, {27, 0},
                 {19, 2}, {20, 1}, {15, 0}, {24, 0}, {25, 8}, {29, 0}})
            state.render[i] = v;
        for (unsigned stage = 0; stage < 2; ++stage)
            for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
                     {1, 1}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {11, 0}, {13, 3}, {14, 3}, {16, 1}, {17, 1}, {18, 1}})
                state.stage[stage][i] = v;
        state.texture[0] = state.texture[1] = 0;
        CapturedPolygonFrame frame;
        frame.commands.emplace_back(tri);
        frame.commands.emplace_back(CapturedRenderState{22, 3});
        frame.commands.emplace_back(CapturedTextureStageState{0, 1, 4});
        frame.commands.emplace_back(CapturedTexture{0, 7});
        frame.commands.emplace_back(tri);
        frame.commands.emplace_back(tri); // same state
        frame.commands.emplace_back(fan);
        frame.commands.emplace_back(CapturedTexture{0, 7}); // no change: no new plan
        frame.commands.emplace_back(tri);
        const PolygonFrameTarget target{640, 480, 640.0f, 480.0f, false, false};
        std::vector<std::uint32_t> looked_up;
        const auto plan = plan_polygon_frame(frame, state, target, [&](std::uint32_t t) { looked_up.push_back(t); });
        require(plan.draws.size() == 5 && plan.vertices == 3 + 3 + 3 + 4 + 3 && plan.indices == 6, "frame totals");
        require(plan.draws[0].pipeline.cull == 1 && plan.draws[1].pipeline.cull == 3, "a state change reaches later draws");
        require(plan.draws[0].textures[0] == 0 && plan.draws[1].textures[0] == 7 && plan.draws[1].samplers[0].has_value(),
                "texture and sampler of the draw's state");
        require(plan.draws[1].first_vertex == 3 && plan.draws[3].first_vertex == 9 && plan.draws[4].first_vertex == 13 &&
                    plan.draws[3].uses_indices && plan.draws[3].index_count == 6 && plan.draws[3].first_index == 0,
                "offsets accumulate");
        require(plan.draws[3].drop_nonpositive_rhw && plan.draws[0].pipeline.topology == 3, "payload facts reach the draw");
        require(looked_up == std::vector<std::uint32_t>{7}, "the plan is recomputed only after a change");
        require(plan.final_state.render[22] == 3u && plan.final_state.texture[0] == 7u && state.render[22] == 1u,
                "final state returned, initial state untouched");
        auto with_insertion = CapturedPolygonFrame{};
        with_insertion.gpu_insertions.emplace_back();
        require(failure([&] { (void)plan_polygon_frame(with_insertion, state, target, [](std::uint32_t) {}); }) ==
                    "polygon GPU insertions are not planned on this backend",
                "GPU insertions refused");
        // NEW (Fase 4.8): insertions the caller takes draw nothing and keep their place among the draws.
        auto marked = frame;
        marked.gpu_insertions.resize(3);
        marked.gpu_insertions[1].before_command = 3;
        marked.gpu_insertions[2].before_command = marked.commands.size();
        std::size_t draws_at_3 = 0;
        for (std::size_t i = 0; i < 3; ++i)
            draws_at_3 += std::holds_alternative<CapturedPolygonDraw>(marked.commands[i]);
        const auto accepted = plan_polygon_frame(marked, state, target, [](std::uint32_t) {},
                                                 [](const PolygonGpuInsertion &) { return true; });
        require(accepted.draws.size() == plan.draws.size(), "accepted insertions add no draw");
        require(accepted.draws_before_insertion == std::vector<std::size_t>{0, draws_at_3, plan.draws.size()},
                "accepted insertions keep their place");
        require(failure([&] {
                    (void)plan_polygon_frame(marked, state, target, [](std::uint32_t) {},
                                             [](const PolygonGpuInsertion &i) { return i.before_command == 0; });
                }) == "polygon GPU insertions are not planned on this backend",
                "one refused insertion refuses the frame");
    }

    // NEW (Fase 4.5): the canvas of a frame in its target.
    {
        const host_wide::Layout plain;
        auto c = plan_polygon_canvas(800, 600, {800, 600}, false, plain);
        require(!c.wide && c.canvas_width == 800.0f && c.canvas_height == 600.0f && c.offset_x == 0.0f &&
                    c.offset_y == 0.0f,
                "exact target: canvas is the logical extent");
        require(c.viewport_x == 0.0f && c.viewport_y == 0.0f && c.viewport_width == 800.0f && c.viewport_height == 600.0f,
                "exact target: viewport is the whole target");
        c = plan_polygon_canvas(1280, 720, {640, 480}, true, plain);
        require(!c.wide && c.canvas_width == 640.0f && c.canvas_height == 480.0f, "fitted canvas keeps the logical size");
        require(c.viewport_x == 160.0f && c.viewport_y == 0.0f && c.viewport_width == 960.0f && c.viewport_height == 720.0f,
                "fitted canvas: centred bars left and right");
        c = plan_polygon_canvas(640, 960, {640, 480}, true, plain);
        require(c.viewport_x == 0.0f && c.viewport_y == 240.0f && c.viewport_width == 640.0f && c.viewport_height == 480.0f,
                "fitted canvas: centred bars above and below");
        host_wide::Layout wide;
        wide.canvas_width = 1000.0f;
        wide.canvas_height = 500.0f;
        wide.extend_x = 180.0f;
        wide.extend_y = 10.0f;
        wide.pixels_per_unit = 1.5f;
        wide.output_origin_x = 3.0f;
        wide.output_origin_y = 4.0f;
        c = plan_polygon_canvas(1500, 750, {1280, 960}, true, wide);
        require(c.wide && c.canvas_width == 2000.0f && c.canvas_height == 1000.0f, "wide canvas in logical units");
        require(c.offset_x == 360.0f && c.offset_y == 20.0f, "wide offset in logical units");
        require(c.viewport_x == 3.0f && c.viewport_y == 4.0f && c.viewport_width == 1500.0f && c.viewport_height == 750.0f,
                "wide viewport from the layout");
        c = plan_polygon_canvas(1500, 750, {1500, 750}, false, wide);
        require(!c.wide && c.canvas_width == 1500.0f && c.offset_x == 0.0f && c.viewport_x == 0.0f,
                "a wide layout does not touch exact-target frames");
    }

    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
