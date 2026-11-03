#include "sgn/polygon_plan.hpp"
#include "sgn/assets.hpp"
#include <bit>
#include <iostream>
#include <string>
#include <vector>

// NEW (porting macOS/Linux, Fase 4.1): the API-neutral fixed-function plan extracted from
// polygon_d3d12.cpp. Synthetic device states: the plan's key, constants, active textures and
// sampler requests; every check with its message, in the recorder's order (state checks, then per
// stage the texture lookup before the stage's own checks); the platform policy for stage 1's
// undefined alpha operation; the R23/R28 variant eligibility.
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
// A complete state: Z on, Z write on, LESSEQUAL, blending off (ONE/ZERO), cull CCW (3), alpha test
// off, specular off; stage 0 MODULATE(TEXTURE, DIFFUSE) for colour and alpha, coordinate 0,
// wrap, linear min/mag, no mip; stage 1 disabled; texture tokens 7 and 0.
PolygonDeviceState base()
{
    PolygonDeviceState s;
    for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
             {4, 1}, {8, 3}, {9, 2}, {28, 0}, {41, 0}, {22, 3}, {7, 1}, {14, 1}, {23, 4}, {27, 0},
             {19, 2}, {20, 1}, {15, 0}, {24, 0}, {25, 8}, {29, 0}})
        s.render[i] = v;
    for (unsigned stage = 0; stage < 2; ++stage)
        for (auto [i, v] : std::initializer_list<std::pair<unsigned, std::uint32_t>>{
                 {1, 4}, {2, 2}, {3, 0}, {4, 4}, {5, 2}, {6, 0}, {11, 0}, {13, 1}, {14, 1}, {16, 2}, {17, 2}, {18, 1}})
            s.stage[stage][i] = v;
    s.stage[1][1] = 1; // stage 1 COLOROP DISABLE
    s.texture[0] = 7;
    s.texture[1] = 0;
    return s;
}
std::string failure_of(const PolygonDeviceState &s, std::vector<std::uint32_t> *checked = nullptr,
                       std::uint32_t throwing_token = 0)
{
    try
    {
        (void)plan_polygon_state(s, 640, 480, false, [&](std::uint32_t token) {
            if (checked)
                checked->push_back(token);
            if (token == throwing_token)
                throw FormatError("polygon texture token has no retained GPU resource");
        });
    }
    catch (const std::exception &e)
    {
        return e.what();
    }
    return {};
}
} // namespace

