#include "sgn/host_shader_text.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

// NEW, porting macOS/Linux (Fase 4.7): writes one HLSL variant of host_shader_text.hpp for the build
// (cmake/platform_sdl3.cmake), which compiles it to SPIR-V and, for Metal, on to MSL. The only change
// to the D3D12 text is where the per-draw constants live: Vulkan and Metal take them as push
// constants instead of a root-constant buffer.
namespace
{
using namespace sgn::host_shader_text;
void replace_once(std::string &text, const std::string &from, const std::string &to)
{
    const auto at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos)
        throw std::runtime_error("shader text anchor not found: " + from);
    text.replace(at, from.size(), to);
}
std::string polygon_variant(bool coverage, bool smooth)
{
    std::string text(polygon);
    if (coverage)
        apply_alpha_to_coverage_text(text);
    if (smooth)
        apply_smooth_magnification_text(text);
    replace_once(text, "cbuffer State:register(b0) {", "[[vk::push_constant]] cbuffer State {");
    return text;
}
std::string gamma_variant(bool with_fxaa, bool dither)
{
    std::string text = dither ? dithered_text(with_fxaa ? fxaa : gamma, with_fxaa) : std::string(with_fxaa ? fxaa : gamma);
    const std::string frame = "cbuffer Frame : register(b1) {";
    if (text.find(frame) != std::string::npos)
        replace_once(text, frame, "[[vk::push_constant]] cbuffer Frame {");
    return text;
}
std::string resolve_variant()
{
    std::string text(linear_resolve);
    replace_once(text, "cbuffer Resolve : register(b0) {", "[[vk::push_constant]] cbuffer Resolve {");
    return text;
}
// One text, macros for the three composites (host_post_process_d3d12.cpp sets them at compile time).
std::string post_variant(bool with_fxaa, bool bloom)
{
    std::string text(post_process);
    replace_once(text, "cbuffer Constants : register(b0) {", "[[vk::push_constant]] cbuffer Constants {");
    return "#define FXAA " + std::to_string(int(with_fxaa)) + "\n#define BLOOM " + std::to_string(int(bloom)) + "\n" + text;
}
} // namespace

int main(int argc, char **argv)
{
    try
    {
        // --embed <name> <input> <output>: a text file as a C++ string, for the MSL of the Metal backend.
        if (argc == 5 && std::string(argv[1]) == "--embed")
        {
            std::ifstream input(argv[3], std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
            if (text.empty())
                throw std::runtime_error("empty MSL");
            std::ofstream(argv[4], std::ios::binary)
                << "static const char " << argv[2] << "[] = R\"sgnmsl(" << text << ")sgnmsl\";\n";
            return 0;
        }
        if (argc != 3)
            throw std::runtime_error("usage: shader_text <variant> <output>");
        const std::string name(argv[1]);
        const std::string text = name == "polygon"              ? polygon_variant(false, false)
                                 : name == "polygon_a2c"        ? polygon_variant(true, false)
                                 : name == "polygon_smooth"     ? polygon_variant(false, true)
                                 : name == "polygon_a2c_smooth" ? polygon_variant(true, true)
                                 : name == "gamma"              ? gamma_variant(false, false)
                                 : name == "gamma_fxaa"         ? gamma_variant(true, false)
                                 : name == "gamma_dither"       ? gamma_variant(false, true)
                                 : name == "gamma_fxaa_dither"  ? gamma_variant(true, true)
                                 : name == "resolve"            ? resolve_variant()
                                 : name == "post"               ? post_variant(false, false)
                                 : name == "post_fxaa"          ? post_variant(true, false)
                                 : name == "post_bloom"         ? post_variant(false, true)
                                 : name == "post_fxaa_bloom"    ? post_variant(true, true)
                                                                : throw std::runtime_error("unknown variant " + name);
        std::ofstream(argv[2], std::ios::binary) << text;
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
