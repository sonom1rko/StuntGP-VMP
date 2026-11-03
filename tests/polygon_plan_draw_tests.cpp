#include "sgn/assets.hpp"
#include "sgn/polygon_plan.hpp"
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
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

    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