int main()
{
    std::vector<std::uint32_t> checked;
    auto plan = plan_polygon_state(base(), 640, 480, true, [&](std::uint32_t t) { checked.push_back(t); });
    require(plan.key == PolygonPipelineKey{1, 1, 4, 0, 2, 1, 3, 0, 1, 0, 0, 0}, "pipeline key");
    require(plan.constants[0] == std::bit_cast<std::uint32_t>(640.0f) &&
                plan.constants[1] == std::bit_cast<std::uint32_t>(480.0f),
            "canvas size bits");
    require(plan.constants[2] == 0 && plan.constants[3] == 0 && plan.constants[4] == 8 && plan.constants[5] == 0,
            "alpha test and specular constants");
    require(plan.constants[6] == 1 && plan.constants[7] == 0, "stage enables");
    require(plan.constants[8] == 4 && plan.constants[9] == 2 && plan.constants[10] == 0 && plan.constants[11] == 0 &&
                plan.constants[12] == 4 && plan.constants[13] == 2 && plan.constants[14] == 0,
            "stage 0 colour, coordinate and alpha constants");
    require(plan.textures == std::array<std::uint32_t, 2>{7, 0} && checked == std::vector<std::uint32_t>{7},
            "active textures; only nonzero tokens are checked");
    require(plan.samplers[0] == PolygonSamplerRequest{1, 1, 2, 2, 1} && !plan.samplers[1], "sampler requests");
    require(plan.smooth_capable && !plan.coverage_capable, "R28 smooth capable, R28b not coverage capable");

    auto fields = base();
    fields.render[7] = 1;  // ZENABLE
    fields.render[14] = 0; // ZWRITEENABLE
    fields.render[27] = 1; // ALPHABLENDENABLE
    fields.render[19] = 5; // SRCALPHA
    fields.render[20] = 6; // INVSRCALPHA
    fields.render[22] = 1; // cull none
    require(plan_polygon_state(fields, 640, 480, false, [](std::uint32_t) {}).key ==
                PolygonPipelineKey{1, 0, 4, 1, 5, 6, 1, 0, 0, 0, 0, 0},
            "every key field from its own state");
    // Two stages; stage 1 ADD with its alpha op left at DISABLE: SELECTARG1(CURRENT) policy.
    auto two = base();
    two.stage[1][1] = 7; // ADD
    two.stage[1][4] = 1; // ALPHAOP DISABLE
    two.stage[1][17] = 1; // point min filter
    two.texture[1] = 9;
    plan = plan_polygon_state(two, 640, 480, false, [](std::uint32_t) {});
    require(plan.constants[7] == 1 && plan.constants[16] == 7 && plan.constants[20] == 2 && plan.constants[21] == 1 &&
                plan.constants[22] == 1,
            "stage 1 alpha DISABLE after ADD: SELECTARG1(CURRENT)");
    require(plan.textures == std::array<std::uint32_t, 2>{7, 9} && !plan.smooth_capable,
            "a point-filtered active stage is not smooth capable");
    // Stage 0 disabled: stage 1 is not looked at.
    auto none = two;
    none.stage[0][1] = 1;
    checked.clear();
    plan = plan_polygon_state(none, 640, 480, false, [&](std::uint32_t t) { checked.push_back(t); });
    require(plan.textures == std::array<std::uint32_t, 2>{0, 0} && checked.empty() && plan.constants[6] == 0 &&
                plan.constants[7] == 0 && !plan.smooth_capable,
            "stage 0 disabled stops the stages");
    // Token 0 on stage 0: disabled without a lookup.
    auto zero = base();
    zero.texture[0] = 0;
    checked.clear();
    plan = plan_polygon_state(zero, 640, 480, false, [&](std::uint32_t t) { checked.push_back(t); });
    require(plan.constants[6] == 0 && checked.empty(), "token 0: no texture, no lookup");

    // Alpha-tested opaque draws can take alpha-to-coverage (R23) under MSAA when enabled.
    auto tested = base();
    tested.render[15] = 1;
    tested.render[25] = 5; // GREATER
    plan = plan_polygon_state(tested, 640, 480, false, [](std::uint32_t) {});
    require(plan.coverage_capable && polygon_alpha_to_coverage(plan, true, 4) && !polygon_alpha_to_coverage(plan, true, 1) &&
                !polygon_alpha_to_coverage(plan, false, 4),
            "R23 alpha-to-coverage eligibility");
    tested.render[25] = 3; // EQUAL keeps the exact discard
    require(!plan_polygon_state(tested, 640, 480, false, [](std::uint32_t) {}).coverage_capable, "EQUAL: no A2C");
    require(polygon_smooth_eligible(plan, true) && !polygon_smooth_eligible(plan, false), "R28 setting");

    // Checks and messages, in the recorder's order.
    auto s = base();
    s.render[4].reset();
    require(failure_of(s) == "polygon device state has no explicit initialization", "uninitialized state");
    s = base();
    s.render[28] = 1;
    require(failure_of(s) == "polygon GPU fog-enabled path is not implemented", "fog");
    s = base();
    s.render[41] = 1;
    require(failure_of(s) == "polygon GPU legacy color-key-enabled path is not qualified", "colour key");
    s = base();
    s.render[22] = 4;
    require(failure_of(s) == "polygon cull state outside source domain", "cull");
    s = base();
    s.render[7] = 2;
    require(failure_of(s) == "polygon device Boolean state outside supported domain", "Boolean");
    s = base();
    s.render[19] = 11;
    require(failure_of(s) == "polygon device blend state outside supported domain", "blend");
    s = base();
    s.render[24] = 256;
    require(failure_of(s) == "polygon alpha reference outside byte domain", "alpha reference");
    s = base();
    s.render[25] = 0;
    require(failure_of(s) == "polygon device comparison state outside supported domain", "comparison");
    s = base();
    s.stage[0][1] = 9;
    require(failure_of(s) == "polygon texture operation outside qualified platform subset", "texture op");
    s = base();
    s.stage[0][4] = 1; // stage 0 ALPHAOP DISABLE: only stage 1 has the policy
    require(failure_of(s) == "polygon texture operation outside qualified platform subset", "stage 0 alpha DISABLE");
    s = base();
    s.stage[0][2] = 3;
    require(failure_of(s) == "polygon texture argument outside diffuse/current/texture subset", "texture arg");
    s = base();
    s.stage[0][11] = 2;
    require(failure_of(s) == "polygon texture coordinate index outside FVF2C4", "coordinate index");
    s = base();
    s.stage[0][13] = 4;
    require(failure_of(s) == "polygon sampler address outside wrap/mirror/clamp domain", "address");
    s = base();
    s.stage[0][18] = 3;
    require(failure_of(s) == "polygon sampler filter outside point/linear domain", "filter");
    // The texture lookup precedes the stage's own checks (an invalid op is reported after it).
    s = base();
    s.stage[0][1] = 9;
    require(failure_of(s, nullptr, 7) == "polygon texture token has no retained GPU resource",
            "texture lookup before the stage checks");
    // ... but the stage's COLOROP is read before the lookup: an unset COLOROP fails first.
    s = base();
    s.stage[0][1].reset();
    require(failure_of(s, nullptr, 7) == "polygon device state has no explicit initialization", "COLOROP read first");

    // The sampler decision (R23 upgrade, R28 sharpness, D3DTFP_NONE on a mipped texture).
    const PolygonSamplerRequest linear{1, 2, 2, 2, 1}, point{3, 3, 1, 1, 1}, nomip{1, 1, 2, 2, 0};
    PolygonRasterQuality original;
    auto d = resolve_polygon_sampler(linear, original, 1);
    require(d.min_linear && d.mag_linear && !d.mip_linear && !d.anisotropic && d.max_anisotropy == 1 && d.address_u == 1 &&
                d.address_v == 2 && !d.single_level && d.mip_lod_bias == 0,
            "original filter, no mips: the plain descriptor");
    require(resolve_polygon_sampler(linear, original, 4).single_level, "D3DTFP_NONE on a mipped texture: level 0 only");
    require(resolve_polygon_sampler(nomip, original, 1).single_level, "MIPFILTER 0: level 0 only");
    PolygonRasterQuality trilinear;
    trilinear.filter = PolygonRasterQuality::Filter::trilinear;
    trilinear.texture_sharpness = 2;
    d = resolve_polygon_sampler(linear, trilinear, 4);
    require(d.mip_linear && !d.anisotropic && !d.single_level && d.mip_lod_bias == -0.5f, "trilinear upgrade with sharpness");
    PolygonRasterQuality anisotropic;
    anisotropic.filter = PolygonRasterQuality::Filter::anisotropic;
    anisotropic.anisotropy = 8;
    d = resolve_polygon_sampler(nomip, anisotropic, 4);
    require(d.anisotropic && d.max_anisotropy == 8 && d.mip_linear && !d.single_level && d.mip_lod_bias == 0,
            "anisotropic upgrade uses the whole chain");
    d = resolve_polygon_sampler(point, anisotropic, 4);
    require(!d.anisotropic && !d.min_linear && !d.mag_linear && d.single_level && d.max_anisotropy == 1,
            "POINT requests are never upgraded");

    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
